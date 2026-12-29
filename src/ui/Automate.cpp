#include "Automate.h"

namespace deadbeat
{

namespace
{
    std::pair<const EffectSettings*, int> findEffect (const Project& p, std::uint32_t id)
    {
        for (int t = 0; t < tracks::count; ++t)
            for (const auto& e : p.mixer.tracks[(size_t) t].effects)
                if (e.id == id)
                    return { &e, t };
        return { nullptr, 0 };
    }

    bool hasSynth (const Target& t, const Project& p)    { return t.index < (int) p.synths.size(); }
}

juce::String describe (const Target& t, const Project& p)
{
    using What = Target::What;
    const auto track = [&p] (int index) { return p.getTrackName (index); };
    switch (t.what)
    {
        case What::volume:  return track (t.index) + " volume";
        case What::pan:     return track (t.index) + " pan";
        case What::sendA:   return track (t.index) + " send A";
        case What::sendB:   return track (t.index) + " send B";
        case What::synth:   if (hasSynth (t, p)) return p.getTrackName (tracks::firstSynth + t.index) + " " + paramLabel (p.synths[(size_t) t.index], t.param); break;
        case What::effect:
            if (const auto [e, on] = findEffect (p, t.effect); e != nullptr)
            {
                const auto& info = EffectInfo::get (e->type);
                return track (on) + " " + info.name + " " + juce::String (info.params[(size_t) t.param].label).toLowerCase();
            }
            break;
        case What::none:    break;
    }
    return "Nothing, as its effect was removed";
}

juce::String formatTarget (const Target& t, const Project& p, float position)
{
    using What = Target::What;
    switch (t.what)
    {
        case What::volume:
        case What::sendA:
        case What::sendB:
        {
            const auto db = TrackSettings::toDb (position);
            return db <= TrackSettings::minDb + 0.01 ? juce::String ("Silent") : juce::String (db, 1) + " dB";
        }
        case What::pan:
        {
            const auto percent = juce::roundToInt (std::abs (position * 2.0f - 1.0f) * 100.0f);
            return percent < 1 ? juce::String ("Centre") : juce::String (percent) + (position < 0.5f ? "% left" : "% right");
        }
        case What::synth:   return hasSynth (t, p) ? paramText (p.synths[(size_t) t.index], t.param, position) : juce::String();
        case What::effect:
            if (const auto [e, on] = findEffect (p, t.effect); e != nullptr)
            {
                const auto& param = EffectInfo::get (e->type).params[(size_t) t.param];
                return param.format (param.toValue (position));
            }
            break;
        case What::none:    break;
    }
    return {};
}

float getKnobPosition (const Target& t, const Project& p)
{
    using What = Target::What;
    const auto& track = p.mixer.tracks[(size_t) (t.what == What::synth ? 0 : t.index)];
    switch (t.what)
    {
        case What::volume:  return TrackSettings::toPosition (track.gainDb);
        case What::pan:     return (float) (track.pan + 1.0) * 0.5f;
        case What::sendA:   return TrackSettings::toPosition (track.sendDb[0]);
        case What::sendB:   return TrackSettings::toPosition (track.sendDb[1]);
        case What::synth:   return hasSynth (t, p) ? p.synths[(size_t) t.index].values[(size_t) t.param] : 0.0f;
        case What::effect:
            if (const auto [e, on] = findEffect (p, t.effect); e != nullptr)
                return EffectInfo::get (e->type).params[(size_t) t.param].toPosition (e->values[(size_t) t.param]);
            break;
        case What::none:    break;
    }
    return 0.0f;
}

//==============================================================================
void showAutomateMenu (juce::Component& at, std::function<void()> onAutomate)
{
    juce::PopupMenu menu;
    menu.addItem ("Automate", std::move (onAutomate));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at));
}

void KnobSlider::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        Slider::mouseDown (e);
    else if (onAutomate != nullptr)
        showAutomateMenu (*this, onAutomate);
}

void KnobSlider::mouseDrag (const juce::MouseEvent& e)    { if (! e.mods.isPopupMenu()) Slider::mouseDrag (e); }
void KnobSlider::mouseUp (const juce::MouseEvent& e)      { if (! e.mods.isPopupMenu()) Slider::mouseUp (e); }

//==============================================================================
CurveEditor::CurveEditor()
{
    face.onEdit = [this] (std::function<void (SynthPatch&)> change)
    {
        change (face.patch);
        edit ([curve = face.patch.lfos[0]] (Pattern& p) { p.curve.points = curve.points; });
    };
    picture.setTitle ("Automation curve");
    picture.setTooltip ("Click to add a point, drag to move it, right-click to remove it");
    addAndMakeVisible (picture);

    for (const auto bars : { 1, 2, 4, 8, 16 })
    {
        auto* b = lengths.add (new juce::TextButton (juce::String (bars) + (bars == 1 ? " bar" : " bars")));
        theme::setKind ({ b }, theme::Key::toggle);
        setUpButton (*this, *b, "How long the curve is", [this, bars]
        {
            onEdit ([id = pattern.id, bars] (Song& s) { s.setPatternBars (id, bars); });
        });
    }
    theme::setKind ({ &smooth }, theme::Key::toggle);
    setUpButton (*this, smooth, "Round off the corners", [this] { edit ([] (Pattern& p) { p.curve.smooth = ! p.curve.smooth; }); });
}

void CurveEditor::edit (std::function<void (Pattern&)> change)
{
    onEdit ([id = pattern.id, change = std::move (change)] (Song& s) { if (auto* p = s.find (id)) change (*p); });
}

void CurveEditor::show (const Pattern& p, const Project& project)
{
    pattern = p;
    title = describe (p.target, project);
    for (size_t i = 0; i < labels.size(); ++i)
        labels[i] = formatTarget (p.target, project, 1.0f - (float) i * 0.5f);
    face.patch.lfos[0] = p.curve;
    smooth.setToggleState (p.curve.smooth, juce::dontSendNotification);
    for (auto* b : lengths)
        b->setToggleState (b->getButtonText().getIntValue() == p.bars, juce::dontSendNotification);
    repaint();
}

void CurveEditor::setPlayhead (double step)
{
    face.sounding = step >= 0.0;
    face.lfos[0] = (float) (step / pattern.getSteps());
    picture.animate();
}

void CurveEditor::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().reduced (12, 8);
    g.setColour (theme::ink);
    g.setFont (theme::heading (22.0f));
    g.drawFittedText (title, area.removeFromTop (30).withRight (lengths[0]->getX() - 10), juce::Justification::centredLeft, 1, 0.7f);
    g.setFont (theme::typed (13.5f));
    const auto side = picture.getBounds().withX (area.getX()).withRight (picture.getX() - 8);
    g.drawText (labels[0], side, juce::Justification::topRight);
    g.drawText (labels[1], side, juce::Justification::centredRight);
    g.drawText (labels[2], side, juce::Justification::bottomRight);
}

void CurveEditor::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    auto top = area.removeFromTop (30);
    const auto place = [&top] (juce::TextButton& b, int gap)
    {
        b.setBounds (top.removeFromRight (getButtonWidth (b.getButtonText())));
        top.removeFromRight (gap);
    };
    place (smooth, 14);
    for (int i = lengths.size(); --i >= 0;)
        place (*lengths[i], 4);
    area.removeFromTop (8);
    picture.setBounds (area.withTrimmedLeft (84));
}

} // namespace deadbeat
