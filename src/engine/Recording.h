#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace deadbeat
{

// Writes what comes in to a 24-bit WAV file, on a thread of its own so the audio thread never waits for the disk.
class Recording
{
public:
    // Null, with an error, if the file can't be made
    static std::shared_ptr<Recording> create (const juce::File&, double sampleRate, int numChannels, juce::String& error);
    ~Recording();

    void write (const float* const* channels, int numSamples);     // audio thread
    void finish();                                                 // closes the file

    double getSeconds() const    { return (double) written.load() / rate; }
    bool hasLostSound() const    { return lost; }                  // the disk couldn't keep up
    int getOnlySide() const;                                       // 1 or 2 if only the left or right had anything on it, else 0

    const juce::File file;
    const int numChannels;

private:
    Recording (const juce::File&, double sampleRate, int numChannels);

    const double rate;
    juce::TimeSliceThread thread { "Recording" };
    juce::SpinLock lock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    std::atomic<juce::int64> written { 0 };
    std::array<std::atomic<float>, 2> loudest {};
    std::atomic<bool> lost { false };
};

} // namespace deadbeat
