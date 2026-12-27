#include "FastAudio.h"

#define NOMINMAX
#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#pragma comment (lib, "avrt.lib")
#pragma comment (lib, "ole32.lib")

namespace deadbeat
{

void ClockBridge::prepare (int channels, double rateIn, double rateOut)
{
    lines.assign ((size_t) channels, std::vector<float> ((size_t) size));
    inRate = rateIn;
    step = rateIn / rateOut;
    pull = place = least = 0.0;
    spare = 0.0015 * rateIn;
    written = stalled = 0;
    lump = 0;
    watched = windows = dropouts = 0;
    running = false;

    // Reads between samples with a windowed sinc, so the highs stay as they were
    const auto cutoff = juce::jmin (1.0, 1.0 / step);
    for (int p = 0; p <= phases; ++p)
    {
        auto total = 0.0;
        for (int t = 0; t < taps; ++t)
        {
            const auto x = t - (taps / 2 - 1) - (double) p / phases, w = x / (taps / 2);
            const auto sinc = x == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * cutoff * x) / (juce::MathConstants<double>::pi * cutoff * x);
            const auto window = std::abs (w) >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos (juce::MathConstants<double>::pi * w) + 0.08 * std::cos (juce::MathConstants<double>::twoPi * w);
            shapes[(size_t) p][(size_t) t] = (float) (sinc * window);
            total += sinc * window;
        }
        for (auto& s : shapes[(size_t) p])
            s = (float) (s / total);
    }
}

void ClockBridge::write (const float* const* from, int count)
{
    for (size_t c = 0; c < lines.size(); ++c)
        for (int i = 0; i < count; ++i)
            lines[c][(size_t) ((written + i) & (size - 1))] = from[c] != nullptr ? from[c][i] : 0.0f;
    written += count;
    lump = juce::jmax (lump, count);
}

void ClockBridge::read (float* const* to, int count)
{
    const auto ahead = taps / 2;
    const auto needed = count * step * 1.002 + ahead + 1;
    if (! running || written - place < needed)
    {
        if (running)
        {
            ++dropouts;
            spare = juce::jmin (0.01 * inRate, spare + 0.001 * inRate);
            running = false;
            stalled = written;
        }

        // Enough to last until the next lump, as the last one may only just have come. steer() takes back what isn't needed.
        const auto start = (double) written - needed - spare - lump;
        if (written == stalled || start < 0.0)
        {
            for (size_t c = 0; c < lines.size(); ++c)
                juce::FloatVectorOperations::clear (to[c], count);
            return;
        }
        place = start;
        running = true;
        watched = windows = 0;
        least = 1.0e9;
    }

    const auto pace = step * (1.0 + pull);
    for (int i = 0; i < count; ++i)
    {
        const auto whole = (std::int64_t) place;
        const auto between = (place - (double) whole) * phases;
        const auto phase = (size_t) between;
        const auto part = (float) (between - (double) phase);
        const auto &a = shapes[phase], &b = shapes[phase + 1];
        for (size_t c = 0; c < lines.size(); ++c)
        {
            auto sum = 0.0f;
            for (int t = 0; t < taps; ++t)
                sum += lines[c][(size_t) ((whole - (taps / 2 - 1) + t) & (size - 1))] * (a[(size_t) t] + part * (b[(size_t) t] - a[(size_t) t]));
            to[c][i] = sum;
        }
        place += pace;
    }
    steer (count);
}

// The two clocks never quite agree, so this leans on the speed, by far less than anyone could hear, to keep the same distance
void ClockBridge::steer (int count)
{
    least = juce::jmin (least, (double) written - place - taps / 2);
    watched += count;
    if (watched * step < 0.25 * inRate)
        return;

    const auto extra = least - spare;
    if (extra > 0.004 * inRate || (windows < 2 && extra > 0.0))
    {
        place += extra;          // just started, or something held it up: catch up at once
        pull = 0.0;
    }
    else
        pull += 0.3 * (juce::jlimit (-0.001, 0.001, extra / (2.0 * inRate)) - pull);
    ++windows;
    watched = 0;
    least = 1.0e9;
}

