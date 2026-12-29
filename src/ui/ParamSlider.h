#pragma once

#include "Automate.h"
#include "Theme.h"

namespace deadbeat
{

// One of an effect's controls: a line with its value and a bar, or a knob.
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
        name = param.label;
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setTooltip ("Drag to change it, Ctrl-drag for fine changes, double-click to reset");
        textFromValueFunction = [this] (double v) { return write (v); };
        setRepaintsOnMouseActivity (true);
    }

    std::function<juce::String (float)> say;              // in place of the usual way of writing the value
    juce::String name;                                    // as drawn, when its place already says part of it
    bool isKnob = false;

    // A click steps through a few choices, and on and off is a switch rather than a knob
    void mouseDrag (const juce::MouseEvent& e) override          { if (! isSwitch()) KnobSlider::mouseDrag (e); }
    void mouseDoubleClick (const juce::MouseEvent& e) override   { if (! hasSteps()) KnobSlider::mouseDoubleClick (e); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        KnobSlider::mouseUp (e);
        if (hasSteps() && ! e.mods.isPopupMenu() && (isSwitch() || ! e.mouseWasDraggedSinceMouseDown()))
            setValue (getValue() >= param.high ? param.low : getValue() + 1.0, juce::sendNotificationSync);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        const auto at = (float) valueToProportionOfLength (getValue());
        const auto from = param.low < 0.0f && param.high > 0.0f ? (float) valueToProportionOfLength (0.0) : 0.0f;
        const auto over = isMouseOverOrDragging();
        if (isSwitch())
        {
            g.setColour (theme::ink);
            g.setFont (theme::heading (14.5f));
            g.drawFittedText (name, area.removeFromBottom (32).withHeight (17), juce::Justification::centred, 1, 0.7f);
            const auto pill = area.toFloat().withSizeKeepingCentre (juce::jmin (34.0f, (float) area.getWidth() - 4.0f), 18.0f);
            const auto on = getValue() > 0.5;
            g.setColour (theme::drawKey (g, theme::Key::mute, pill, on, over, false, 9.0f));
            return g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ on ? pill.getRight() - 9.0f : pill.getX() + 9.0f, pill.getCentreY() }));
        }
        if (isKnob)
        {
            g.setColour (over ? theme::ink : theme::mid);
            g.setFont (theme::typed (12.5f));
            g.drawFittedText (write (getValue()), area.removeFromBottom (15), juce::Justification::centred, 1, 0.7f);
            g.setColour (theme::ink);
            g.setFont (theme::heading (14.5f));
            g.drawFittedText (name, area.removeFromBottom (17), juce::Justification::centred, 1, 0.7f);
            const auto space = area.toFloat();
            constexpr auto turn = juce::MathConstants<float>::pi * 0.78f;
            return theme::drawKnob (g, space.getCentre(), juce::jmin (28.0f, juce::jmin (space.getWidth(), space.getHeight()) * 0.5f - 1.0f), at, from, -turn, turn);
        }
        const auto bar = area.removeFromBottom (5);
        g.setColour (over ? theme::ink : theme::mid);
        g.setFont (theme::heading (16.0f));
        g.drawText (param.label, area, juce::Justification::centredLeft);
        g.setColour (theme::ink);
        g.setFont (theme::typed (13.5f));
        g.drawText (write (getValue()), area, juce::Justification::centredRight);
        theme::drawBar (g, bar.toFloat(), from, at);
    }

    bool isSwitch() const                                   { return hasSteps() && param.choices.size() == 2 && param.choices[0] == "Off"; }

private:
    bool hasSteps() const                  { return isKnob && param.unit == EffectParam::Unit::choice && param.choices.size() <= 4; }
    juce::String write (double v) const    { return say != nullptr ? say ((float) v) : param.format ((float) v); }
    const EffectParam param;
};

// How many knobs go side by side and in how many rows: as big as fits, and shared out evenly
inline std::pair<int, int> getGrid (int count, int width, int height)
{
    const auto rowsOf = [count] (int across) { return (count + across - 1) / across; };
    for (const auto least : { 108, 92, 80, 70 })
        if (const auto rows = rowsOf (juce::jlimit (1, count, width / least)); rows * 84 <= height)
            return { rowsOf (rows), rows };
    const auto across = juce::jlimit (1, count, width / 62);
    return { across, rowsOf (across) };
}

} // namespace deadbeat
