#pragma once

#include "Automate.h"
#include "Theme.h"

namespace deadbeat
{

// A line on the effect's form: label, value, and a bar showing how far along it is.
class ParamSlider final : public KnobSlider
{
public:
    ParamSlider (const EffectParam& p, double value) : KnobSlider (RotaryHorizontalVerticalDrag, NoTextBox), param (p)
    {
        const auto isChoice = param.unit == EffectParam::Unit::choice;
        setRange (param.low, param.high, isChoice ? 1.0 : 0.0);
        if (! isChoice)
            setSkewFactorFromMidPoint (param.middle);
        setValue (value, juce::dontSendNotification);
        setDoubleClickReturnValue (true, param.initial);
        setMouseDragSensitivity (isChoice ? 100 : 220);
        setWantsKeyboardFocus (false);
        setTitle (param.label);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setTooltip ("Drag to change it, Ctrl-drag for fine changes, double-click to reset");
        textFromValueFunction = [this] (double v) { return write (v); };
        setRepaintsOnMouseActivity (true);
    }

    std::function<juce::String (float)> say;              // in place of the usual way of writing the value

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        auto bar = area.removeFromBottom (4);
        g.setColour (isMouseOverOrDragging() ? theme::redText : theme::bone);
        g.setFont (theme::heading (17.0f));
        g.drawText (param.label, area, juce::Justification::centredLeft);
        g.setFont (theme::typed (14.5f));
        g.drawText (write (getValue()), area, juce::Justification::centredRight);
        g.setColour (theme::edge);
        g.fillRect (bar);
        g.setColour (theme::red);
        const auto at = (float) valueToProportionOfLength (getValue()) * (float) bar.getWidth();
        const auto from = param.low < 0.0f && param.high > 0.0f ? (float) valueToProportionOfLength (0.0) * (float) bar.getWidth() : 0.0f;
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (at, from), (float) bar.getY(), juce::jmax (at, from, juce::jmin (at, from) + 2.0f), (float) bar.getBottom()));
    }

private:
    juce::String write (double v) const    { return say != nullptr ? say ((float) v) : param.format ((float) v); }
    const EffectParam param;
};

} // namespace deadbeat
