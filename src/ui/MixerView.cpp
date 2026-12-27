#include "MixerView.h"

namespace deadbeat
{

namespace
{
    juce::String shortDb (double db)
    {
        return db <= TrackSettings::minDb ? juce::String ("off") : juce::String (std::abs (db) < 0.05 ? 0.0 : db, 1);
    }

    int indexOf (const std::vector<EffectSettings>& effects, std::uint32_t id)
    {
        const auto found = std::find_if (effects.begin(), effects.end(), [id] (const EffectSettings& e) { return e.id == id; });
        return found == effects.end() ? -1 : (int) std::distance (effects.begin(), found);
    }

    const auto& groups = EffectGroup::all();

    struct EqBand { int frequency, gain, width; };
    constexpr std::array<EqBand, 6> eqBands { { { eq::lowCut, -1, -1 }, { eq::lowFreq, eq::lowGain, -1 }, { eq::freq1, eq::gain1, eq::q1 },
                                                { eq::freq2, eq::gain2, eq::q2 }, { eq::highFreq, eq::highGain, -1 }, { eq::highCut, -1, -1 } } };
}

//==============================================================================
// One line of a strip's effect list. Click to choose, drag to reorder, right-click for more.
class MixerView::Slot final : public juce::Button
{
public:
    Slot (MixerView& v, int t) : Button ("Empty slot"), view (v), slotTrack (t)
    {
        setWantsKeyboardFocus (false);
        onClick = [this]
        {
            if (hidden > 0 || id == 0)
                view.showAddMenu (slotTrack, *this);
            else
                view.select (slotTrack, id);
            if (const auto* e = view.getEffect(); hidden == 0 && e != nullptr && e->id == id && e->type == EffectType::shaper)
                view.openShaper (id);
        };
    }

    void show (const EffectSettings* e, int index, int numHidden)
    {
        id = e != nullptr ? e->id : 0;
        on = e != nullptr && e->on;
        row = index;
        hidden = numHidden;
        text = hidden > 0 ? "+" + juce::String (hidden) + " more" : e != nullptr ? juce::String (EffectInfo::get (e->type).name) : juce::String();
        setTitle (view.names[(size_t) slotTrack] + " slot " + juce::String (index + 1) + (text.isEmpty() ? " empty" : ": " + text));
        setTooltip (hidden > 0 ? "Make the window taller to see them all"
                               : id == 0 ? "Click to add an effect" : "Click to edit, drag to reorder, right-click for more");
        repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto chosen = id != 0 && hidden == 0 && view.effect == id;
        const auto area = getLocalBounds();
        if (chosen)
            g.fillAll (theme::blood);

        g.setColour (dropping ? theme::redText : theme::edge.withAlpha (0.6f));
        g.fillRect (dropping ? area.withHeight (2) : area.withTop (area.getBottom() - 1));
        g.setFont (theme::typed (12.5f));
        g.setColour (chosen || on || hidden > 0 ? theme::bone : theme::faded);
        const auto words = text.isEmpty() && over ? juce::String ("+ add") : text;
        g.drawText (words, area.reduced (3, 0), juce::Justification::centredLeft);

        if (id != 0 && ! on && hidden == 0)   // crossed off the list
            g.fillRect (3, area.getCentreY(), juce::jmin (area.getWidth() - 6, juce::GlyphArrangement::getStringWidthInt (theme::typed (12.5f), text)), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (id != 0 && hidden == 0)
                view.showSlotMenu (slotTrack, id, *this);
            return;
        }
        Button::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (id == 0 || hidden > 0 || e.mods.isPopupMenu())
            return;

        if (dragging || std::abs (e.getDistanceFromDragStartY()) > 6)
        {
            dragging = true;
            mark (targetFor (e));
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;

        if (! std::exchange (dragging, false))
            return Button::mouseUp (e);

        setState (buttonNormal);
        const auto target = targetFor (e);
        mark (nullptr);
        if (target != nullptr && target != this)
            view.move (slotTrack, id, target->row);
    }

private:
    Slot* targetFor (const juce::MouseEvent& e) const
    {
        auto* parent = getParentComponent();
        const auto at = e.getEventRelativeTo (parent).getPosition().withX (getBounds().getCentreX());
        for (auto* child : parent->getChildren())
            if (auto* slot = dynamic_cast<Slot*> (child))
                if (slot->isVisible() && slot->getBounds().contains (at))
                    return slot;
        return nullptr;
    }

    void mark (const Slot* target)
    {
        for (auto* child : getParentComponent()->getChildren())
            if (auto* slot = dynamic_cast<Slot*> (child))
                if (std::exchange (slot->dropping, slot == target) != slot->dropping)
                    slot->repaint();
    }

    MixerView& view;
    const int slotTrack;
    std::uint32_t id = 0;
    juce::String text;
    int row = 0, hidden = 0;
    bool on = false, dropping = false, dragging = false;
};

//==============================================================================
class MixerView::Strip final : public juce::Component
{
public:
    Strip (MixerView& v, int t) : view (v), stripTrack (t)
    {
        nameButton.onClick = [this] { view.select (stripTrack); };
        addAndMakeVisible (nameButton);
        addAndMakeVisible (meter);

        for (int i = 0; i < tracks::maxEffects; ++i)
            addAndMakeVisible (*slots.emplace_back (std::make_unique<Slot> (view, t)));

        setUp (volume, juce::Slider::LinearVertical, TrackSettings::minDb, TrackSettings::maxDb, 0.0);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.onValueChange = [this] { view.editTrack (stripTrack, [v = volume.getValue()] (TrackSettings& s) { s.gainDb = v; }); };
        volume.textFromValueFunction = [] (double v) { return v <= TrackSettings::minDb ? juce::String ("Silent") : juce::String (v, 1) + " dB"; };

        setUp (pan, juce::Slider::RotaryHorizontalVerticalDrag, -1.0, 1.0, 0.0);
        pan.getProperties().set ("letter", "P");
        pan.setTooltip ("Pan. Double-click for the centre");
        pan.onValueChange = [this] { view.editTrack (stripTrack, [v = pan.getValue()] (TrackSettings& s) { s.pan = std::abs (v) < 0.02 ? 0.0 : v; }); };
        pan.textFromValueFunction = [] (double v)
        {
            const auto percent = juce::roundToInt (std::abs (v) * 100.0);
            return percent < 2 ? juce::String ("Centre") : juce::String (percent) + (v < 0.0 ? "% left" : "% right");
        };

        if (tracks::isSource (t))
            for (size_t s = 0; s < sends.size(); ++s)
            {
                const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + (int) s));
                setUp (sends[s], juce::Slider::RotaryHorizontalVerticalDrag, TrackSettings::minDb, TrackSettings::maxDb, TrackSettings::minDb);
                sends[s].setSkewFactorFromMidPoint (-12.0);
                sends[s].getProperties().set ("letter", letter);
                sends[s].setTooltip ("How much goes to Send " + letter + ". Double-click to turn it off");
                sends[s].onValueChange = [this, s] { view.editTrack (stripTrack, [s, v = sends[s].getValue()] (TrackSettings& to) { to.sendDb[s] = v; }); };
                sends[s].textFromValueFunction = volume.textFromValueFunction;
            }

