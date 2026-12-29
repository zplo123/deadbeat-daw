#pragma once

#include "assistant/Doer.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace deadbeat
{

// The box on the toolbar where you type what you want
class AskBox final : public juce::Component
{
public:
    AskBox();

    std::function<void (const juce::String&)> onAsk;
    std::function<void()> onLeave;                          // it's done with the keyboard

    void focus();
    void resized() override                { box.setBounds (getLocalBounds()); }

private:
    juce::TextEditor box;
};

// What it says back, under the box, with a button for each choice if it has to ask
class AskReply final : public juce::Component, private juce::Timer
{
public:
    AskReply();

    std::function<void (int choice)> onChoice;

    void show (const juce::StringArray& lines, const juce::StringArray& choices, juce::Point<int> topLeft, int width);
    void hide();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    juce::StringArray said;
    juce::TextButton closeButton { "X" };
    juce::OwnedArray<juce::TextButton> buttons;
    int left = 0;                                           // tenths of a second until it goes by itself
};

// A frame that blinks round something for a moment, to point it out
class Pointer final : public juce::Component, private juce::Timer
{
public:
    Pointer();
    void pointAt (juce::Component&);
    void paint (juce::Graphics&) override;

    // By its title or what it says on it, wherever it is inside
    static juce::Component* find (juce::Component& in, const juce::String& name);

private:
    void timerCallback() override;
    int beats = 0;
};

} // namespace deadbeat
