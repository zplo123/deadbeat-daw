#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace deadbeat
{

// Reads a sound that arrives in lumps on one clock, smoothly and on another clock, staying as close behind it as it can.
// Used by one thread at a time.
class ClockBridge
{
public:
    void prepare (int channels, double rateIn, double rateOut);
    void write (const float* const* from, int count);                // null channels are silent
    void read (float* const* to, int count);

    double getPlace() const           { return place; }              // of the next sample read, counted from the first one written
    std::int64_t getWritten() const   { return written; }
    int getDropouts() const           { return dropouts; }

private:
    static constexpr int taps = 16, phases = 256, size = 1 << 15;
    void steer (int count);

    std::vector<std::vector<float>> lines;
    std::array<std::array<float, taps>, phases + 1> shapes {};
    double inRate = 48000.0, step = 1.0, pull = 0.0, place = 0.0;
    double spare = 0.0, least = 0.0;                                 // how much to keep in hand, and the least there was lately
    std::int64_t written = 0, stalled = 0;                           // where it ran out
    int lump = 0;                                                    // the most that arrives at once
    int watched = 0, windows = 0, dropouts = 0;
    bool running = false;
};

// Windows audio with the shortest delay it allows. The mic and headphones each run at their own quickest, where the usual
// kinds make both as slow as the slowest. The delay it gives comes from the times Windows puts on the sound itself.
class FastAudioType final : public juce::AudioIODeviceType, private juce::AudioIODeviceType::Listener
{
public:
    static constexpr const char* name = "Fast Windows Audio";
    static constexpr int quickBuffer = 128, steadyBuffer = 256;    // the second leaves big songs room on slower computers
    static bool isFast (const juce::String& type)    { return type == name; }

    FastAudioType();
    ~FastAudioType() override;

    void scanForDevices() override;
    juce::StringArray getDeviceNames (bool inputs) const override;
    int getDefaultDeviceIndex (bool inputs) const override;
    int getIndexOfDevice (juce::AudioIODevice*, bool inputs) const override;
    bool hasSeparateInputsAndOutputs() const override    { return true; }
    juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override;

private:
    void audioDeviceListChanged() override    { callDeviceChangeListeners(); }

    struct Found { juce::StringArray names, ids; int first = 0; };
    std::array<Found, 2> found;                          // outputs, then inputs
    std::unique_ptr<juce::AudioIODeviceType> watcher;    // hears about devices coming and going
};

// The Windows device that FlexASIO's settings file picks, or empty if it leaves it to Windows
juce::String findFlexAsioDevice (const juce::String& settings, bool input);

// The smallest of a driver's buffer sizes that's still safe, or 0 if it doesn't give any. Left alone, many pick 512 or more.
int findQuickBuffer (const juce::Array<int>& sizes);

// The ASIO driver made for the audio interface that Windows is using, or empty if there isn't one. Drivers stay installed
// long after their interface is gone, so it has to share a name with one of the devices in use.
juce::String findInterfaceDriver (const juce::StringArray& asioDrivers, const juce::StringArray& windowsDevices);

// JUCE's usual kinds of device, and the fast one
class DeviceManager final : public juce::AudioDeviceManager
{
public:
    void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>&) override;
};

} // namespace deadbeat
