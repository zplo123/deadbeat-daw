#pragma once

#include "Theme.h"
#include "engine/Engine.h"

namespace deadbeat
{

// A captioned value from the header's form row. It can be clicked, or dragged up and down to change a number.
class Readout final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Readout (const juce::String& caption);

    void setValue (const juce::String&);

    std::function<void()> onClick, onDoubleClick;
    std::function<void()> onDragStart;
    std::function<void (int pixelsUp, bool fine)> onDrag;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::String caption, value;
};

// Flatlines in silence and beats when there's sound.
class Heartbeat final : public juce::Component
{
public:
    void update (ScopeFeed&);
    void paint (juce::Graphics&) override;

private:
    std::array<float, 512> history {};
    size_t newest = 0;
    int quietFor = 1024;
};

class Stamp final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class State { off, on, lost };
    void setState (State);

    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    State state = State::off;
};

class HeaderBar final : public juce::Component
{
public:
    HeaderBar();

    std::function<void()> onFile, onPlay, onStop, onAudioSettings, onRecord, onKey;
    std::function<void (double)> onTempo;
    std::function<void (bool song)> onMode;

    void setPlaying (bool);
    void setMode (bool song);
    void setTempo (double bpm);
    void setKey (const juce::String&);
    void setPosition (double beat);
    void setDevice (const juce::String&);
    void setRecording (bool on, int countIn, const juce::String& next);   // next is what pressing it would do

    Heartbeat heartbeat;
    Stamp mirrorStamp;
    juce::TextButton fileButton { "File" }, recordButton { "Record" };
    Readout key { "Key" };

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr float logoHeight = 34.0f;

    void typeTempo();
    void moveJaw (float);

    juce::Rectangle<int> skull;
    float jaw = 0.0f;
    bool isPlaying = false;

    juce::TextButton playButton { "Play" }, stopButton { "Stop" }, clipMode { "Clip" }, songMode { "Song" };
    Readout tempo { "Tempo" }, position { "Bar" }, device { "Audio" };
    std::unique_ptr<juce::TextEditor> tempoEditor;
    double bpm = 0.0, bpmAtDragStart = 0.0;
    int counting = 0;
};

} // namespace deadbeat
