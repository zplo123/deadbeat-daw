#include "MidiKeys.h"

namespace deadbeat
{

MidiKeys::MidiKeys (Engine& e, juce::AudioDeviceManager& d) : engine (e), devices (d)
{
    connect();
    devices.addMidiInputDeviceCallback ({}, this);
    plugged = juce::MidiDeviceListConnection::make ([this]
    {
        // A keyboard that was unplugged can't let go of its keys
        engine.press ({ KeyEvent::Type::pedal });
        engine.press ({ KeyEvent::Type::allUp });
        connect();
    });
}

MidiKeys::~MidiKeys()    { devices.removeMidiInputDeviceCallback ({}, this); }

void MidiKeys::connect()
{
    for (const auto& input : juce::MidiInput::getAvailableDevices())
        if (! devices.isMidiInputDeviceEnabled (input.identifier))
            devices.setMidiInputDeviceEnabled (input.identifier, true);
}

void MidiKeys::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    using Type = KeyEvent::Type;
    const auto now = synth.load();
    if (now < 0)                         // no synths
        return;

    if (m.isNoteOn())
    {
        const auto volume = juce::jlimit (1, 100, juce::roundToInt (m.getFloatVelocity() * 100.0f));
        engine.press ({ Type::down, now, m.getNoteNumber(), (float) volume });
        if (onKey)
            onKey (m.getNoteNumber(), volume, engine.transport.getBeat());
    }
    else if (m.isNoteOff())
    {
        engine.press ({ Type::up, now, m.getNoteNumber() });
        if (onKey)
            onKey (m.getNoteNumber(), 0, engine.transport.getBeat());
    }
    else if (m.isPitchWheel())
        engine.press ({ Type::bend, now, 0, (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f });
    else if (m.isController() && m.getControllerNumber() == 1)
        engine.press ({ Type::wheel, now, 0, (float) m.getControllerValue() / 127.0f });
    else if (m.isController() && m.getControllerNumber() == 64)
        engine.press ({ Type::pedal, now, 0, m.getControllerValue() >= 64 ? 1.0f : 0.0f });
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        engine.press ({ Type::allUp });
}

} // namespace deadbeat
