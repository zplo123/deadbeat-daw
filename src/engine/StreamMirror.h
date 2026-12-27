#pragma once

#include "Engine.h"

namespace deadbeat
{

// Reads the stream feed at another device's speed. The two devices' clocks never quite agree, so it plays a touch
// faster or slower, far less than anyone can hear, to stay the same distance behind.
class FeedReader
{
public:
    explicit FeedReader (StreamFeed& f) : feed (f) {}

    void reset()    { primed = false; }
    void read (float* left, float* right, int numSamples, double sampleRate);

private:
    static constexpr int most = 8192;

    StreamFeed& feed;
    std::array<std::array<float, most + 4>, 2> in {};     // the first four are left over from last time
    double along = 0.0, average = 0.0;
    float gain = 0.0f;
    bool primed = false;
};

// Plays the song on a second Windows output, for OBS, Discord and the like to pick up.
class StreamMirror final : private juce::AudioIODeviceCallback
{
public:
    explicit StreamMirror (Engine&);
    ~StreamMirror() override;

    juce::StringArray getOutputs();                       // looks again each time
    juce::Result open (const juce::String& output);
    void close();
    bool isRunning() const                 { return device != nullptr && device->isPlaying() && ! broken; }
    const juce::String& getOutput() const  { return name; }   // the one that's meant to be open, or nothing

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void audioDeviceError (const juce::String&) override    { broken = true; }

    StreamFeed& feed;
    FeedReader reader { feed };
    std::unique_ptr<juce::AudioIODeviceType> type;
    std::unique_ptr<juce::AudioIODevice> device;
    juce::String name;
    double rate = 48000.0;
    std::atomic<bool> broken { false };
};

} // namespace deadbeat