//==============================================================================
namespace
{
    using Microsoft::WRL::ComPtr;
    constexpr GUID floatFormat { 3, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
    constexpr GUID wholeFormat { 1, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };

    double getNow()       // in 100 ns, as Windows stamps sound
    {
        static const auto frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency (&f); return (double) f.QuadPart; }();
        LARGE_INTEGER t;
        QueryPerformanceCounter (&t);
        return (double) t.QuadPart * 1.0e7 / frequency;
    }

    ComPtr<IMMDeviceEnumerator> makeEnumerator()
    {
        ComPtr<IMMDeviceEnumerator> e;
        CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS (&e));
        return e;
    }

    juce::String getId (IMMDevice* device)
    {
        LPWSTR id = nullptr;
        if (device == nullptr || FAILED (device->GetId (&id)))
            return {};
        const juce::String text (id);
        CoTaskMemFree (id);
        return text;
    }

    struct Event
    {
        Event() : handle (CreateEventW (nullptr, FALSE, FALSE, nullptr)) {}
        ~Event()    { CloseHandle (handle); }
        HANDLE handle;
    };

    class FastDevice final : public juce::AudioIODevice, private juce::Thread
    {
    public:
        FastDevice (const juce::String& type, const juce::String& outName, const juce::String& outId, const juce::String& inName, const juce::String& inId, bool micAlone)
            : AudioIODevice (outName.isNotEmpty() ? outName : inName, type), Thread ("Fast audio"), outputName (outName), inputName (inName), outputId (outId), inputId (inId), alone (micAlone)
        {
            // What it can do, without starting anything
            if (auto client = makeClient (outputId, false))
                if (auto format = getMixFormat (client.Get()))
                {
                    rate = format->Format.nSamplesPerSec;
                    UINT32 usual = 0, unit = 0, least = 0, most = 0;
                    if (SUCCEEDED (client->GetSharedModeEnginePeriod (&format->Format, &usual, &unit, &least, &most)) && unit > 0)
                    {
                        for (auto n = least; n <= most; n += unit)
                            if (sizes.isEmpty() || (int) n >= sizes.getLast() * 5 / 4 || n == most)
                                sizes.add ((int) n);
                    }
                    else
                        sizes.add ((int) (rate / 100.0));
                    outNames = { "Left", "Right" };
                }
            if (auto client = makeClient (inputId, true))
                if (auto format = getMixFormat (client.Get()))
                    for (int c = 0; c < juce::jmin (2, (int) format->Format.nChannels); ++c)
                        inNames.add ("Input " + juce::String (c + 1));
        }

        ~FastDevice() override    { close(); }

        juce::StringArray getOutputChannelNames() override                 { return outNames; }
        juce::StringArray getInputChannelNames() override                  { return inNames; }
        std::optional<juce::BigInteger> getDefaultInputChannels() const override     { juce::BigInteger b; b.setRange (0, inNames.size(), true); return b; }
        std::optional<juce::BigInteger> getDefaultOutputChannels() const override    { juce::BigInteger b; b.setRange (0, outNames.size(), true); return b; }
        juce::Array<double> getAvailableSampleRates() override             { return rate > 0.0 ? juce::Array<double> { rate } : juce::Array<double>(); }
        juce::Array<int> getAvailableBufferSizes() override                { return sizes; }
        int getDefaultBufferSize() override                                { return pickSize (128); }
        int getCurrentBufferSizeSamples() override                         { return period; }
        double getCurrentSampleRate() override                             { return rate; }
        int getCurrentBitDepth() override                                  { return 32; }
        juce::BigInteger getActiveOutputChannels() const override          { return outsOn; }
        juce::BigInteger getActiveInputChannels() const override           { return insOn; }
        int getOutputLatencyInSamples() override                           { return outDelay; }
        int getInputLatencyInSamples() override                            { return inDelay; }
        int getXRunCount() const noexcept override                         { return dropouts; }
        juce::String getLastError() override                               { return error; }
        bool isOpen() override                                             { return isThreadRunning(); }
        bool isPlaying() override                                          { return callback != nullptr; }

        juce::String open (const juce::BigInteger& ins, const juce::BigInteger& outs, double, int size) override
        {
            close();
            error = tryOpen (ins, outs, size);
            if (error.isNotEmpty())
                release();
            else
                startThread (Priority::highest);
            return error;
        }

        void close() override
        {
            stop();
            signalThreadShouldExit();
            SetEvent (wake.handle);
            stopThread (3000);
            release();
        }

        void start (juce::AudioIODeviceCallback* next) override
        {
            if (! isOpen() || next == nullptr || next == callback)
                return;
            stop();
            next->audioDeviceAboutToStart (this);
            const juce::ScopedLock sl (lock);
            callback = next;
        }

        void stop() override
        {
            juce::AudioIODeviceCallback* old = nullptr;
            {
                const juce::ScopedLock sl (lock);
                old = std::exchange (callback, nullptr);
            }
            if (old != nullptr)
                old->audioDeviceStopped();
        }

        const juce::String outputName, inputName;

    private:
        static ComPtr<IAudioClient3> makeClient (const juce::String& id, bool raw)
        {
            ComPtr<IMMDevice> device;
            ComPtr<IAudioClient3> client;
            if (const auto e = makeEnumerator(); id.isEmpty() || e == nullptr || FAILED (e->GetDevice (id.toWideCharPointer(), &device))
                                                 || FAILED (device->Activate (__uuidof (IAudioClient3), CLSCTX_ALL, nullptr, (void**) client.GetAddressOf())))
                return {};

            // The mic without Windows' own clean-up, which takes time and changes the sound
            AudioClientProperties wanted {};
            wanted.cbSize = sizeof (wanted);
            wanted.eCategory = AudioCategory_Media;
            if (raw)
            {
                wanted.Options = AUDCLNT_STREAMOPTIONS_RAW;
                if (SUCCEEDED (client->SetClientProperties (&wanted)))
                    return client;
                wanted.Options = AUDCLNT_STREAMOPTIONS_NONE;
            }
            client->SetClientProperties (&wanted);
            return client;
        }

        static std::optional<WAVEFORMATEXTENSIBLE> getMixFormat (IAudioClient* client)
        {
            WAVEFORMATEX* mix = nullptr;
            if (client == nullptr || FAILED (client->GetMixFormat (&mix)) || mix == nullptr)
                return {};
            WAVEFORMATEXTENSIBLE format {};
            std::memcpy (&format, mix, juce::jmin (sizeof (format), sizeof (WAVEFORMATEX) + mix->cbSize));
            CoTaskMemFree (mix);
            return format;
        }

        static bool isFloat (const WAVEFORMATEXTENSIBLE& f)
        {
            return f.Format.wFormatTag == WAVE_FORMAT_IEEE_FLOAT || (f.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE && f.SubFormat == floatFormat);
        }

        int pickSize (int wanted) const
        {
            for (auto s : sizes)
                if (s >= wanted)
                    return s;
            return sizes.isEmpty() ? 480 : sizes.getLast();
        }

        juce::String tryOpen (const juce::BigInteger& ins, const juce::BigInteger& outs, int size)
        {
            out = makeClient (outputId, false);
            const auto format = getMixFormat (out.Get());
            if (! format || ! isFloat (*format))
                return "Pick headphones or speakers too. This kind of audio can't run without them.";

            rate = format->Format.nSamplesPerSec;
            outWidth = format->Format.nChannels;
            period = pickSize (size);
            if (const auto result = out->InitializeSharedAudioStream (AUDCLNT_STREAMFLAGS_EVENTCALLBACK, (UINT32) period, &format->Format, nullptr); FAILED (result))
                return result == AUDCLNT_E_DEVICE_IN_USE ? "Another program has those headphones or speakers to itself."
                                                         : "Those headphones or speakers wouldn't open this way. Try the ordinary Windows Audio.";
            if (FAILED (out->SetEventHandle (outReady.handle)) || FAILED (out->GetService (IID_PPV_ARGS (&render))) || FAILED (out->GetService (IID_PPV_ARGS (&clock)))
                || FAILED (clock->GetFrequency (&clockRate)))
                return "Those headphones or speakers wouldn't start.";
            outsOn = outs;
            outsOn.setRange (2, juce::jmax (1, outsOn.getHighestBit() + 1), false);
            insOn = {};

            if (inputId.isNotEmpty() && ! ins.isZero())
            {
                if (! (alone && openMicAlone()) && ! openMicShared())
                    return "That microphone wouldn't open. Another program may have it to itself, or Windows may be blocking microphones for desktop apps.";
                if (FAILED (in->SetEventHandle (inReady.handle)) || FAILED (in->GetService (IID_PPV_ARGS (&capture))))
                    return "That microphone wouldn't start.";
                insOn.setRange (0, inWidth, true);
                insOn &= ins;
                if (insOn.isZero())
                    insOn.setBit (0);
            }

            bridge.prepare (juce::jmax (1, inWidth), inWidth > 0 ? (double) inFormat.Format.nSamplesPerSec : rate, rate);
            arrived.setSize (2, 1 << 14);
            heard.setSize (2, period);
            played.setSize (2, period);
            inDelay = capture != nullptr ? (int) (0.012 * rate) : 0;
            outDelay = 2 * period;
            inTotal = outTotal = 0.0;
            numTimed = gaps = ignored = dropouts = 0;
            sent = 0;
            stampPlace = -1;

            // One buffer of silence to start on
            BYTE* data = nullptr;
            if (SUCCEEDED (render->GetBuffer ((UINT32) period, &data)))
            {
                render->ReleaseBuffer ((UINT32) period, AUDCLNT_BUFFERFLAGS_SILENT);
                sent = period;
            }
            if ((in != nullptr && FAILED (in->Start())) || FAILED (out->Start()))
                return "The audio device wouldn't start.";
            return {};
        }

        bool openMicShared()
        {
            in = makeClient (inputId, true);
            const auto format = getMixFormat (in.Get());
            if (! format || ! isFloat (*format))
                return false;
            inFormat = *format;
            UINT32 usual = 0, unit = 0, least = 0, most = 0;
            if (FAILED (in->GetSharedModeEnginePeriod (&inFormat.Format, &usual, &unit, &least, &most))
                || FAILED (in->InitializeSharedAudioStream (AUDCLNT_STREAMFLAGS_EVENTCALLBACK, least, &inFormat.Format, nullptr)))
            {
                in = makeClient (inputId, true);
                if (in == nullptr || FAILED (in->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, &inFormat.Format, nullptr)))
                    return false;
            }
            inWidth = juce::jmin (2, (int) inFormat.Format.nChannels);
            return true;
        }

        // Straight from the mic, in whatever form it speaks. Nothing else can use it meanwhile.
        bool openMicAlone()
        {
            in = makeClient (inputId, false);
            const auto mix = getMixFormat (in.Get());
            if (! mix)
                return false;

            for (const auto r : { mix->Format.nSamplesPerSec, (DWORD) 48000, (DWORD) 44100, (DWORD) 96000, (DWORD) 32000 })
                for (const auto channels : { 2, 1 })
                    for (const auto bits : { 24, 32, 16 })
                    {
                        WAVEFORMATEXTENSIBLE f {};
                        f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
                        f.Format.cbSize = sizeof (f) - sizeof (WAVEFORMATEX);
                        f.Format.nChannels = (WORD) channels;
                        f.Format.nSamplesPerSec = r;
                        f.Format.wBitsPerSample = f.Samples.wValidBitsPerSample = (WORD) bits;
                        f.Format.nBlockAlign = (WORD) (channels * bits / 8);
                        f.Format.nAvgBytesPerSec = r * f.Format.nBlockAlign;
                        f.SubFormat = wholeFormat;
                        f.dwChannelMask = channels == 2 ? 3u : 4u;
                        for (const auto plain : { false, true })
                        {
                            if (plain)
                            {
                                if (bits != 16)
                                    continue;
                                f.Format.wFormatTag = WAVE_FORMAT_PCM;
                                f.Format.cbSize = 0;
                            }
                            if (in->IsFormatSupported (AUDCLNT_SHAREMODE_EXCLUSIVE, &f.Format, nullptr) == S_OK && startAlone (f))
                                return true;
                            if (in == nullptr)
                                in = makeClient (inputId, false);
                            if (in == nullptr)
                                return false;
                        }
                    }
            in = nullptr;
            return false;
        }

        bool startAlone (const WAVEFORMATEXTENSIBLE& f)
        {
            REFERENCE_TIME usual = 0, least = 0;
            if (FAILED (in->GetDevicePeriod (&usual, &least)))
                return false;
            auto length = least;
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                const auto result = in->Initialize (AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, length, length, &f.Format, nullptr);
                if (SUCCEEDED (result))
                {
                    inFormat = f;
                    inWidth = f.Format.nChannels;
                    return true;
                }
                UINT32 frames = 0;
                const auto unaligned = result == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && SUCCEEDED (in->GetBufferSize (&frames));
                in = makeClient (inputId, false);     // it can only be tried once
                if (! unaligned || in == nullptr)
                    return false;
                length = (REFERENCE_TIME) (1.0e7 * frames / f.Format.nSamplesPerSec + 0.5);
            }
            return false;
        }

        void release()
        {
            for (auto* client : { out.Get(), in.Get() })
                if (client != nullptr)
                    client->Stop();
            render = nullptr;
            clock = nullptr;
            capture = nullptr;
            out = nullptr;
            in = nullptr;
            inWidth = 0;
        }

        //======================================================================
        void run() override
        {
            CoInitializeEx (nullptr, COINIT_MULTITHREADED);
            DWORD task = 0;
            const auto priority = AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);
            if (priority != nullptr)
                AvSetMmThreadPriority (priority, AVRT_PRIORITY_CRITICAL);

            const std::array<HANDLE, 3> events { wake.handle, outReady.handle, inReady.handle };
            auto lost = false;
            while (! threadShouldExit() && ! lost)
            {
                const auto which = WaitForMultipleObjects ((DWORD) events.size(), events.data(), FALSE, 1000);
                if (threadShouldExit())
                    break;
                lost = ! takeInput() || (which == WAIT_OBJECT_0 + 1 && ! giveOutput()) || which == WAIT_FAILED;
                if (which == WAIT_TIMEOUT)
                {
                    UINT32 waiting = 0;
                    lost = FAILED (out->GetCurrentPadding (&waiting));
                }
            }

            if (lost)
            {
                const juce::ScopedLock sl (lock);
                if (callback != nullptr)
                    callback->audioDeviceError ("The audio device stopped.");
            }
            if (priority != nullptr)
                AvRevertMmThreadCharacteristics (priority);
            CoUninitialize();
        }

        bool takeInput()
        {
            if (capture == nullptr)
                return true;

            UINT32 waiting = 0;
            for (int packets = 0; packets < 64; ++packets)
            {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                UINT64 place = 0, time = 0;
                if (const auto result = capture->GetNextPacketSize (&waiting); FAILED (result))
                    return false;
                if (waiting == 0)
                    return true;
                const auto result = capture->GetBuffer (&data, &frames, &flags, &place, &time);
                if (FAILED (result))
                    return false;
                if (result == AUDCLNT_S_BUFFER_EMPTY)
                    return true;

                const auto count = juce::jmin ((int) frames, arrived.getNumSamples());
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0)
                    arrived.clear();
                else
                    convert (data, count);
                if ((flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) == 0)
                {
                    stampPlace = bridge.getWritten();
                    stampTime = (double) time;
                }
                bridge.write (arrived.getArrayOfReadPointers(), count);
                capture->ReleaseBuffer (frames);
            }
            return true;
        }

        void convert (const BYTE* data, int count)
        {
            const auto width = (int) inFormat.Format.nChannels, bytes = inFormat.Format.wBitsPerSample / 8;
            for (int c = 0; c < inWidth; ++c)
            {
                auto* to = arrived.getWritePointer (c);
                const auto* from = data + c * bytes;
                for (int i = 0; i < count; ++i, from += width * bytes)
                {
                    if (isFloat (inFormat))
                        std::memcpy (to + i, from, sizeof (float));
                    else if (bytes == 2)
                        to[i] = (float) juce::ByteOrder::littleEndianShort (from) / 32768.0f;
                    else if (bytes == 3)
                        to[i] = (float) juce::ByteOrder::littleEndian24Bit (from) / 8388608.0f;
                    else
                        to[i] = (float) ((double) (std::int32_t) juce::ByteOrder::littleEndianInt (from) / 2147483648.0);
                }
            }
        }

        bool giveOutput()
        {
            UINT32 waiting = 0;
            if (FAILED (out->GetCurrentPadding (&waiting)))
                return false;
            if ((int) waiting >= period)
                return true;                    // still a whole buffer ahead

            BYTE* data = nullptr;
            if (const auto result = render->GetBuffer ((UINT32) period, &data); FAILED (result))
                return result == AUDCLNT_E_BUFFER_TOO_LARGE;

            time();
            played.clear();
            if (capture != nullptr)
                bridge.read (heard.getArrayOfWritePointers(), period);
            {
                const juce::ScopedLock sl (lock);
                if (callback != nullptr)
                {
                    std::array<const float*, 2> ins {};
                    std::array<float*, 2> outs {};
                    auto numIns = 0, numOuts = 0;
                    for (int c = 0; c < 2; ++c)
                    {
                        if (insOn[c])
                            ins[(size_t) numIns++] = heard.getReadPointer (c);
                        if (outsOn[c])
                            outs[(size_t) numOuts++] = played.getWritePointer (c);
                    }
                    callback->audioDeviceIOCallbackWithContext (ins.data(), numIns, outs.data(), numOuts, period, {});
                }
            }

            auto* to = reinterpret_cast<float*> (data);
            const auto *left = played.getReadPointer (0), *right = played.getReadPointer (1);
            for (int i = 0; i < period; ++i, to += outWidth)
            {
                to[0] = outWidth == 1 ? 0.5f * (left[i] + right[i]) : left[i];
                for (int c = 1; c < outWidth; ++c)
                    to[c] = c == 1 ? right[i] : 0.0f;
            }
            const auto result = render->ReleaseBuffer ((UINT32) period, 0);
            sent += period;
            // Settling in for the first second doesn't count
            const auto all = bridge.getDropouts() + gaps;
            if (sent < (std::int64_t) rate)
                ignored = all;
            dropouts = all - ignored;
            return SUCCEEDED (result);
        }

        // How old the next input sample is, and when the next output one will be heard, by Windows' own clock
        void time()
        {
            UINT64 position = 0, when = 0;
            const auto now = getNow();
            if (FAILED (clock->GetPosition (&position, &when)) || position == 0)
                return;
            const auto playing = (double) position / (double) clockRate * rate;
            const auto untilHeard = ((double) when - now) * 1.0e-7 * rate + (double) sent - playing;
            if (untilHeard < 0.0)               // it ran dry: Windows had nothing to play
            {
                sent = (std::int64_t) std::ceil (playing);
                ++gaps;
                return;
            }

            auto age = 0.0;
            if (capture != nullptr)
            {
                if (stampPlace < 0 || bridge.getPlace() == 0.0)
                    return;
                const auto inRate = (double) inFormat.Format.nSamplesPerSec;
                age = ((now - stampTime) * 1.0e-7 + ((double) stampPlace - bridge.getPlace()) / inRate) * rate;
            }
            inTotal += age;
            outTotal += untilHeard;
            if (++numTimed * period >= rate / 2)
            {
                inDelay = juce::jmax (0, juce::roundToInt (inTotal / numTimed));
                outDelay = juce::jmax (0, juce::roundToInt (outTotal / numTimed));
                inTotal = outTotal = 0.0;
                numTimed = 0;
            }
        }

        const juce::String outputId, inputId;
        const bool alone;
        juce::StringArray outNames, inNames;
        juce::Array<int> sizes;
        juce::String error;
        double rate = 0.0;
        int period = 0, outWidth = 2, inWidth = 0;
        juce::BigInteger insOn, outsOn;

        ComPtr<IAudioClient3> out, in;
        ComPtr<IAudioRenderClient> render;
        ComPtr<IAudioClock> clock;
        ComPtr<IAudioCaptureClient> capture;
        WAVEFORMATEXTENSIBLE inFormat {};
        UINT64 clockRate = 1;
        Event wake, outReady, inReady;

        ClockBridge bridge;
        juce::AudioBuffer<float> arrived, heard, played;
        std::int64_t sent = 0, stampPlace = -1;
        double stampTime = 0.0, inTotal = 0.0, outTotal = 0.0;
        int numTimed = 0, gaps = 0, ignored = 0;
        std::atomic<int> inDelay { 0 }, outDelay { 0 }, dropouts { 0 };

        juce::CriticalSection lock;
        juce::AudioIODeviceCallback* callback = nullptr;
    };
}

