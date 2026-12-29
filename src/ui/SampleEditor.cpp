#include "SampleEditor.h"

namespace deadbeat
{

//==============================================================================
void WaveformEditor::show (const PadSettings& s, SamplePtr newSample, SamplePtr newShaped, const juce::String& text)
{
    settings = s;
    sample = std::move (newSample);
    shaped = std::move (newShaped);
    message = text;
    repaint();
}

void WaveformEditor::paint (juce::Graphics& g)
{
    const auto whole = getLocalBounds().toFloat();
    const auto area = sample != nullptr && shaped != nullptr ? whole.withTrimmedBottom (std::floor (whole.getHeight() * 0.44f)) : whole;
    theme::drawWell (g, whole);
    g.setColour (theme::ink);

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
        g.setColour (used ? theme::mid : theme::low);
        g.fillRect ((float) x, middle - top * half, 1.0f, juce::jmax (1.0f, (top - bottom) * half));
    }

    if (settings.fadeMs > 0.0)
    {
        const auto seconds = settings.fadeMs * 0.001 * std::exp2 (settings.pitch / 12.0);
        const auto fadeWidth = juce::jmin (endX - startX, (float) (seconds / sample->getSeconds()) * area.getWidth());
        g.setColour (theme::accent);
        // Reversed sounds end at the start line
        if (settings.reverse)
            g.drawLine (startX, area.getBottom() - 2.0f, startX + fadeWidth, 2.0f, 1.5f);
        else
            g.drawLine (endX - fadeWidth, 2.0f, endX, area.getBottom() - 2.0f, 1.5f);
    }

    g.setColour (theme::accent);
    g.fillRect (juce::jlimit (0.0f, area.getWidth() - 3.0f, startX), 0.0f, 3.0f, area.getHeight());
    g.fillRect (juce::jlimit (0.0f, area.getWidth() - 3.0f, endX - 3.0f), 0.0f, 3.0f, area.getHeight());

    g.setColour (theme::ink);
    g.setFont (theme::typed (13.0f));
    const auto length = juce::String (sample->getSeconds() * (settings.end - settings.start), 2) + " s";
    g.drawText (length, getLocalBounds().reduced (10, 2).removeFromTop (16), juce::Justification::centredRight);

