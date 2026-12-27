#pragma once

#include "SynthParts.h"
#include "engine/Project.h"

namespace deadbeat
{

// Words and numbers for the knobs automation can move
juce::String describe (const Target&, const Project&);                          // such as "Kick volume"
juce::String formatTarget (const Target&, const Project&, float position);      // such as "-6.0 dB"
float getKnobPosition (const Target&, const Project&);                              // where the knob itself is, from 0 to 1

// A slider that can be right-clicked. The menu offers to automate it.
class KnobSlider : public juce::Slider
{
public:
    using Slider::Slider;
    std::function<void()> onAutomate;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
};

void showAutomateMenu (juce::Component& at, std::function<void()> onAutomate);

// The curve of an automation clip, drawn like an LFO.
class CurveEditor final : public juce::Component
{
public:
    CurveEditor();

    std::function<void (std::function<void (Song&)>)> onEdit;

    void show (const Pattern&, const Project&);
    void setPlayhead (double step);                       // within the pattern, or -1
    std::uint32_t getPattern() const    { return pattern.id; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void edit (std::function<void (Pattern&)>);

    Pattern pattern;
    juce::String title;
    std::array<juce::String, 3> labels;
    SynthFace face;
    LfoPicture picture { face };
    juce::OwnedArray<juce::TextButton> lengths;
    juce::TextButton smooth { "Smooth" };
};

} // namespace deadbeat
