#include "SynthEffects.h"
#include "PatternArt.h"

namespace deadbeat
{

const std::vector<EffectGroup>& SynthEffects::getChoices()
{
    using E = EffectType;
    static const std::vector<EffectGroup> groups {
        { "Tone",     { E::comb, E::dynamicEq, E::threeBand, E::tilt, E::filter, E::exciter } },
        { "Dynamics", { E::ott, E::compressor, E::limiter, E::gate, E::transient } },
        { "Dirt",     { E::distortion, E::saturator, E::clipper, E::bitcrusher, E::tape } },
        { "Space",    { E::reverb, E::delay, E::pingPong } },
        { "Motion",   { E::chorus, E::flanger, E::phaser, E::tremolo, E::autoPan } },
        { "Weird",    { E::pitchShift, E::ringMod, E::stutter, E::vinyl } } };
    return groups;
}

SynthEffects::SynthEffects()
{
    setTitle ("Synth effects");
    setOpaque (true);
    addAndMakeVisible (list);
    list.onChoose = [this] (std::uint32_t id) { chosen = id; browsing = false; refresh(); };
    list.onSwitch = [this] (std::uint32_t id) { onEdit ([id] (SynthPatch& p) { for (auto& e : p.effects) if (e.id == id) e.on = ! e.on; }); };
    list.onMove = [this] (std::uint32_t id, int to) { move (id, to); };
    addChildComponent (picker);
    picker.onClose = [this] { browsing = false; refresh(); };
    picker.onPick = [this] (EffectType type)
    {
        const EffectSettings fresh (type);
        chosen = fresh.id;
        browsing = false;
        onEdit ([fresh] (SynthPatch& p) { if (p.effects.size() < (size_t) most) { p.effects.push_back (fresh); p.effectsOn = true; } });
    };

    for (auto* b : { &all, &power })
    {
        b->setClickingTogglesState (false);
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    all.setTitle ("Every effect on");
    power.setTitle ("Synth effect on");
    all.onClick = [this] { onEdit ([] (SynthPatch& p) { p.effectsOn = ! p.effectsOn; }); };
    power.onClick = [this] { edit ([] (EffectSettings& e) { e.on = ! e.on; }); };
    setUpButton (*this, add, {}, [this] { browsing = ! browsing; refresh(); });
    add.getProperties().set ("go", true);
    setUpButton (*this, removeButton, {}, [this]
    {
        const auto at = std::find_if (effects.begin(), effects.end(), [this] (const EffectSettings& e) { return e.id == chosen; });
        const auto id = std::exchange (chosen, at != effects.end() && at + 1 != effects.end() ? (at + 1)->id : 0);
        onEdit ([id] (SynthPatch& p) { std::erase_if (p.effects, [id] (const EffectSettings& e) { return e.id == id; }); });
    });
    removeButton.setTitle ("Remove synth effect");

    addChildComponent (picture);
    addChildComponent (eq);
    picture.onChange = [this] (int p, float v) { edit ([p, v] (EffectSettings& e) { e.values[(size_t) p] = v; }); };
    eq.onChange = [this] (std::vector<std::pair<int, float>> changes) { edit ([changes] (EffectSettings& e) { for (const auto& [p, v] : changes) e.values[(size_t) p] = v; }); };
    eq.onSwitch = power.onClick;
    eq.onAutomate = [] (int) {};
}

SynthEffects::~SynthEffects() = default;

const EffectSettings* SynthEffects::find() const
{
    const auto at = std::find_if (effects.begin(), effects.end(), [this] (const EffectSettings& e) { return e.id == chosen; });
    return at == effects.end() ? nullptr : &*at;
}

void SynthEffects::edit (std::function<void (EffectSettings&)> change)
{
    onEdit ([id = chosen, change = std::move (change)] (SynthPatch& p)
    {
        for (auto& e : p.effects)
            if (e.id == id)
                change (e);
    });
}

void SynthEffects::move (std::uint32_t id, int to)
{
    onEdit ([id, to] (SynthPatch& p)
    {
        const auto at = std::find_if (p.effects.begin(), p.effects.end(), [id] (const EffectSettings& e) { return e.id == id; });
        if (at == p.effects.end())
            return;
        const auto moved = *at;
        p.effects.erase (at);
        p.effects.insert (p.effects.begin() + juce::jlimit (0, (int) p.effects.size(), to), moved);
    });
}

void SynthEffects::show (const SynthPatch& p)
{
    effects = p.effects;
    on = p.effectsOn;
    if (find() == nullptr)
        chosen = effects.empty() ? 0 : effects.front().id;
    refresh();
}

void SynthEffects::update()
{
    if (isVisible() && eq.isVisible() && getSound != nullptr)
        eq.update (getSound (chosen).get());
}

void SynthEffects::refresh()
{
    const auto* e = find();
    const auto isEq = e != nullptr && e->type == EffectType::dynamicEq;
    all.setToggleState (on, juce::dontSendNotification);
    all.setVisible (! effects.empty());
    add.setEnabled (effects.size() < (size_t) most);
    const auto choosing = browsing || e == nullptr;                   // which covers the controls
    list.show (effects, choosing ? 0 : chosen, on);
    theme::setLit (add, choosing);
    picker.setCanClose (e != nullptr);
    picker.setVisible (choosing);
    picker.toFront (false);
    power.setVisible (e != nullptr && ! isEq);
    removeButton.setVisible (e != nullptr);
    eq.setVisible (isEq);
    picture.setVisible (e != nullptr && ! isEq && EffectPicture::exists (e->type));

    if (built != (e != nullptr ? e->id : 0))
    {
        built = e != nullptr ? e->id : 0;
        knobs.clear();
        if (e != nullptr && ! isEq)
            for (size_t i = 0; i < EffectInfo::get (e->type).params.size(); ++i)
            {
                auto knob = std::make_unique<ParamSlider> (EffectInfo::get (e->type).params[i], e->values[i]);
                knob->isKnob = true;
                knob->onValueChange = [this, i, k = knob.get()] { edit ([i, v = (float) k->getValue()] (EffectSettings& x) { x.values[i] = v; }); };
                addAndMakeVisible (*knob);
                knobs.push_back (std::move (knob));
            }
        resized();
    }
    if (e != nullptr)
    {
        power.setToggleState (e->on, juce::dontSendNotification);
        for (size_t i = 0; i < knobs.size(); ++i)
            knobs[i]->setValue (e->values[i], juce::dontSendNotification);
        if (isEq)
            eq.show (*e);
        if (picture.isVisible())
            picture.show (*e, tempo, songKey);
    }
    repaint();
}

void SynthEffects::paint (juce::Graphics& g)
{
    g.fillAll (theme::plate);
    theme::drawPanel (g, column.toFloat());
    theme::drawPanel (g, panel.toFloat());
    g.setColour (theme::ink);
    g.setFont (theme::heading (20.0f));
    g.drawText ("Effects", column.reduced (14, 8).removeFromTop (28), juce::Justification::centredLeft);
    if (const auto* e = find())
        g.drawText (EffectInfo::get (e->type).name, panel.reduced (16, 8).removeFromTop (28), juce::Justification::centredLeft);
}

void SynthEffects::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    column = area.removeFromLeft (220);
    area.removeFromLeft (10);
    panel = area;

    picker.setBounds (panel);
    auto left = column.reduced (12, 8);
    auto head = left.removeFromTop (30);
    all.setBounds (head.removeFromRight (30));
    left.removeFromTop (6);
    add.setBounds (left.removeFromTop (36));
    left.removeFromTop (8);
    list.setBounds (left);

    auto inside = panel.reduced (16, 8);
    head = inside.removeFromTop (30);
    power.setBounds (head.removeFromRight (30));
    head.removeFromRight (6);
    removeButton.setBounds (head.removeFromRight (getButtonWidth (removeButton.getButtonText())));
    inside.removeFromTop (8);
    eq.setBounds (inside.expanded (8, 4));
    if (knobs.empty())
        return;

    const auto count = (int) knobs.size();
    const auto alone = ! picture.isVisible();
    const auto [across, numRows] = getGrid (count, inside.getWidth(), inside.getHeight() - (alone ? 0 : 104));
    const auto width = juce::jmin (132, inside.getWidth() / across);
    const auto height2 = juce::jlimit (62, 112, (inside.getHeight() - (alone ? 0 : 104)) / numRows);
    if (! alone)
    {
        picture.setBounds (inside.removeFromTop (juce::jlimit (96, 190, inside.getHeight() - height2 * numRows - 8)));
        inside.removeFromTop (8);
    }
    const auto place = inside;
    for (int i = 0; i < count; ++i)
        knobs[(size_t) i]->setBounds (juce::Rectangle<int> (place.getX() + (i % across) * width, place.getY() + (i / across) * height2, width, height2).reduced (4, 2));
}

} // namespace deadbeat