    if (shaped == nullptr)
        return;
    const auto below = whole.withTop (area.getBottom()).reduced (2.0f, 0.0f);
    g.setColour (theme::low);
    g.fillRect (below.withHeight (1.0f));
    juce::RectangleList<float> bars;
    const auto centre = below.getCentreY(), reach = below.getHeight() * 0.5f - 4.0f;
    for (int x = 0; x < (int) below.getWidth(); ++x)
    {
        const auto slice = shaped->outline[juce::jmin (shaped->outline.size() - 1, (size_t) ((float) x / below.getWidth() * (float) shaped->outline.size()))];
        const auto top = juce::jlimit (-1.0f, 1.0f, slice.getEnd()), bottom = juce::jlimit (-1.0f, 1.0f, slice.getStart());
        bars.addWithoutMerging ({ below.getX() + (float) x, centre - top * reach, 1.0f, juce::jmax (1.0f, (top - bottom) * reach) });
    }
    g.setColour (theme::ink);
    g.fillRectList (bars);
    g.setColour (theme::ink);
    g.drawText (juce::String (shaped->getSeconds(), 2) + " s", below.reduced (8.0f, 2.0f).withHeight (16.0f), juce::Justification::centredRight);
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
      knobs ([]
      {
          using S = SoundShape;
          using U = EffectParam::Unit;
          const auto join = [] (std::vector<ShapeKnobs::Knob> a, const std::vector<ShapeKnobs::Knob>& b) { a.insert (a.end(), b.begin(), b.end()); return a; };
          return std::vector<ShapeKnobs::Group> {
              { "Pitch", join ({ { pitch, { "pitch", "Pitch", -PadSettings::maxPitch, PadSettings::maxPitch, 0, 0, U::semitones } } }, ShapeKnobs::shapes ({ S::fine, S::length, S::bend, S::bendTime })) },
              { "Cut", { { cutsItself, { "self", "Itself", 0, 1, 1, 0.5f, U::choice, { "Off", "On" } } }, { cutGroup, { "group", "Group", 0, PadSettings::maxCutGroup, 0, 2, U::choice, { "Off", "1", "2", "3", "4" } } } } },
              { "Volume", join (join ({ { gain, { "gain", "Volume", PadSettings::minGainDb, PadSettings::maxGainDb, 0, 0, U::dB } } }, ShapeKnobs::shapes ({ S::attack, S::hold, S::sustain })),
                                join ({ { fade, { "fade", "Fade out", 0, PadSettings::maxFadeMs, 0, 200, U::ms } } }, ShapeKnobs::shapes ({ S::pan }))) },
              { "Filter", ShapeKnobs::shapes ({ S::filter, S::cutoff, S::reso, S::filterEnv, S::filterTime }) },
              { "LFO", ShapeKnobs::shapes ({ S::lfo, S::lfoSpeed, S::lfoAmount }) },
              { "Effects", ShapeKnobs::shapes ({ S::boost, S::tone, S::ring, S::ringFreq, S::room, S::roomSize, S::delay }) } };
      }()),
      decay (SoundShape::get (SoundShape::decay), SoundShape::get (SoundShape::decay).initial),
      switches ({ { reverse, "Reverse" }, { SoundShape::normalize, "Normalize" } })
{
    setTitle ("Sampler");
    for (auto* child : std::initializer_list<juce::Component*> { &waveform, &knobs, &switches, &decay })
        addAndMakeVisible (child);
    waveform.setTitle ("Drum waveform");
    decay.isKnob = true;
    decay.say = [p = SoundShape::get (SoundShape::decay)] (float v) { return v >= p.high ? juce::String ("Off") : p.format (v); };
    decay.onValueChange = [this] { onEdit ([v = (float) decay.getValue()] (PadSettings& p) { p.shape[SoundShape::decay] = v; }); };
    setUpButton (*this, resetButton, {}, [this]
    {
        onEdit ([] (PadSettings& p)
        {
            PadSettings plain;
            plain.path = p.path;
            plain.cutsItself = p.cutsItself;
            plain.cutGroup = p.cutGroup;
            p = plain;
        });
    });
    resetButton.setTitle ("Reset drum");

    knobs.onChange = [this] (int id, float v)
    {
        onEdit ([=] (PadSettings& p)
        {
            const auto tenths = std::round (v * 10.0) / 10.0;
            switch (id)
            {
                case pitch:       p.pitch = tenths; break;
                case gain:        p.gainDb = tenths; break;
                case fade:        p.fadeMs = std::round (v); break;
                case cutGroup:    p.cutGroup = juce::roundToInt (v); break;
                case cutsItself:  p.cutsItself = v > 0.5f; break;
                default:          p.shape[id] = v; break;
            }
        });
    };
    switches.onChange = [this] (int id, bool on)
    {
        onEdit ([=] (PadSettings& p)
        {
            if (id == reverse)
                p.reverse = on;
            else
                p.shape[id] = on ? 1.0f : 0.0f;
        });
    };
    waveform.onTrim = [this] (double start, double end) { onEdit ([=] (PadSettings& p) { p.start = start; p.end = end; }); };
}

void SampleEditor::show (const PadSettings& pad, SamplePtr sample, SamplePtr shaped, const juce::String& problem)
{
    waveform.show (pad, std::move (sample), std::move (shaped), problem);
    knobs.show (pad.shape);
    decay.setValue (pad.shape[SoundShape::decay], juce::dontSendNotification);
    knobs.set (pitch, (float) pad.pitch);
    knobs.set (gain, (float) pad.gainDb);
    knobs.set (fade, (float) pad.fadeMs);
    knobs.set (cutGroup, (float) pad.cutGroup);
    knobs.set (cutsItself, pad.cutsItself ? 1.0f : 0.0f);
    switches.set (reverse, pad.reverse);
    switches.set (SoundShape::normalize, pad.shape.isOn (SoundShape::normalize));
}

void SampleEditor::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (116);
    area.removeFromTop (8);
    knobs.setBounds (area);
    decayPlace = top.removeFromLeft (118);
    decay.setBounds (decayPlace.reduced (6, 5));
    top.removeFromLeft (8);
    auto row = top.removeFromTop (28);
    resetButton.setBounds (row.removeFromRight (getButtonWidth (resetButton.getButtonText())));
    switches.setBounds (row);
    top.removeFromTop (6);
    waveform.setBounds (top);
}

void SampleEditor::paint (juce::Graphics& g)
{
    theme::drawPanel (g, decayPlace.toFloat(), theme::accent, 7.0f);
}

} // namespace deadbeat
