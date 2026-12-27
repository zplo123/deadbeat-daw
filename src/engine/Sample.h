#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace deadbeat
{

// A decoded sound. Never changes after loading, so any thread can read it.
struct SampleData
{
    juce::String path, name;
    double rate = 44100.0;
    double speed = 1.0;                              // how many seconds of the file each second of this is, once stretched
    juce::AudioBuffer<float> audio;                  // one or two channels
    std::vector<juce::Range<float>> outline;         // lowest and highest point of each slice, for drawing

    double getSeconds() const    { return audio.getNumSamples() / rate; }
    void drawOutline();
};

using SamplePtr = std::shared_ptr<const SampleData>;

// Opens wav, aif, mp3, flac and ogg files, including paths longer than Windows normally allows.
std::unique_ptr<juce::AudioFormatReader> openAudioFile (const juce::String& path);

// Loads a sound, or its first part if it's longer than the limit. Returns null and fills in error if it can't be read.
inline constexpr double longestHit = 60.0, longestClip = 20.0 * 60.0;   // seconds
SamplePtr loadSample (const juce::String& path, juce::String& error, double longestSeconds = longestHit);

// Smooth curve through four neighbouring samples
inline float interpolate (const float* data, int length, double position)
{
    const auto index = (int) position;
    const auto t = (float) (position - index);
    const auto at = [&] (int i) { return data[juce::jlimit (0, length - 1, i)]; };
    const auto a = at (index - 1), b = at (index), c = at (index + 1), d = at (index + 2);
    const auto c1 = 0.5f * (c - a);
    const auto c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
    const auto c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * t + c2) * t + c1) * t + b;
}

} // namespace deadbeat
