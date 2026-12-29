#pragma once

#include "PatternArt.h"

namespace deadbeat
{

// A window inside the main one, such as the mixer. Its title bar moves it, its edges resize it, and Fill makes it as big as it can be.
class PopWindow final : public juce::Component
{
public:
    static constexpr int titleHeight = 36, border = 5;
    static constexpr float headingHeight = 24.0f;

    PopWindow (const juce::String& name, juce::Component& content, juce::Point<int> least);

    std::function<void()> onClose, onMoved;               // onMoved is only for the user's own moves

    void setHeading (const juce::String&);
    void setExtra (juce::Component&, int width);          // more for the title bar
    void ignoreDoubleClick();                             // it just opened under the mouse, so a second click there isn't meant for it
    void setLeast (juce::Point<int>);                     // how small it can be, which may depend on what's in it
    void setFront (bool);                                 // whether it was used last
    bool isFilled() const                 { return filled; }

    // Where it goes when it isn't filled. The desk it's on may have less room than that for now.
    void setPlace (juce::Rectangle<int>, bool fill);
    void fit();                                           // to the desk, after either has changed
    juce::String getState() const;
    void restore (const juce::String& state);             // does nothing if that makes no sense

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void moved() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Component shield;                               // over everything for a moment, to catch that click
    juce::Component& content;
    juce::Component* extra = nullptr;
    int extraWidth = 0;                                   // what it asked for, however little room there is now
    juce::Point<int> least;
    juce::Rectangle<int> place, titleArea;
    juce::String heading;
    bool filled = false, front = false, fitting = false;
    juce::TextButton fillButton { "Fill" }, closeButton { "X" };
    juce::ComponentBoundsConstrainer limits;
    juce::ResizableBorderComponent edges;
    juce::ComponentDragger dragger;
};

// What's in a window's title bar beside its name, laid out in a row
class TitleRow final : public juce::Component
{
public:
    using Parts = std::vector<std::pair<juce::Component*, int>>;
    int set (const Parts&);                               // hides any others, and returns how wide they are together

private:
    Parts shown;
};

} // namespace deadbeat
