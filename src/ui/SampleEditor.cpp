#include "SampleEditor.h"

namespace deadbeat
{

DragValue::DragValue (const juce::String& l, double lo, double hi, double step, double reset, std::function<juce::String (double)> f)
    : label (l), low (lo), high (hi), perPixel (step), resetTo (reset), format (std::move (f))
{
    setTitle (label);
    setRepaintsOnMouseActivity (true);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setTooltip ("Drag up or down. Double-click to reset");
}

void DragValue::setValue (double v)
{
    value = v;
    setDescription (format (value));
    repaint();
}

void DragValue::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds();
    g.setColour (isMouseOverOrDragging() ? theme::redText : theme::bone);
    g.setFont (theme::heading (16.0f));
    g.drawText (label, area, juce::Justification::centredLeft);
    g.setFont (theme::typed (14.0f));
    g.drawText (format (value), area, juce::Justification::centredRight);
    g.setColour (theme::edge);
    g.fillRect (area.withTop (area.getBottom() - 1));
}

void DragValue::mouseDown (const juce::MouseEvent&)           { valueAtDragStart = value; }
void DragValue::mouseDoubleClick (const juce::MouseEvent&)    { onChange (resetTo); }

void DragValue::mouseDrag (const juce::MouseEvent& e)
{
    onChange (juce::jlimit (low, high, valueAtDragStart - e.getDistanceFromDragStartY() * perPixel));
}

//==============================================================================
void WaveformEditor::show (const PadSettings& s, SamplePtr newSample, const juce::String& text)
{
    settings = s;
    sample = std::move (newSample);
    message = text;
    repaint();
}

void WaveformEditor::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (theme::ink);
    g.fillRect (area);
    g.setColour (theme::edge);
    g.drawRect (area, 1.5f);
    g.setColour (theme::bone);

    if (sample == nullptr)
    {
        g.setFont (theme::heading (17.0f));
        g.drawFittedText (message, getLocalBounds().reduced (12, 4), juce::Justification::centredLeft, 3, 1.0f);
        return;
    }

    const auto middle = area.getCentreY(), half = area.getHeight() * 0.5f - 6.0f;
    const auto startX = (float) settings.start * area.getWidth(), endX = (float) settings.end * area.getWidth();
    const auto& outline = sample->outline;

    for (int x = 2; x < getWidth() - 2; ++x)
    {
        const auto slice = outline[juce::jmin (outline.size() - 1, (size_t) x * outline.size() / (size_t) getWidth())];
        const auto top = juce::jlimit (-1.0f, 1.0f, slice.getEnd()), bottom = juce::jlimit (-1.0f, 1.0f, slice.getStart());
        const auto used = (float) x >= startX && (float) x <= endX;
        g.setColour (used ? theme::bone : theme::rule);
        g.fillRect ((float) x, middle - top * half, 1.0f, juce::jmax (1.0f, (top - bottom) * half));
    }

    if (settings.fadeMs > 0.0)
    {
        const auto seconds = settings.fadeMs * 0.001 * std::exp2 (settings.pitch / 12.0);
        const auto fadeWidth = juce::jmin (endX - startX, (float) (seconds / sample->getSeconds()) * area.getWidth());
        g.setColour (theme::redText);
        // Reversed sounds end at the start line
        if (settings.reverse)
            g.drawLine (startX, area.getBottom() - 2.0f, startX + fadeWidth, 2.0f, 1.5f);
        else
            g.drawLine (endX - fadeWidth, 2.0f, endX, area.getBottom() - 2.0f, 1.5f);
    }

    g.setColour (theme::redText);
    g.fillRect (juce::jlimit (0.0f, area.getWidth() - 3.0f, startX), 0.0f, 3.0f, area.getHeight());
    g.fillRect (juce::jlimit (0.0f, area.getWidth() - 3.0f, endX - 3.0f), 0.0f, 3.0f, area.getHeight());

    g.setColour (theme::bone);
    g.setFont (theme::typed (13.0f));
    const auto length = juce::String (sample->getSeconds() * (settings.end - settings.start), 2) + " s";
    g.drawText (length, getLocalBounds().reduced (10, 2).removeFromTop (16), juce::Justification::centredRight);
}