        if (tracks::canDuck (t))
        {
            setUp (duck, juce::Slider::RotaryHorizontalVerticalDrag, 0.0, 1.0, 0.0);
            duck.getProperties().set ("letter", "SC");
            duck.setTooltip ("Sidechain: turn it up and this dips out of the way each time the kick hits. Double-click to turn it off");
            duck.onValueChange = [this] { view.editTrack (stripTrack, [v = duck.getValue()] (TrackSettings& to) { to.duck = v < 0.01 ? 0.0 : v; }); };
            duck.textFromValueFunction = [] (double v) { return v < 0.01 ? juce::String ("Sidechain off") : "Dips " + juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        }

        using What = Target::What;
        for (const auto& [knob, what] : { std::pair (&volume, What::volume), { &pan, What::pan }, { &sends[0], What::sendA }, { &sends[1], What::sendB } })
            knob->onAutomate = [this, what = what] { view.onAutomate ({ what, stripTrack }); };

        for (auto* button : { &mute, &solo })
        {
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonOnColourId, theme::red);
        }
        addAndMakeVisible (mute);
        mute.setTooltip ("Mute");
        mute.onClick = [this] { view.editTrack (stripTrack, [] (TrackSettings& s) { s.mute = ! s.mute; }); };
        if (t != tracks::master)
            addAndMakeVisible (solo);
        solo.setTooltip ("Solo: hear only this");
        if (tracks::isSend (t))
        {
            addAndMakeVisible (gone);
            gone.setWantsKeyboardFocus (false);
            gone.setTooltip ("Remove this send, and every track's knob for it");
            gone.onClick = [this] { view.onRemoveSend (stripTrack); };
        }
        solo.onClick = [this] { view.editTrack (stripTrack, [] (TrackSettings& s) { s.solo = ! s.solo; }); };
    }

