#include "StreamMirror.h"

namespace deadbeat
{

void FeedReader::read (float* left, float* right, int numSamples, double sampleRate)
{
    const auto silence = [&] (int from)
    {
        std::fill (left + from, left + numSamples, 0.0f);
        std::fill (right + from, right + numSamples, 0.0f);
    };

    for (int done = 0; done < numSamples;)
    {
        const auto count = juce::jmin (1024, numSamples - done);
        const auto ratio = feed.rate / sampleRate;

        // Far enough behind that neither device's bursts can empty it
        const auto distance = 2.0 * juce::jmax ((double) feed.blockSize, numSamples * ratio) + 512.0;
        auto ready = feed.getNumReady();
        if (ready > distance * 3.0)
        {
            feed.skip ((int) (ready - distance));
            primed = false;
            ready = feed.getNumReady();
        }

        if (! primed)
        {
            if (ready < distance)
                return silence (done);
            primed = true;
            average = distance;
            along = 0.0;
            gain = 0.0f;
            for (auto& side : in)
                side.fill (0.0f);
        }

        average += 0.02 * (ready - average);
        const auto step = ratio * (1.0 + juce::jlimit (-0.004, 0.004, 0.01 * (average - distance) / distance));
        const auto needed = juce::jmin (most, (int) (along + count * step));
        if (needed > ready)
        {
            primed = false;
            return silence (done);
        }

        feed.read (in[0].data() + 4, in[1].data() + 4, needed);
        for (int i = 0; i < count; ++i)
        {
            gain = juce::jmin (1.0f, gain + 0.002f);
            const auto at = along + i * step + 1.0;
            left[done + i] = gain * interpolate (in[0].data(), most + 4, at);
            right[done + i] = gain * interpolate (in[1].data(), most + 4, at);
        }
        along += count * step - needed;
        for (auto& side : in)
            std::copy (side.begin() + needed, side.begin() + needed + 4, side.begin());
        done += count;
    }
}

//==============================================================================
StreamMirror::StreamMirror (Engine& engine) : feed (engine.stream) {}
StreamMirror::~StreamMirror()    { close(); }

juce::StringArray StreamMirror::getOutputs()
{
    if (type == nullptr)
        type.reset (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared));
    if (type == nullptr)
        return {};
    type->scanForDevices();
    return type->getDeviceNames (false);
}

juce::Result StreamMirror::open (const juce::String& output)
{
    close();
    name = output;
    if (! getOutputs().contains (output))
        return juce::Result::fail (output + " isn't connected.");

    device.reset (type->createDevice (output, {}));
    if (device == nullptr)
        return juce::Result::fail ("Couldn't open " + output + ".");

    const auto rates = device->getAvailableSampleRates();
    const auto wanted = rates.contains (48000.0) || rates.isEmpty() ? 48000.0 : rates[0];
    juce::BigInteger outputs;
    outputs.setRange (0, 2, true);
    if (const auto error = device->open ({}, outputs, wanted, device->getDefaultBufferSize()); error.isNotEmpty())
    {
        device = nullptr;
        return juce::Result::fail (error);
    }

    broken = false;
    feed.wanted = true;
    device->start (this);
    return juce::Result::ok();
}

void StreamMirror::close()
{
    feed.wanted = false;
    if (device != nullptr)
    {
        device->stop();
        device->close();
        device = nullptr;
    }
    name.clear();
    feed.skip (StreamFeed::size);
}

void StreamMirror::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    rate = d->getCurrentSampleRate();
    reader.reset();
}

void StreamMirror::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (numOutputs > 1 && outputs[0] != nullptr && outputs[1] != nullptr)
        reader.read (outputs[0], outputs[1], numSamples, rate);
    for (int c = numOutputs > 1 ? 2 : 0; c < numOutputs; ++c)
        if (outputs[c] != nullptr)
            juce::FloatVectorOperations::clear (outputs[c], numSamples);
}

} // namespace deadbeat