WaveformEditor::Grab WaveformEditor::grabAt (int x) const
{
    if (sample == nullptr)
        return Grab::none;

    const auto toStart = std::abs (x - settings.start * getWidth()), toEnd = std::abs (x - settings.end * getWidth());

    if (juce::jmin (toStart, toEnd) > 8.0)
        return Grab::none;

    return toStart < toEnd ? Grab::start : Grab::end;
}

void WaveformEditor::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (grabAt (e.x) == Grab::none ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void WaveformEditor::mouseDown (const juce::MouseEvent& e)
{
    grabbed = grabAt (e.x);

    if (grabbed == Grab::none)
        onAudition();
}

void WaveformEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto x = (double) e.x / getWidth();

    if (grabbed == Grab::start)
        onTrim (juce::jlimit (0.0, settings.end - PadSettings::shortest, x), settings.end);
    else if (grabbed == Grab::end)
        onTrim (settings.start, juce::jlimit (settings.start + PadSettings::shortest, 1.0, x));
}

//==============================================================================
SampleEditor::SampleEditor()
    : onAudition (waveform.onAudition),
      pitch ("Pitch", -PadSettings::maxPitch, PadSettings::maxPitch, 0.1, 0.0, [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " st"; }),
      gain ("Gain", PadSettings::minGainDb, PadSettings::maxGainDb, 0.2, 0.0, [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; }),
      fade ("Fade", 0.0, PadSettings::maxFadeMs, 4.0, 0.0, [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; }),
      cut ("Cut group", 0.0, PadSettings::maxCutGroup, 0.04, 0.0, [] (double v) { return v < 0.5 ? juce::String ("off") : juce::String (juce::roundToInt (v)); })
{
    for (auto* child : std::initializer_list<juce::Component*> { &waveform, &pitch, &gain, &fade, &cut, &reverse, &cutsItself })
        addAndMakeVisible (child);
    for (auto* button : { &reverse, &cutsItself })
        button->setWantsKeyboardFocus (false);

    const auto tenths = [] (double v) { return std::round (v * 10.0) / 10.0; };
    pitch.onChange = [=, this] (double v) { onEdit ([=] (PadSettings& p) { p.pitch = tenths (v); }); };
    gain.onChange = [=, this] (double v) { onEdit ([=] (PadSettings& p) { p.gainDb = tenths (v); }); };
    fade.onChange = [this] (double v) { onEdit ([=] (PadSettings& p) { p.fadeMs = std::round (v); }); };
    cut.onChange = [this] (double v) { onEdit ([=] (PadSettings& p) { p.cutGroup = juce::roundToInt (v); }); };
    reverse.onClick = [this] { onEdit ([on = reverse.getToggleState()] (PadSettings& p) { p.reverse = on; }); };
    cutsItself.onClick = [this] { onEdit ([on = cutsItself.getToggleState()] (PadSettings& p) { p.cutsItself = on; }); };
    waveform.onTrim = [this] (double start, double end) { onEdit ([=] (PadSettings& p) { p.start = start; p.end = end; }); };

    waveform.setTooltip ("Click to hear it. Drag the red lines to trim it");
    cutsItself.setTooltip ("Each hit stops this drum's last one. Untick it to let long sounds ring over each other");
    cut.setTooltip ("Drums in the same group cut each other off, like open and closed hats");
}

void SampleEditor::show (const PadSettings& pad, SamplePtr sample, const juce::String& problem)
{
    waveform.show (pad, std::move (sample), problem);
    pitch.setValue (pad.pitch);
    gain.setValue (pad.gainDb);
    fade.setValue (pad.fadeMs);
    cut.setValue (pad.cutGroup);
    reverse.setToggleState (pad.reverse, juce::dontSendNotification);
    cutsItself.setToggleState (pad.cutsItself, juce::dontSendNotification);
}

void SampleEditor::resized()
{
    auto area = getLocalBounds();
    auto values = area.removeFromRight (juce::jmin (320, area.getWidth() / 2));
    area.removeFromRight (14);
    waveform.setBounds (area);
    const auto height = values.getHeight() / 3, width = (values.getWidth() - 14) / 2;
    const auto pair = [&] (juce::Component& a, juce::Component& b)
    {
        auto row = values.removeFromTop (height);
        a.setBounds (row.removeFromLeft (width));
        b.setBounds (row.removeFromRight (width));
    };
    pair (pitch, gain);
    pair (fade, cut);
    pair (reverse, cutsItself);
}

} // namespace deadbeat
