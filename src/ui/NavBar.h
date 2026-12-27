#pragma once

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
    std::function<void()> onAdd;

    juce::TextButton addButton { "+ Add" };

    void setOpen (int window, bool open);
    void setMetronome (bool);
    void setHistory (bool canUndo, bool canRedo);
    void resized() override;

private:
    juce::OwnedArray<juce::TextButton> windows;
    juce::TextButton metronome { "Metronome" }, undo { "Undo" }, redo { "Redo" };
};

// Says what's under the mouse, along the bottom of the window. It takes the place of pop-up tips,
// which cover what they describe and flicker when they land under the mouse.
class HelpLine final : public juce::Component
{
public:
    HelpLine();

    void setUsual (const juce::String&);              // for when nothing under the mouse has anything to say
    void update (juce::Component& window);            // every frame
    void show (juce::Component* under);
    const juce::String& getText() const    { return text; }

    void paint (juce::Graphics&) override;

private:
    juce::String usual, text;
};

} // namespace deadbeat
