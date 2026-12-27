#pragma once

#include "PatternArt.h"
#include "engine/Project.h"

namespace deadbeat
{

// A labelled number on the sample editor's form. Drag up or down to change it, double-click to reset.
class DragValue final : public juce::Component, public juce::SettableTooltipClient
{
public:
    DragValue (const juce::String& label, double low, double high, double perPixel, double resetTo,
               std::function<juce::String (double)> format);

    std::function<void (double)> onChange;
    void setValue (double);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::String label;
    double low, high, perPixel, resetTo, value = 0.0, valueAtDragStart = 0.0;
    std::function<juce::String (double)> format;
};

// The selected drum's waveform, with start and end lines to drag.
class WaveformEditor final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (double start, double end)> onTrim;
    std::function<void()> onAudition;

    void show (const PadSettings&, SamplePtr, const juce::String& message);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    enum class Grab { none, start, end };
    Grab grabAt (int x) const;

    PadSettings settings;
    SamplePtr sample;
    juce::String message;
    Grab grabbed = Grab::none;
};

// How one drum plays its sample: the picture to trim, and pitch, gain and the rest beside it.
class SampleEditor final : public juce::Component
{
public:
    SampleEditor();

    std::function<void (std::function<void (PadSettings&)>)> onEdit;
    std::function<void()>& onAudition;

    void show (const PadSettings&, SamplePtr, const juce::String& problem);     // the problem is shown when there's no sample
    void resized() override;

private:
    WaveformEditor waveform;
    DragValue pitch, gain, fade, cut;
    juce::ToggleButton reverse { "Reverse" }, cutsItself { "Cut itself" };
};

} // namespace deadbeat
