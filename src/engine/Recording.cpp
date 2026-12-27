#include "Recording.h"

namespace deadbeat
{

Recording::Recording (const juce::File& f, double r, int n) : file (f), numChannels (n), rate (r) {}
Recording::~Recording()    { finish(); }

std::shared_ptr<Recording> Recording::create (const juce::File& file, double rate, int numChannels, juce::String& error)
{
    std::shared_ptr<Recording> made (new Recording (file, rate, numChannels));
    file.getParentDirectory().createDirectory();

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream != nullptr)
        if (auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (numChannels).withBitsPerSample (24)))
        {
            made->thread.startThread();
            made->writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), made->thread, (int) (rate * 4.0));
            return made;
        }

    error = "Couldn't write to " + file.getFullPathName();
    return nullptr;
}

void Recording::write (const float* const* channels, int numSamples)
{
    const juce::SpinLock::ScopedTryLockType hold (lock);
    if (! hold.isLocked() || writer == nullptr)
        return;

    if (! writer->write (channels, numSamples))
        lost = true;
    written += numSamples;
    for (int c = 0; c < numChannels; ++c)
        loudest[(size_t) c] = juce::jmax (loudest[(size_t) c].load(), juce::FloatVectorOperations::findMaximum (channels[c], numSamples),
                                          -juce::FloatVectorOperations::findMinimum (channels[c], numSamples));
}

void Recording::finish()
{
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> closing;
    {
        const juce::SpinLock::ScopedLockType hold (lock);
        std::swap (closing, writer);
    }
    closing = nullptr;        // writes out what's left
    thread.stopThread (5000);
}

int Recording::getOnlySide() const
{
    if (numChannels < 2)
        return 0;
    const auto left = loudest[0].load(), right = loudest[1].load();
    return left > 0.01f && right < left * 0.02f ? 1 : right > 0.01f && left < right * 0.02f ? 2 : 0;
}

} // namespace deadbeat
