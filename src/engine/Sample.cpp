#include "Sample.h"

namespace deadbeat
{

namespace
{
    // Microsoft ADPCM, a 4-bit compression some older sample packs use and JUCE can't read.
    // These files are small, so the whole sound is decoded up front.
    class AdpcmReader final : public juce::AudioFormatReader
    {
    public:
        static std::unique_ptr<AudioFormatReader> open (std::unique_ptr<juce::InputStream> stream)
        {
            auto& in = *stream;
            const auto tag = [&in] { char text[5] {}; in.read (text, 4); return juce::String (text); };

            if (! in.setPosition (0) || tag() != "RIFF")
                return nullptr;

            in.readInt();
            if (tag() != "WAVE")
                return nullptr;

            Layout layout;
            juce::int64 frames = -1;

            while (! in.isExhausted())
            {
                const auto name = tag();
                const auto size = (juce::int64) (juce::uint32) in.readInt();
                const auto next = in.getPosition() + size + (size & 1);

                if (name == "fmt ")
                {
                    if (in.readShort() != 2)
                        return nullptr;

                    layout.channels = in.readShort();
                    layout.rate = in.readInt();
                    in.readInt();
                    layout.blockSize = (juce::uint16) in.readShort();
                    in.readInt();   // bits per sample, then the size of what follows
                    layout.framesPerBlock = (juce::uint16) in.readShort();
                    const auto numPairs = juce::jlimit (0, 256, (int) in.readShort());
                    for (int i = 0; i < numPairs; ++i)
                    {
                        const auto first = (int) in.readShort();
                        layout.coefficients.emplace_back (first, (int) in.readShort());
                    }
                }
                else if (name == "fact")
                    frames = (juce::uint32) in.readInt();
                else if (name == "data")
                {
                    if (layout.channels < 1 || layout.channels > 2 || layout.rate <= 0 || layout.coefficients.empty()
                        || layout.blockSize < 7 * layout.channels || layout.framesPerBlock < 2)
                        return nullptr;

                    juce::MemoryBlock data;
                    in.readIntoMemoryBlock (data, (juce::pointer_sized_int) size);
                    return std::unique_ptr<AudioFormatReader> (new AdpcmReader (stream.release(), layout, data, frames));
                }

                if (! in.setPosition (next))
                    break;
            }

            return nullptr;
        }

        bool readSamples (int* const* destination, int numDestinationChannels, int startOffset, juce::int64 start, int count) override
        {
            for (int c = 0; c < numDestinationChannels; ++c)
                if (destination[c] != nullptr)
                    for (int i = 0; i < count; ++i)
                    {
                        const auto frame = start + i;
                        const auto value = c < (int) numChannels && frame >= 0 && frame < lengthInSamples
                                             ? decoded[(size_t) (frame * numChannels + c)] : (juce::int16) 0;
                        destination[c][startOffset + i] = value * 65536;
                    }
            return true;
        }

    private:
        struct Layout
        {
            int channels = 0, rate = 0, blockSize = 0, framesPerBlock = 0;
            std::vector<std::pair<int, int>> coefficients;
        };

        AdpcmReader (juce::InputStream* source, const Layout& layout, const juce::MemoryBlock& data, juce::int64 frames)
            : AudioFormatReader (source, "WAV file")
        {
            const auto* bytes = static_cast<const juce::uint8*> (data.getData());
            for (size_t at = 0; at + (size_t) (7 * layout.channels) <= data.getSize(); at += (size_t) layout.blockSize)
                decodeBlock (bytes + at, juce::jmin ((size_t) layout.blockSize, data.getSize() - at), layout);

            sampleRate = layout.rate;
            bitsPerSample = 16;
            numChannels = (unsigned int) layout.channels;
            lengthInSamples = (juce::int64) decoded.size() / layout.channels;
            if (frames > 0)
                lengthInSamples = juce::jmin (lengthInSamples, frames);
        }

