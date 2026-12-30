#pragma once

#include "PatternArt.h"
#include "ShapeKnobs.h"

namespace deadbeat
{

// An audio track: the sound that was clicked, or the mic and how to record it.
class AudioEditor final : public juce::Component
{
public:
    struct State
    {
        juce::StringArray mics;               // empty if the driver brings its own inputs, as ASIO ones do
        juce::String mic;                     // the one in use, or the driver's name
        bool hasInput = false;
        int side = 0;                         // 0 for both inputs, or 1 or 2
        bool hear = false, countIn = true, recording = false;
        double delayMs = 0.0;                 // how late you hear yourself
        bool canGoFaster = false;             // there's a quicker way to use this mic
        int bar = 1;                          // where it would start
    };

    AudioEditor();

    std::function<void (const juce::String& name)> onMic;
    std::function<void (int)> onSide;
    std::function<void (bool)> onHear, onCountIn;
    std::function<void()> onRecord, onAudioSettings, onFaster, onBringIn, onShowFile, onFindFile;
    std::function<void (std::function<void (AudioFile&)>)> onEdit;      // of the sound on show
    std::function<void (double)> onStretch;                             // to this many times its own length
    std::function<void()> onRevert;                                     // to how it was recorded
    std::function<void()> onReverse;

    void showMic (bool);
    void setState (const State&);
    using Channels = std::vector<std::pair<int, juce::String>>;         // mixer channels it can go to, with their names
    void setSound (const Pattern*, const ClipLook&, const Channels& = {});   // null if there's none
    void setDelay (double ms);                                          // how late you hear yourself
    void setLevel (float peak);                                         // every frame
    void setBusy (bool);                                                // while it's being cleaned or stretched

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;                  // dragging over the picture says where there's only noise
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    enum { pitch = ShapeKnobs::own, gain, fadeIn, fadeOut, backwards, tape };
    void showParts();
    void showFaster();
    void paintMic (juce::Graphics&);
    void paintSound (juce::Graphics&);
    double toSeconds (float x) const;
    juce::Rectangle<float> getWave() const    { return picture.toFloat().reduced (4.0f); }
    juce::String getCleanText() const;
    State state;
    Pattern sound;
    bool hasSound = false;
    ClipLook look;
    float level = 0.0f;
    int quietFor = 0;
    juce::Rectangle<int> stretchLabel, micLabel, sideLabel, meter, meterText, hearText, name, picture, outLabel, cleanText;
    bool busy = false, picking = false, mic = false;
    ShapeKnobs knobs;
    ShapeSwitches switches;
    double pickedFrom = 0.0, pickedTo = 0.0;

    juce::TextButton deviceButton { "Audio device" }, fasterButton { "Make it faster" }, recordButton, bringInButton { "Bring in a sound file" }, showButton { "Show file" }, findButton { "Find file" }, revertButton { "Revert to original" },
        halfButton { "Half" }, doubleButton { "Double" }, plainButton { "Unstretch" };
    juce::ComboBox mics, sides, use, out;
    Channels channels;
    juce::ToggleButton hear { "Hear myself" }, countIn { "One-bar count-in" }, lock { "Lock to tempo" }, clean { "Remove noise" };
    juce::Slider stretch { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox },
        amount { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    double lastAmount = 0.7;
};

} // namespace deadbeat
