#pragma once

#include "Assistant.h"
#include "PatternArt.h"

namespace deadbeat
{

// Buttons that open and close every window, always in the same place.
class NavBar final : public juce::Component
{
public:
    NavBar();

    static constexpr int numWindows = 3;                 // the playlist, editor and mixer
    std::function<void (int window)> onWindow;
    std::function<void (bool)> onMetronome;
    std::function<void (bool redo)> onUndo;
    std::function<void()> onAdd, onSettings, onTip;

    juce::TextButton addButton { "+ Add" }, settingsButton { "Settings" };

    AskBox ask;

    void setOpen (int window, bool open);
    void setMetronome (bool);
    void setHistory (bool canUndo, bool canRedo);
    void resized() override;

private:
    struct TipButton final : public juce::Button             // a heart beside its word
    {
        TipButton() : juce::Button ("Tip") {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };

    TipButton tip;
    juce::OwnedArray<juce::TextButton> windows;
    juce::TextButton metronome { "Metronome" }, undo { "Undo" }, redo { "Redo" };
};

} // namespace deadbeat