        void decodeBlock (const juce::uint8* block, size_t size, const Layout& layout)
        {
            static constexpr int adaptation[] { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
            struct State { std::pair<int, int> coefficient; int delta = 0, newest = 0, older = 0; };
            std::array<State, 2> states;
            const auto channels = (size_t) layout.channels;
            const auto word = [&] (size_t index) { return (int) (juce::int16) juce::ByteOrder::littleEndianShort (block + channels + index * 2); };

            for (size_t c = 0; c < channels; ++c)
                states[c] = { layout.coefficients[juce::jmin ((size_t) block[c], layout.coefficients.size() - 1)],
                              word (c), word (channels + c), word (2 * channels + c) };

            for (size_t c = 0; c < channels; ++c)
                decoded.push_back ((juce::int16) states[c].older);
            for (size_t c = 0; c < channels; ++c)
                decoded.push_back ((juce::int16) states[c].newest);

            const auto wanted = (size_t) (layout.framesPerBlock - 2) * channels;
            for (size_t n = 0; n < wanted && 7 * channels + n / 2 < size; ++n)
            {
                const auto byte = block[7 * channels + n / 2];
                const auto nibble = n % 2 == 0 ? byte >> 4 : byte & 15;
                auto& s = states[n % channels];
                const auto predicted = (s.newest * s.coefficient.first + s.older * s.coefficient.second) / 256;
                const auto value = juce::jlimit (-32768, 32767, predicted + (nibble >= 8 ? nibble - 16 : nibble) * s.delta);
                s.delta = juce::jlimit (16, 1 << 20, adaptation[nibble] * s.delta / 256);
                s.older = std::exchange (s.newest, value);
                decoded.push_back ((juce::int16) value);
            }
        }

        std::vector<juce::int16> decoded;
    };
}

std::unique_ptr<juce::AudioFormatReader> openAudioFile (const juce::String& path)
{
    // Each thread gets its own formats, as they aren't guaranteed to be shareable
    thread_local const auto formats = []
    {
        auto manager = std::make_unique<juce::AudioFormatManager>();
        manager->registerBasicFormats();
        return manager;
    }();

    // The \\?\ prefix lifts Windows' 260-character limit
    const auto file = juce::File::createFileWithoutCheckingPath (path.startsWith ("\\\\") ? path : "\\\\?\\" + path);
    auto stream = std::make_unique<juce::FileInputStream> (file);

    if (! stream->openedOk())
        return nullptr;

    // Trusts the contents over the extension: packs often have mislabelled files
    if (auto* reader = formats->createReaderFor (std::move (stream)))
        return std::unique_ptr<juce::AudioFormatReader> (reader);

    return AdpcmReader::open (std::make_unique<juce::FileInputStream> (file));
}

SamplePtr loadSample (const juce::String& path, juce::String& error, double longestSeconds)
{
    const auto reader = openAudioFile (path);

    if (reader == nullptr || reader->numChannels == 0 || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
    {
        error = "Couldn't read this sound. The file is missing, damaged or in an unusual format.";
        return nullptr;
    }

    const auto length = (int) juce::jmin ((double) reader->lengthInSamples, reader->sampleRate * longestSeconds);
    auto sample = std::make_shared<SampleData>();
    sample->path = path;
    sample->name = path.fromLastOccurrenceOf ("\\", false, false).upToLastOccurrenceOf (".", false, false);
    sample->rate = reader->sampleRate;
    sample->audio.setSize (juce::jmin (2, (int) reader->numChannels), length);
    reader->read (&sample->audio, 0, length, 0, true, true);
    sample->drawOutline();
    return sample;
}

void SampleData::drawOutline()
{
    const auto length = audio.getNumSamples();
    outline.clear();
    const auto slices = juce::jlimit (512, 30000, (int) (length / rate * 50.0));
    for (int i = 0; i < slices; ++i)
    {
        const auto from = (int) ((juce::int64) length * i / slices);
        const auto count = juce::jmax (1, (int) ((juce::int64) length * (i + 1) / slices) - from);
        const auto start = juce::jmin (from, length - 1);
        juce::Range<float> slice;
        for (int c = 0; c < audio.getNumChannels(); ++c)
            slice = slice.getUnionWith (juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (c, start), juce::jmin (count, length - start)));
        outline.push_back (slice);
    }
}

} // namespace deadbeat
