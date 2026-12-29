#pragma once

#include "PatternArt.h"
#include "ShapeKnobs.h"
#include "engine/Project.h"

namespace deadbeat
{

// The selected drum's waveform, with start and end lines to drag, and under it what comes out once it's been shaped.
class WaveformEditor final : public juce::Component
{
public:
    std::function<void (double start, double end)> onTrim;
    std::function<void()> onAudition;

    void show (const PadSettings&, SamplePtr, SamplePtr shaped, const juce::String& message);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    enum class Grab { none, start, end };
    Grab grabAt (int x) const;

    PadSettings settings;
    SamplePtr sample, shaped;
    juce::String message;
    Grab grabbed = Grab::none;
};

// The sampler: everything about how one drum plays its sound.
class SampleEditor final : public juce::Component
{
public:
    SampleEditor();

    std::function<void (std::function<void (PadSettings&)>)> onEdit;
    std::function<void()>& onAudition;

    void show (const PadSettings&, SamplePtr, SamplePtr shaped, const juce::String& problem);     // the problem is shown when there's no sample
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum { pitch = ShapeKnobs::own, gain, fade, cutGroup, cutsItself, reverse };

    WaveformEditor waveform;
    ShapeKnobs knobs;
    ParamSlider decay;                                    // the one that matters most, so it has a place of its own
    ShapeSwitches switches;
    juce::TextButton resetButton { "Reset" };
    juce::Rectangle<int> decayPlace;
};

} // namespace deadbeat
