#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

namespace deadbeat
{

// How late the sound is, in samples
struct Latency
{
    double rate = 0.0;                                         // 0 if no device is open
    bool hasInput = false;
    int input = 0, output = 0;                                 // what the driver says
    int effects = 0;                                           // what the mixer adds to the song
    int live = 0;                                              // and to your own voice, which doesn't wait for the rest
    std::optional<int> measured;                               // the device's true round trip, if it's been measured
    bool mayHaveMoved = false;                                 // the device was opened again since, and it isn't one that comes back the same

    int getDevice() const                { return measured.value_or (input + output); }
    int getRoundTrip() const             { return getDevice() + live; }        // from the mic to your ears
    int getTakeDelay() const             { return getDevice() + effects; }     // from the song playing something to your answer coming in
    double toMs (int samples) const      { return rate > 0.0 ? 1000.0 * samples / rate : 0.0; }
    bool operator== (const Latency&) const = default;
};

// Finds the true round trip: plays a few chirps, and looks for them in what the mic picks up.
class LatencyTest
{
public:
    static constexpr double longest = 0.6;                     // the longest delay it can find, in seconds

    explicit LatencyTest (double sampleRate);

    // Audio thread. An input can be null, and the outputs are replaced.
    void process (const std::array<const float*, 2>& heard, float* left, float* right, int numSamples);

    bool isDone() const                  { return position >= length; }
    double getProgress() const           { return juce::jlimit (0.0, 1.0, (double) position / length); }

    // Once it's done: the delay in samples, or nothing if the chirps weren't clearly heard
    std::optional<int> findDelay() const;

private:
    std::vector<int> starts;
    std::vector<float> chirp;
    std::array<std::vector<float>, 2> captured;
    const double rate;
    int length = 0;
    std::atomic<int> position { 0 };
};

} // namespace deadbeat