//==============================================================================
FastAudioType::FastAudioType (bool micAlone) : AudioIODeviceType (micAlone ? aloneName : sharedName), alone (micAlone),
    watcher (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared))
{
    if (watcher != nullptr)
        watcher->addListener (this);
}

FastAudioType::~FastAudioType()
{
    if (watcher != nullptr)
        watcher->removeListener (this);
}

void FastAudioType::scanForDevices()
{
    if (watcher != nullptr)
        watcher->scanForDevices();

    const auto enumerator = makeEnumerator();
    for (const auto inputs : { false, true })
    {
        auto& f = found[inputs ? 1 : 0];
        f = {};
        ComPtr<IMMDeviceCollection> all;
        ComPtr<IMMDevice> usual;
        const auto flow = inputs ? eCapture : eRender;
        if (enumerator == nullptr || FAILED (enumerator->EnumAudioEndpoints (flow, DEVICE_STATE_ACTIVE, &all)))
            continue;
        enumerator->GetDefaultAudioEndpoint (flow, eMultimedia, &usual);
        const auto usualId = getId (usual.Get());

        UINT count = 0;
        all->GetCount (&count);
        for (UINT i = 0; i < count; ++i)
        {
            ComPtr<IMMDevice> device;
            ComPtr<IPropertyStore> store;
            if (FAILED (all->Item (i, &device)) || FAILED (device->OpenPropertyStore (STGM_READ, &store)))
                continue;
            constexpr PROPERTYKEY friendlyName { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
            PROPVARIANT value;
            PropVariantInit (&value);
            if (SUCCEEDED (store->GetValue (friendlyName, &value)) && value.vt == VT_LPWSTR)
            {
                f.names.add (juce::String (value.pwszVal));
                f.ids.add (getId (device.Get()));
                if (f.ids[f.ids.size() - 1] == usualId)
                    f.first = f.ids.size() - 1;
            }
            PropVariantClear (&value);
        }
        f.names.appendNumbersToDuplicates (false, false);
    }
}

juce::StringArray FastAudioType::getDeviceNames (bool inputs) const    { return found[inputs ? 1 : 0].names; }
int FastAudioType::getDefaultDeviceIndex (bool inputs) const           { return found[inputs ? 1 : 0].first; }

int FastAudioType::getIndexOfDevice (juce::AudioIODevice* device, bool inputs) const
{
    const auto* fast = dynamic_cast<FastDevice*> (device);
    return fast != nullptr ? found[inputs ? 1 : 0].names.indexOf (inputs ? fast->inputName : fast->outputName) : -1;
}

juce::AudioIODevice* FastAudioType::createDevice (const juce::String& output, const juce::String& input)
{
    const auto o = found[0].names.indexOf (output), i = found[1].names.indexOf (input);
    if (o < 0 && i < 0)
        return nullptr;
    return new FastDevice (getTypeName(), o >= 0 ? output : juce::String(), found[0].ids[o], i >= 0 ? input : juce::String(), found[1].ids[i], alone);
}

juce::String findFlexAsioDevice (const juce::String& settings, bool input)
{
    juce::String section;
    for (const auto& line : juce::StringArray::fromLines (settings))
    {
        const auto text = line.trim();
        if (text.startsWithChar ('['))
            section = text.fromFirstOccurrenceOf ("[", false, false).upToFirstOccurrenceOf ("]", false, false).trim();
        else if (section == (input ? "input" : "output") && text.upToFirstOccurrenceOf ("=", false, false).trim() == "device")
        {
            const auto value = text.fromFirstOccurrenceOf ("=", false, false).trim();
            const auto quote = value.substring (0, 1);
            if (quote == "\"" || quote == "'")
                return value.substring (1).upToFirstOccurrenceOf (quote, false, false);
        }
    }
    return {};
}

void DeviceManager::createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& list)
{
    AudioDeviceManager::createAudioDeviceTypes (list);
    list.add (new FastAudioType (false));
    list.add (new FastAudioType (true));
}

} // namespace deadbeat