    void refresh()
    {
        const auto& s = view.settings.tracks[(size_t) stripTrack];
        const auto chosen = view.track == stripTrack;
        if (const auto& name = view.names[(size_t) stripTrack]; nameButton.getButtonText() != name)
        {
            nameButton.setButtonText (name);
            nameButton.setTitle (name + " channel");
            volume.setTitle (name + " volume");
            pan.setTitle (name + " pan");
            sends[0].setTitle (name + " send A");
            sends[1].setTitle (name + " send B");
            duck.setTitle (name + " sidechain");
            gone.setTitle ("Remove " + name);
            mute.setTitle ("Mute " + name);
            solo.setTitle ("Solo " + name);
        }
        volume.setValue (s.gainDb, juce::dontSendNotification);
        pan.setValue (s.pan, juce::dontSendNotification);
        auto moved = false;
        for (size_t i = 0; i < sends.size(); ++i)
        {
            sends[i].setValue (s.sendDb[i], juce::dontSendNotification);
            const auto wanted = tracks::isSource (stripTrack) && view.settings.sends[i];
            moved = moved || sends[i].isVisible() != wanted;
            sends[i].setVisible (wanted);
        }
        if (moved)
            resized();
        duck.setValue (s.duck, juce::dontSendNotification);
        mute.setToggleState (s.mute, juce::dontSendNotification);
        solo.setToggleState (s.solo, juce::dontSendNotification);

        const auto light = stripTrack == tracks::master && ! chosen;
        nameButton.setColour (juce::TextButton::buttonColourId, chosen ? theme::red : light ? theme::bone : juce::Colours::transparentBlack);
        nameButton.setColour (juce::TextButton::textColourOffId, chosen || light ? theme::ink : theme::bone);

        const auto count = (int) s.effects.size();
        for (int i = 0; i < tracks::maxEffects; ++i)
        {
            const auto isLast = i == rows - 1 && count > rows;
            slots[(size_t) i]->show (i < count ? &s.effects[(size_t) i] : nullptr, i, isLast ? count - i : 0);
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto chosen = view.track == stripTrack;
        if (chosen)
            g.fillAll (theme::deep);
        g.setColour (chosen ? theme::red : theme::rule.brighter (0.15f));
        g.drawRect (getLocalBounds(), chosen ? 2 : 1);
        if (tracks::isSource (stripTrack))
        {
            g.setColour (getTrackColour (stripTrack));
            g.fillRect (2, 30, getWidth() - 4, tracks::isPad (stripTrack) ? 1 : 4);
        }
        g.setColour (theme::bone);
        g.setFont (theme::typed (14.0f));
        g.drawText (shortDb (view.settings.tracks[(size_t) stripTrack].gainDb), levelText, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (2);
        nameButton.setBounds (area.removeFromTop (28));
        auto bottom = area.removeFromBottom (30).reduced (5, 3);
        if (solo.isVisible())
        {
            solo.setBounds (bottom.removeFromRight (24));
            bottom.removeFromRight (3);
        }
        mute.setBounds (bottom.removeFromRight (24));
        levelText = bottom;

        constexpr int rowHeight = 17, faderSpace = 124;
        area.removeFromTop (6);
        rows = juce::jlimit (1, tracks::maxEffects, (area.getHeight() - faderSpace) / rowHeight);
        auto list = area.removeFromTop (rows * rowHeight).reduced (4, 0);
        for (int i = 0; i < tracks::maxEffects; ++i)
        {
            slots[(size_t) i]->setVisible (i < rows);
            if (i < rows)
                slots[(size_t) i]->setBounds (list.removeFromTop (rowHeight));
        }

        area.reduce (8, 6);
        meter.setBounds (area.removeFromLeft (16));
        auto knobs = area.removeFromRight (30);
        volume.setBounds (area.withSizeKeepingCentre (juce::jmin (40, area.getWidth()), area.getHeight()));
        if (gone.isVisible())
            gone.setBounds (knobs.removeFromBottom (24).withSizeKeepingCentre (24, 24));
        const auto each = juce::jmin (32, knobs.getHeight() / 4);
        for (auto* knob : { &pan, &duck, &sends[0], &sends[1] })
            if (knob->isVisible())
                knob->setBounds (knobs.removeFromTop (each).withSizeKeepingCentre (juce::jmin (30, each - 1), juce::jmin (30, each - 1)));
    }

    Meter meter;

private:
    void setUp (KnobSlider& slider, juce::Slider::SliderStyle style, double low, double high, double reset)
    {
        slider.setSliderStyle (style);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange (low, high, style == juce::Slider::LinearVertical ? 0.1 : 0.0);
        slider.setDoubleClickReturnValue (true, reset);
        slider.setMouseDragSensitivity (150);
        slider.setPopupDisplayEnabled (true, false, &view);       // inside the window, and only while dragging
        slider.setWantsKeyboardFocus (false);
        slider.setScrollWheelEnabled (true);
        addAndMakeVisible (slider);
    }

    MixerView& view;
    const int stripTrack;
    int rows = 1;
    juce::Rectangle<int> levelText;
    juce::TextButton nameButton, mute { "M" }, solo { "S" }, gone { "X" };
    std::vector<std::unique_ptr<Slot>> slots;
    KnobSlider volume, pan, duck;
    std::array<KnobSlider, tracks::numSends> sends;
};

//==============================================================================
class MixerView::StripSheet final : public juce::Component
{
public:
    explicit StripSheet (MixerView& v) : view (v)
    {
        for (int t = 0; t < tracks::count; ++t)
            strips.push_back (std::make_unique<Strip> (v, t));
        scroll.setViewedComponent (&row, false);
        scroll.setScrollBarsShown (false, true);
        scroll.setScrollBarThickness (10);
        addAndMakeVisible (scroll);
    }

    void refresh()
    {
        for (auto& strip : strips)
            strip->refresh();
    }

    void resized() override    { layOut(); }

    // The master stays put, and the rest scroll sideways if they don't fit
    void layOut()
    {
        auto area = getLocalBounds();
        const auto count = (int) view.shown.size();
        if (count == 0 || area.isEmpty())
            return;

        for (int t = 0; t < tracks::count; ++t)
        {
            auto& strip = *strips[(size_t) t];
            const auto wanted = std::find (view.shown.begin(), view.shown.end(), t) != view.shown.end();
            auto* parent = ! wanted ? nullptr : t == tracks::master ? (juce::Component*) this : &row;
            if (strip.getParentComponent() != parent)
                parent != nullptr ? parent->addAndMakeVisible (strip) : strip.getParentComponent()->removeChildComponent (&strip);
        }

        constexpr int gap = 6, least = 88;
        const auto fits = (area.getWidth() + gap) / count >= least + gap;
        const auto each = fits ? juce::jmin (140.0, (double) (area.getWidth() + gap) / count) : (double) (least + gap);
        strips[tracks::master]->setBounds (area.removeFromRight ((int) each - gap));
        area.removeFromRight (gap);
        scroll.setBounds (area);
        const auto height = area.getHeight() - (fits ? 0 : 14);
        row.setSize (fits ? area.getWidth() : (int) (each * (count - 1)) - gap, height);
        for (int i = 0; i + 1 < count; ++i)
        {
            const auto x = (int) (each * i);
            strips[(size_t) view.shown[(size_t) i]]->setBounds (x, 0, (int) (each * (i + 1)) - gap - x, height);
        }
    }

    juce::Component row;
    juce::Viewport scroll;
    std::vector<std::unique_ptr<Strip>> strips;

private:
    MixerView& view;
};

//==============================================================================
class MixerView::OrderForm final : public Sheet
{
public:
    explicit OrderForm (MixerView& v) : Sheet ("Effects", theme::pane), view (v)
    {
        for (const auto& group : groups)
            for (const auto type : group.types)
            {
                auto& box = *boxes.emplace_back (std::make_unique<juce::ToggleButton> (EffectInfo::get (type).name));
                box.setClickingTogglesState (false);
                box.setWantsKeyboardFocus (false);
                box.onClick = [this, type]
                {
                    const auto& effects = view.getTrack().effects;
                    const auto last = std::find_if (effects.rbegin(), effects.rend(), [&] (const EffectSettings& e) { return e.type == type; });
                    if (last != effects.rend())
                        view.remove (view.track, last->id);
                    else
                        view.add (view.track, EffectSettings (type));
                };
                addAndMakeVisible (box);
                types.push_back (type);
            }
    }

    void refresh()
    {
        const auto& effects = view.getTrack().effects;
        const auto full = effects.size() >= tracks::maxEffects;
        setNote ("On " + view.names[(size_t) view.track] + (full ? " (full)" : ""));

        for (size_t i = 0; i < boxes.size(); ++i)
            boxes[i]->setToggleState (std::any_of (effects.begin(), effects.end(), [type = types[i]] (const EffectSettings& e) { return e.type == type; }), juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        Sheet::paint (g);
        g.setColour (theme::redText);
        g.setFont (theme::heading (19.0f));
        for (size_t i = 0; i < groups.size(); ++i)
            g.drawText (groups[i].name, getColumn (i).removeFromTop (22), juce::Justification::centredLeft);
    }

    void resized() override
    {
        size_t longest = 0, box = 0;
        for (const auto& group : groups)
            longest = juce::jmax (longest, group.types.size());
        for (size_t i = 0; i < groups.size(); ++i)
        {
            auto column = getColumn (i).withTrimmedTop (22);
            const auto height = juce::jmin (32, column.getHeight() / (int) longest);
            for (size_t row = 0; row < groups[i].types.size(); ++row)
                boxes[box++]->setBounds (column.removeFromTop (height));
        }
    }

private:
    juce::Rectangle<int> getColumn (size_t i) const
    {
        const auto area = getContent();
        const auto width = area.getWidth() / (int) groups.size();
        return area.withX (area.getX() + width * (int) i).withWidth (width - 6);
    }

    MixerView& view;
    std::vector<std::unique_ptr<juce::ToggleButton>> boxes;
    std::vector<EffectType> types;
};

//==============================================================================
class MixerView::EqCurve final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int param, float value)> onChange;
    std::function<void (int band)> onBand;

    EqCurve()    { setTitle ("EQ curve"); setTooltip ("Drag a point to shape the sound. Turn the wheel over it to make it wider or narrower"); }

    void show (const EffectValues& v, int chosenBand)
    {
        values = v;
        band = chosenBand;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour (theme::ink);
        g.fillRect (area);

        g.setFont (theme::typed (11.0f));
        for (const auto& [hz, name] : { std::pair (100.0f, "100"), { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        {
            const auto x = toX (hz);
            g.setColour (theme::rule);
            g.fillRect (x, 0.0f, 1.0f, area.getHeight());
            g.setColour (theme::faded);
            g.drawText (name, (int) x + 3, getHeight() - 15, 40, 13, juce::Justification::centredLeft);
        }
        g.setColour (theme::rule);
        for (const auto db : { -12.0f, 0.0f, 12.0f })
            g.fillRect (0.0f, toY (db), area.getWidth(), 1.0f);

        constexpr double shownRate = 96000.0;   // high enough that the top of the curve isn't bent by the edge
        const auto filters = designEq (values, shownRate);
        juce::Path curve;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            double gain = 1.0;
            for (const auto& f : filters)
                gain *= f.getMagnitude (toHz ((float) x), shownRate);
            const auto y = juce::jlimit (-4.0f, area.getHeight() + 4.0f, toY ((float) (20.0 * std::log10 (juce::jmax (1.0e-6, gain)))));
            x == 0 ? curve.startNewSubPath (0.0f, y) : curve.lineTo ((float) x, y);
        }
        g.setColour (theme::bone);
        g.strokePath (curve, juce::PathStrokeType (3.0f));

        for (size_t i = 0; i < eqBands.size(); ++i)
        {
            const auto spot = juce::Rectangle<float> (14.0f, 14.0f).withCentre (getPoint ((int) i));
            g.setColour ((int) i == band ? theme::red : theme::ink);
            g.fillRect (spot);
            g.setColour ((int) i == band ? theme::red : theme::bone);
            g.drawRect (spot, 2.0f);
        }
        g.setColour (theme::edge);
        g.drawRect (area, 1.5f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto nearest = 0;
        for (int i = 1; i < (int) eqBands.size(); ++i)
            if (getPoint (i).getDistanceFrom (e.position) < getPoint (nearest).getDistanceFrom (e.position))
                nearest = i;

        grabbed = getPoint (nearest).getDistanceFrom (e.position) < 24.0f;
        if (grabbed)
        {
            offset = getPoint (nearest) - e.position;
            onBand (nearest);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! grabbed)
            return;

        const auto at = e.position + offset;
        const auto& b = eqBands[(size_t) band];
        change (b.frequency, toHz (at.x));
        if (b.gain >= 0)
            change (b.gain, (0.5f - at.y / (float) getHeight()) * 2.0f * range);
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        const auto& b = eqBands[(size_t) band];
        if (grabbed)
            for (const auto p : { b.gain >= 0 ? b.gain : b.frequency, b.width })
                if (p >= 0)
                    onChange (p, EffectInfo::get (EffectType::eq).params[(size_t) p].initial);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (const auto p = eqBands[(size_t) band].width; p >= 0)
            change (p, values[(size_t) p] * std::exp2 (wheel.deltaY * 1.5f));
    }

private:
    static constexpr float range = 20.0f;

    float toX (float hz) const    { return std::log (hz / 20.0f) / std::log (1000.0f) * (float) getWidth(); }
    float toHz (float x) const    { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, x / (float) getWidth())); }
    float toY (float db) const    { return (0.5f - db / (2.0f * range)) * (float) getHeight(); }

    void change (int p, float value)
    {
        const auto& info = EffectInfo::get (EffectType::eq).params[(size_t) p];
        onChange (p, juce::jlimit (info.low, info.high, value));
    }

    juce::Point<float> getPoint (int i) const
    {
        const auto& b = eqBands[(size_t) i];
        const auto x = juce::jlimit (9.0f, (float) getWidth() - 9.0f, toX (values[(size_t) b.frequency]));
        return { x, toY (b.gain >= 0 ? values[(size_t) b.gain] : 0.0f) };
    }

    EffectValues values {};
    int band = 2;
    bool grabbed = false;
    juce::Point<float> offset;
};

//==============================================================================
class MixerView::EffectPanel final : public Sheet
{
public:
    explicit EffectPanel (MixerView& v) : Sheet ("", theme::pane), view (v)
    {
        for (auto* child : std::initializer_list<juce::Component*> { &on, &removeButton, &curve, &openButton })
            addChildComponent (child);
        setUpButton (*this, openButton, "Shows its curves, over the mixer", [this] { view.openShaper (view.effect); });

        on.setTitle ("Effect on");
        on.setWantsKeyboardFocus (false);
        on.setClickingTogglesState (false);
        on.setTooltip ("Switch it off to compare, without losing its settings");
        on.onClick = [this] { view.editEffect (view.effect, [] (EffectSettings& e) { e.on = ! e.on; }); };
        removeButton.setWantsKeyboardFocus (false);
        removeButton.onClick = [this] { view.remove (view.track, view.effect); };
        curve.onChange = [this] (int p, float v) { set (p, v); };
        curve.onBand = [this] (int b) { band = b; refresh(); };
    }

    void refresh()
    {
        const auto* e = view.getEffect();
        on.setVisible (e != nullptr);
        removeButton.setVisible (e != nullptr);
        curve.setVisible (e != nullptr && e->type == EffectType::eq);
        openButton.setVisible (e != nullptr && e->type == EffectType::shaper);

        if (e == nullptr)
        {
            setHeading (view.names[(size_t) view.track]);
            setMessage ("No effects here yet. Tick one above to add it.");
            sliders.clear();
            shown = {};
            return;
        }

        const auto isEq = e->type == EffectType::eq;
        const auto& info = EffectInfo::get (e->type);
        setHeading (juce::String (info.name) + " on " + view.names[(size_t) view.track]);
        setMessage ({});
        on.setToggleState (e->on, juce::dontSendNotification);

        // Only build new controls for a different effect, so one being dragged isn't pulled away
        const std::pair wanted (e->id, isEq ? band : -1);
        if (shown != wanted)
        {
            shown = wanted;
            sliders.clear();
            const auto addSlider = [&] (int p)
            {
                auto slider = std::make_unique<ParamSlider> (info.params[(size_t) p], e->values[(size_t) p]);
                slider->onValueChange = [this, p, s = slider.get()] { set (p, (float) s->getValue()); };
                slider->onAutomate = [this, p] { view.onAutomate ({ Target::What::effect, view.track, view.effect, p }); };
                addAndMakeVisible (*slider);
                sliders.emplace_back (p, std::move (slider));
            };

            if (isEq)
            {
                const auto& b = eqBands[(size_t) band];
                for (const auto p : { b.frequency, b.gain, b.width })
                    if (p >= 0)
                        addSlider (p);
            }
            else
                for (int p = 0; p < (int) info.params.size(); ++p)
                    addSlider (p);
            resized();
        }

        for (auto& [p, slider] : sliders)
            slider->setValue (e->values[(size_t) p], juce::dontSendNotification);
        curve.show (e->values, band);
        repaint();
    }

    void updateReduction (Engine& engine)
    {
        if (! showsReduction())
            return;

        const auto next = juce::jmax (engine.takeReduction (view.effect), reduction - 0.6f, 0.0f);
        if (std::exchange (reduction, next) != next)
            repaint (getReductionArea());
    }

    void paint (juce::Graphics& g) override
    {
        Sheet::paint (g);
        if (const auto* e = view.getEffect(); e != nullptr && e->type == EffectType::autoTune)
        {
            g.setColour (theme::faded);
            g.setFont (theme::typed (12.5f));
            g.drawFittedText ("Your song is in " + view.songKey + ". Change that in the piano roll, or pick a key here.", getReductionArea(), juce::Justification::centredLeft, 1, 0.8f);
        }
        if (! showsReduction())
            return;

        auto area = getReductionArea();
        g.setColour (theme::bone);
        g.setFont (theme::heading (16.0f));
        g.drawText ("Turning down", area.removeFromLeft (92), juce::Justification::centredLeft);
        g.setFont (theme::typed (14.0f));
        g.drawText (juce::String (reduction, 1) + " dB", area.removeFromRight (68), juce::Justification::centredRight);
        area = area.withSizeKeepingCentre (area.getWidth(), 10);
        g.setColour (theme::edge);
        g.drawRect (area, 1);
        g.setColour (theme::red);
        g.fillRect (area.withWidth (juce::roundToInt ((float) area.getWidth() * juce::jmin (1.0f, reduction / 24.0f))));
    }

    void resized() override
    {
        auto top = getLocalBounds().reduced (20, 14).removeFromTop (30);
        removeButton.setBounds (top.removeFromRight (76));
        top.removeFromRight (10);
        on.setBounds (top.removeFromRight (56));

        auto area = getContent();
        if (openButton.isVisible())
        {
            openButton.setBounds (area.removeFromTop (34).removeFromLeft (150));
            area.removeFromTop (12);
        }
        if (curve.isVisible())
        {
            auto row = area.removeFromBottom (28);
            area.removeFromBottom (8);
            curve.setBounds (area);
            const auto width = row.getWidth() / 3;
            for (auto& [p, slider] : sliders)
                slider->setBounds (row.removeFromLeft (width).withTrimmedRight (14));
            return;
        }

        if (const auto* e = view.getEffect(); showsReduction() || (e != nullptr && e->type == EffectType::autoTune))
            area.removeFromBottom (24);
        const auto count = (int) sliders.size(), numRows = (count + 1) / 2, columnWidth = (area.getWidth() - 24) / 2;
        const auto height = juce::jmin (42, area.getHeight() / juce::jmax (1, numRows));
        for (int i = 0; i < count; ++i)
            sliders[(size_t) i].second->setBounds (area.getX() + (i / numRows) * (columnWidth + 24), area.getY() + (i % numRows) * height, columnWidth, height - 6);
    }

private:
    bool showsReduction() const
    {
        const auto* e = view.getEffect();
        using E = EffectType;
        constexpr std::array shows { E::compressor, E::limiter, E::multiband, E::gate, E::clipper };
        return e != nullptr && std::find (shows.begin(), shows.end(), e->type) != shows.end();
    }

    juce::Rectangle<int> getReductionArea() const    { return getContent().removeFromBottom (20); }

    void set (int p, float value)
    {
        view.editEffect (view.effect, [p, value] (EffectSettings& e) { e.values[(size_t) p] = value; });
    }

    MixerView& view;
    juce::ToggleButton on { "On" };
    juce::TextButton removeButton { "Remove" }, openButton { "Open the shaper" };
    EqCurve curve;
    int band = 2;
    std::pair<std::uint32_t, int> shown {};
    std::vector<std::pair<int, std::unique_ptr<ParamSlider>>> sliders;
    float reduction = 0.0f;
};

//==============================================================================
MixerView::MixerView()
    : strips (std::make_unique<StripSheet> (*this)), form (std::make_unique<OrderForm> (*this)), panel (std::make_unique<EffectPanel> (*this))
{
    addAndMakeVisible (*strips);
    addAndMakeVisible (*form);
    addAndMakeVisible (*panel);
    addChildComponent (shaper);
    shaper.setTitle ("Shaper");
    shaper.onEdit = [this] (std::function<void (ShaperSettings&)> change)
    {
        editEffect (shaperOpen, [&] (EffectSettings& e)
        {
            auto s = e.rack.get();
            change (s);
            e.rack.set (std::move (s));
        });
    };
    shaper.onMix = [this] (float v) { editEffect (shaperOpen, [v] (EffectSettings& e) { e.values[0] = v; }); };
    shaper.onSwitch = [this] { editEffect (shaperOpen, [] (EffectSettings& e) { e.on = ! e.on; }); };
    shaper.onClose = [this] { openShaper (0); };
    shaper.onAutomateMix = [this] { onAutomate ({ Target::What::effect, track, shaperOpen, 0 }); };
}

void MixerView::openShaper (std::uint32_t id)
{
    shaperOpen = id;
    refresh();
}

bool MixerView::handleKey (const juce::KeyPress& key)    { return shaper.isVisible() && shaper.handleKey (key); }

MixerView::~MixerView() = default;

void MixerView::showTrack (int t)    { select (t); }

const EffectSettings* MixerView::getEffect() const
{
    const auto index = indexOf (getTrack().effects, effect);
    return index < 0 ? nullptr : &getTrack().effects[(size_t) index];
}

void MixerView::setMixer (const MixerSettings& s, const std::vector<int>& tracksShown, std::vector<juce::String> trackNames, const juce::String& key)
{
    songKey = key;
    names = std::move (trackNames);
    settings = s;
    if (std::exchange (shown, tracksShown) != tracksShown)
        strips->layOut();
    if (std::find (shown.begin(), shown.end(), track) == shown.end())
        track = tracks::master;
    refresh();
}

void MixerView::refresh()
{
    if (getEffect() == nullptr)
        effect = getTrack().effects.empty() ? 0 : getTrack().effects.front().id;

    strips->refresh();
    form->refresh();
    panel->refresh();

    const auto* e = getEffect();
    if (e == nullptr || e->id != shaperOpen || e->type != EffectType::shaper)
        shaperOpen = 0;
    shaper.setVisible (shaperOpen != 0);
    if (shaperOpen != 0)
        shaper.show (*e, names[(size_t) track]);
}

void MixerView::select (int newTrack, std::uint32_t newEffect)
{
    track = newTrack;
    effect = newEffect;
    refresh();
}

void MixerView::editTrack (int t, std::function<void (TrackSettings&)> change)
{
    onEdit ([&] (MixerSettings& m) { change (m.tracks[(size_t) t]); });
}

void MixerView::editEffect (std::uint32_t id, std::function<void (EffectSettings&)> change)
{
    onEdit ([&] (MixerSettings& m)
    {
        for (auto& t : m.tracks)
            for (auto& e : t.effects)
                if (e.id == id)
                    change (e);
    });
}

void MixerView::add (int t, EffectSettings e)
{
    if (settings.tracks[(size_t) t].effects.size() >= tracks::maxEffects)
        return;

    track = t;
    editTrack (t, [&] (TrackSettings& s) { s.effects.push_back (e); });
    select (t, e.id);
    if (e.type == EffectType::shaper)
        openShaper (e.id);
}

void MixerView::remove (int t, std::uint32_t id)
{
    editTrack (t, [id] (TrackSettings& s) { std::erase_if (s.effects, [id] (const EffectSettings& e) { return e.id == id; }); });
}

void MixerView::move (int t, std::uint32_t id, int newIndex)
{
    editTrack (t, [&] (TrackSettings& s)
    {
        const auto from = indexOf (s.effects, id), to = juce::jlimit (0, (int) s.effects.size() - 1, newIndex);
        if (from < 0 || from == to)
            return;
        const auto moving = s.effects[(size_t) from];
        s.effects.erase (s.effects.begin() + from);
        s.effects.insert (s.effects.begin() + to, moving);
    });
    select (t, id);
}

void MixerView::showSlotMenu (int t, std::uint32_t id, juce::Component& at)
{
    const auto& effects = settings.tracks[(size_t) t].effects;
    const auto index = indexOf (effects, id);
    if (index < 0)
        return;

    select (t, id);
    juce::PopupMenu menu;
    menu.addItem (effects[(size_t) index].on ? "Switch off" : "Switch on", [this, id] { editEffect (id, [] (EffectSettings& e) { e.on = ! e.on; }); });
    menu.addItem ("Move up", index > 0, false, [this, t, id, index] { move (t, id, index - 1); });
    menu.addItem ("Move down", index + 1 < (int) effects.size(), false, [this, t, id, index] { move (t, id, index + 1); });
    menu.addItem ("Duplicate", effects.size() < tracks::maxEffects, false, [this, t, copy = effects[(size_t) index]]() mutable
    {
        copy.id = EffectSettings::newId();
        add (t, copy);
    });
    menu.addSeparator();
    menu.addItem ("Remove", [this, t, id] { remove (t, id); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at));
}

void MixerView::showAddMenu (int t, juce::Component& at)
{
    select (t);
    juce::PopupMenu menu;
    for (const auto& group : groups)
    {
        juce::PopupMenu effects;
        for (const auto type : group.types)
            effects.addItem (EffectInfo::get (type).name, [this, t, type] { add (t, EffectSettings (type)); });
        menu.addSubMenu (group.name, effects, getTrack().effects.size() < tracks::maxEffects);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (at));
}

void MixerView::updateMeters (Engine& engine)
{
    for (int t = 0; t < tracks::count; ++t)
        strips->strips[(size_t) t]->meter.update (engine.takeTrackPeak (t));
    panel->updateReduction (engine);
    if (shaper.isVisible())
        shaper.update (engine.getScope (shaperOpen).get());
}

void MixerView::resized()
{
    constexpr int gap = 10;
    auto area = getLocalBounds().reduced (10, 6);
    auto right = area.removeFromRight (juce::jlimit (560, 780, area.getWidth() * 45 / 100));
    area.removeFromRight (gap);
    strips->setBounds (area);
    form->setBounds (right.removeFromTop (juce::jlimit (204, 276, right.getHeight() * 50 / 100)));
    right.removeFromTop (gap);
    panel->setBounds (right);
    shaper.setBounds (getLocalBounds().reduced (10, 6));
    strips->refresh();   // how many slots fit may have changed
}

} // namespace deadbeat
