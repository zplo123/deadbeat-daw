#pragma once

#include "engine/Engine.h"

namespace deadbeat
{

// Plays every MIDI keyboard that's plugged in, now or later.
class MidiKeys final : private juce::MidiInputCallback
{
public:
    MidiKeys (Engine&, juce::AudioDeviceManager&);
    ~MidiKeys() override;

    std::atomic<int> synth { 0 };                                               // which one they play
    std::function<void (int pitch, int volume, double beat)> onKey;             // on the MIDI thread; volume is 0 when let go

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

private:
    void connect();

    Engine& engine;
    juce::AudioDeviceManager& devices;
    juce::MidiDeviceListConnection plugged;
};

} // namespace deadbeat
