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

    struct EqBand { int frequency, gain, width; };
    constexpr std::array<EqBand, 6> eqBands { { { eq::lowCut, -1, -1 }, { eq::lowFreq, eq::lowGain, -1 }, { eq::freq1, eq::gain1, eq::q1 },
                                                { eq::freq2, eq::gain2, eq::q2 }, { eq::highFreq, eq::highGain, -1 }, { eq::highCut, -1, -1 } } };
}

//==============================================================================
class MixerView::Strip final : public juce::Component
{
public:
    Strip (MixerView& v, int t) : view (v), stripTrack (t)
    {
        nameButton.onClick = [this] { view.select (stripTrack); };
        nameButton.onDoubleClick = [this] { if (tracks::isSource (stripTrack) && ! tracks::isPad (stripTrack)) view.onRename (stripTrack, nameButton); };
        addAndMakeVisible (nameButton);
        addAndMakeVisible (meter);

        setUp (volume, juce::Slider::LinearVertical, TrackSettings::minDb, TrackSettings::maxDb, 0.0);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.onValueChange = [this] { view.editTrack (stripTrack, [v = volume.getValue()] (TrackSettings& s) { s.gainDb = v; }); };
        volume.textFromValueFunction = [] (double v) { return v <= TrackSettings::minDb ? juce::String ("Silent") : juce::String (v, 1) + " dB"; };

        setUp (pan, juce::Slider::RotaryHorizontalVerticalDrag, -1.0, 1.0, 0.0);
        pan.getProperties().set ("letter", "Pan");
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
            duck.getProperties().set ("letter", "Sidechain\nto kick");
            duck.setTooltip ("Sidechain: turn it up and this dips out of the way each time the kick hits. Double-click to turn it off");
            duck.onValueChange = [this] { view.editTrack (stripTrack, [v = duck.getValue()] (TrackSettings& to) { to.duck = v < 0.01 ? 0.0 : v; }); };
            duck.textFromValueFunction = [] (double v) { return v < 0.01 ? juce::String ("Off") : "Dips " + juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        }

        using What = Target::What;
        for (const auto& [knob, what] : { std::pair (&volume, What::volume), { &pan, What::pan }, { &sends[0], What::sendA }, { &sends[1], What::sendB } })
            knob->onAutomate = [this, what = what] { view.onAutomate ({ what, stripTrack }); };

        theme::setKind ({ &mute }, theme::Key::mute);
        theme::setKind ({ &solo }, theme::Key::solo);
        theme::setKind ({ &nameButton, &gone }, theme::Key::name);
        for (auto* button : { &mute, &solo })
        {
            button->setWantsKeyboardFocus (false);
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
        if (const auto& name = view.names[(size_t) stripTrack]; nameButton.getTitle() != name + " channel")
        {
            // One drum of several machines says whose it is underneath
            machine = tracks::isPad (stripTrack) ? view.names[(size_t) tracks::getMachine (stripTrack)] : juce::String();
            if (! name.startsWith (machine + " "))
                machine.clear();
            const auto own = machine.isEmpty() ? name : name.substring (machine.length() + 1);
            nameButton.setButtonText (own.substring (0, 1).toUpperCase() + own.substring (1));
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

        theme::setLit (nameButton, chosen);

        if (const std::tuple now (chosen, s.gainDb, s.effects.size()); std::exchange (drawn, now) != now)      // turning one knob leaves all the others alone
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto chosen = view.track == stripTrack;
        theme::drawTray (g, getLocalBounds().toFloat(), chosen);
        const auto& s = view.settings.tracks[(size_t) stripTrack];
        g.setColour (theme::ink);
        g.setFont (theme::typed (15.0f));
        g.drawText (shortDb (s.gainDb), levelText, juce::Justification::centred, false);
        const auto count = s.effects.size();
        juce::StringArray under { machine, count == 0 ? juce::String() : juce::String (count) + (count == 1 ? " effect" : " effects") };
        under.removeEmptyStrings();
        g.setColour (theme::mid);
        g.setFont (theme::typed (13.0f));
        g.drawFittedText (under.joinIntoString (", "), countText, juce::Justification::centred, 1, 0.75f);

        // Where the fader leaves it as loud as it came in
        const auto y = (float) volume.getY() + (float) volume.getPositionOfValue (0.0);
        g.setColour (theme::low.interpolatedWith (theme::ink, 0.25f));
        g.fillRect ((float) volume.getX(), y - 0.75f, (float) volume.getWidth(), 1.5f);
    }

    // Anywhere on it chooses it
    void mouseDown (const juce::MouseEvent&) override    { view.select (stripTrack); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4);
        nameButton.setBounds (area.removeFromTop (32));
        countText = area.removeFromTop (20);
        auto bottom = area.removeFromBottom (34).reduced (2, 2);
        if (solo.isVisible())
        {
            solo.setBounds (bottom.removeFromRight ((bottom.getWidth() - 4) / 2));
            bottom.removeFromRight (4);
        }
        mute.setBounds (bottom);
        area.reduce (4, 4);

        auto knobs = area.removeFromRight (56);                      // wide enough for "Sidechain"
        meter.setBounds (area.removeFromLeft (12).withTrimmedBottom (22));
        levelText = area.removeFromBottom (22).withLeft (4).withRight (knobs.getX());
        volume.setBounds (area.withSizeKeepingCentre (juce::jmin (44, area.getWidth()), area.getHeight()));
        if (gone.isVisible())
            gone.setBounds (knobs.removeFromBottom (30).withSizeKeepingCentre (30, 30));
        const auto all = { &pan, &duck, &sends[0], &sends[1] };
        const auto more = duck.isVisible() ? 11 : 0;                 // its name takes two lines
        const auto each = juce::jmin (62, (knobs.getHeight() - more) / juce::jmax (1, (int) std::count_if (all.begin(), all.end(), [] (const KnobSlider* k) { return k->isVisible(); })));
        for (auto* knob : all)
            if (knob->isVisible())
                knob->setBounds (knobs.removeFromTop (each + (knob == &duck ? more : 0)).withTrimmedBottom (4));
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
    std::tuple<bool, double, size_t> drawn {};                // chosen, its level, and how many effects it has
    juce::Rectangle<int> levelText, countText;
    juce::String machine;
    struct NameButton final : juce::TextButton
    {
        std::function<void()> onDoubleClick;
        void mouseDoubleClick (const juce::MouseEvent&) override    { onDoubleClick(); }
    };
    NameButton nameButton;
    juce::TextButton mute { "M" }, solo { "S" }, gone { "X" };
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
        scroll.setScrollBarThickness (14);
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

        constexpr int gap = 6, least = stripWidth - gap;
        const auto fits = (area.getWidth() + gap) / count >= least + gap;
        const auto each = fits ? juce::jmin (140.0, (double) (area.getWidth() + gap) / count) : (double) (least + gap);
        strips[tracks::master]->setBounds (area.removeFromRight ((int) each - gap));
        area.removeFromRight (gap);
        scroll.setBounds (area);
        const auto height = area.getHeight() - (fits ? 0 : 18);
        row.setSize (fits ? area.getWidth() : (int) (each * (count - 1)) - gap, height);
        for (int i = 0; i + 1 < count; ++i)
        {
            const auto x = (int) (each * i);
            strips[(size_t) view.shown[(size_t) i]]->setBounds (x, 0, (int) (each * (i + 1)) - gap - x, height);
        }
    }

    // Brings one into sight
    void showStrip (int t)
    {
        const auto& strip = *strips[(size_t) t];
        if (strip.getParentComponent() != &row)
            return;
        const auto left = scroll.getViewPositionX(), wide = scroll.getViewWidth();
        if (strip.getX() < left || strip.getRight() > left + wide)
            scroll.setViewPosition (strip.getX() < left ? strip.getX() : strip.getRight() - wide, 0);
    }

    static constexpr int stripWidth = 114;                 // with the gap after it
    juce::Component row;
    juce::Viewport scroll;
    std::vector<std::unique_ptr<Strip>> strips;

private:
    MixerView& view;
};

//==============================================================================
// The chosen track's effects, in the order its sound goes through them
class MixerView::Rack final : public Sheet
{
public:
    explicit Rack (MixerView& v) : Sheet (""), view (v)
    {
        addAndMakeVisible (list);
        list.onChoose = [this] (std::uint32_t id)
        {
            if (! view.closed)
                return view.select (view.track, id);
            view.effect = id;                                 // opening waits for the mouse to be let go, as it can move this list
            view.browse (false);
        };
        list.onOpen = [this] (std::uint32_t id)
        {
            view.select (view.track, id);
            view.openWindow (id);
        };
        list.onSwitch = [this] (std::uint32_t id) { view.editEffect (id, [] (EffectSettings& e) { e.on = ! e.on; }); };
        list.onMove = [this] (std::uint32_t id, int to) { view.move (view.track, id, to); };
        list.onMenu = [this] (std::uint32_t id, juce::Component& at) { view.showEffectMenu (view.track, id, at); };
        setUpButton (*this, add, {}, [this] { view.isBrowsing() ? view.close() : view.browse (true); });
        setUpButton (*this, presets, {}, [this] { view.onPresets (view.track, presets); });
        setUpButton (*this, save, {}, [this] { view.onSavePreset (view.track, save); });
        add.setTitle ("Add mixer effect");
        add.getProperties().set ("go", true);
        presets.setTitle ("Mixer presets");
        save.setTitle ("Save mixer preset");
    }

    void refresh()
    {
        const auto& effects = view.getTrack().effects;
        setHeading (view.names[(size_t) view.track]);
        list.show (effects, view.isBrowsing() || view.closed ? 0 : view.effect);
        add.setEnabled (effects.size() < tracks::maxEffects);
        theme::setLit (add, view.isBrowsing());
        save.setEnabled (! effects.empty());
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12, 10);
        area.removeFromTop (34);
        auto low = area.removeFromBottom (30);
        save.setBounds (low.removeFromRight (low.getWidth() * 2 / 5));
        presets.setBounds (low.withTrimmedRight (6));
        area.removeFromBottom (8);
        add.setBounds (area.removeFromTop (36));
        area.removeFromTop (8);
        list.setBounds (area);
    }

private:
    MixerView& view;
    EffectList list { tracks::maxEffects };
    juce::TextButton add { "+ Add effect" }, presets { "Presets" }, save { "Save" };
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
        theme::drawWell (g, area);

        g.setFont (theme::typed (11.0f));
        for (const auto& [hz, name] : { std::pair (100.0f, "100"), { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        {
            const auto x = toX (hz);
            g.setColour (theme::low);
            g.fillRect (x, 0.0f, 1.0f, area.getHeight());
            g.setColour (theme::mid);
            g.drawText (name, (int) x + 3, getHeight() - 15, 40, 13, juce::Justification::centredLeft);
        }
        g.setColour (theme::low);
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
        auto under = curve;
        under.lineTo (area.getRight(), toY (0.0f));
        under.lineTo (0.0f, toY (0.0f));
        under.closeSubPath();
        g.setColour (theme::accent.withAlpha (0.18f));
        g.fillPath (under);
        g.setColour (theme::accent);
        g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));

        for (size_t i = 0; i < eqBands.size(); ++i)
        {
            const auto spot = juce::Rectangle<float> (14.0f, 14.0f).withCentre (getPoint ((int) i));
            g.setColour ((int) i == band ? theme::accent : theme::back);
            g.fillEllipse (spot);
            g.setColour ((int) i == band ? theme::accent : theme::ink);
            g.drawEllipse (spot.reduced (0.75f), 1.5f);
        }
        theme::frameWell (g, area);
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
    explicit EffectPanel (MixerView& v) : Sheet (""), view (v)
    {
        for (auto* child : std::initializer_list<juce::Component*> { &on, &closeButton, &removeButton, &curve, &picture, &openButton, &linkButton })
            addChildComponent (child);
        setUpButton (*this, openButton, {}, [this] { view.openWindow (view.effect); });
        openButton.getProperties().set ("go", true);

        setUpButton (*this, linkButton, {}, [this] { linkPitch(); });
        theme::setKind ({ &linkButton }, theme::Key::toggle);
        theme::setKind ({ &closeButton }, theme::Key::name);
        linkButton.setVisible (false);
        linkButton.setTitle ("Link pitch and formant");
        picture.onChange = [this] (int p, float v) { set (p, v); };
        on.setTitle ("Effect on");
        on.setWantsKeyboardFocus (false);
        on.setClickingTogglesState (false);
        on.setTooltip ("Switch it off to compare, without losing its settings");
        on.onClick = [this] { view.editEffect (view.effect, [] (EffectSettings& e) { e.on = ! e.on; }); };
        openButton.setTitle ("Open its window");
        setUpButton (*this, removeButton, {}, [this] { view.remove (view.track, view.effect); });
        removeButton.setTitle ("Remove effect");
        setUpButton (*this, closeButton, {}, [this] { view.close(); });
        closeButton.setTitle ("Close effect");
        curve.onChange = [this] (int p, float v) { set (p, v); };
        curve.onBand = [this] (int b) { band = b; refresh(); };
    }

    void refresh()
    {
        const auto* e = view.getEffect();
        on.setVisible (e != nullptr);
        removeButton.setVisible (e != nullptr);
        closeButton.setVisible (e != nullptr);
        curve.setVisible (e != nullptr && e->type == EffectType::eq);
        openButton.setVisible (e != nullptr && getWindow (e->type) >= 0);
        linkButton.setVisible (e != nullptr && e->type == EffectType::altarBoy);
        picture.setVisible (e != nullptr && EffectPicture::exists (e->type));

        if (e == nullptr)
        {
            setHeading (view.names[(size_t) view.track]);
            sliders.clear();
            cells.clear();                                    // or being resized would touch knobs that are gone
            shown = {};
            return;
        }

        const auto isEq = e->type == EffectType::eq;
        const auto& info = EffectInfo::get (e->type);
        setHeading (info.name);
        on.setToggleState (e->on, juce::dontSendNotification);

        // Only build new controls for a different effect, so one being dragged isn't pulled away
        const std::pair wanted (e->id, isEq ? band : -1);
        if (shown != wanted)
        {
            shown = wanted;
            sliders.clear();
            cells.clear();
            const auto addSlider = [&] (int p)
            {
                auto slider = std::make_unique<ParamSlider> (info.params[(size_t) p], e->values[(size_t) p]);
                slider->onValueChange = [this, p, s = slider.get()] { set (p, (float) s->getValue()); };
                slider->isKnob = ! isEq;
                if (e->type == EffectType::autoTune && p == autoTuneKey)
                    slider->say = [this, format = info.params[(size_t) p]] (float v) { return v < 0.5f ? "Song: " + view.songKey : format.format (v); };
                slider->onAutomate = [this, p] { view.onAutomate ({ Target::What::effect, view.track, view.effect, p }); };
                addAndMakeVisible (*slider);
                cells.push_back (slider.get());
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
                    if (getWindow (e->type) >= 0 && p != info.mixParam)
                        continue;                                           // its window has the rest
                    else if (e->type == EffectType::altarBoy && p == boyLink)
                        cells.insert (cells.begin() + 1, &linkButton);      // between the two it links
                    else
                        addSlider (p);
            resized();
        }

        for (auto& [p, slider] : sliders)
            slider->setValue (getShown (*e, p), juce::dontSendNotification);
        if (e->type == EffectType::altarBoy)
            linkButton.setToggleState (e->values[boyLink] > 0.5f, juce::dontSendNotification);
        curve.show (e->values, band);
        if (picture.isVisible())
            picture.show (*e, view.bpm, view.keyNotes);
        if (std::exchange (drawn, *e) != *e)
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
        if (const auto* e = view.getEffect(); e != nullptr && e->type == EffectType::ott)
            for (const auto& [name, column] : bandColumns)
            {
                theme::drawTray (g, column.toFloat(), false, 6.0f);
                g.setColour (theme::mid);
                g.setFont (theme::heading (15.0f));
                g.drawText (name, column.withHeight (22), juce::Justification::centred);
            }
        if (! showsReduction())
            return;

        auto area = getReductionArea();
        g.setColour (theme::mid);
        g.setFont (theme::heading (15.0f));
        g.drawText ("Reduction", area.removeFromLeft (76), juce::Justification::centredLeft);
        g.setFont (theme::typed (13.0f));
        g.drawText (juce::String (reduction, 1) + " dB", area.removeFromRight (62), juce::Justification::centredRight);
        theme::drawBar (g, area.toFloat().withSizeKeepingCentre ((float) area.getWidth(), 6.0f), 0.0f, juce::jmin (1.0f, reduction / 24.0f));
    }

    void resized() override
    {
        auto top = getLocalBounds().reduced (14, 10).removeFromTop (28);
        closeButton.setBounds (top.removeFromRight (30));
        top.removeFromRight (6);
        on.setBounds (top.removeFromRight (30));
        top.removeFromRight (6);
        removeButton.setBounds (top.removeFromRight (getButtonWidth (removeButton.getButtonText())));

        auto area = getContent();
        if (openButton.isVisible())
        {
            auto row = area.removeFromBottom (76);
            openButton.setBounds (row.removeFromLeft (90).withSizeKeepingCentre (90, 32));
            row.removeFromLeft (12);
            for (auto& [p, slider] : sliders)
                slider->setBounds (row.removeFromLeft (84).reduced (4, 0));
            picture.setBounds (area.withTrimmedBottom (8));
            if (! picture.isVisible())
            {
                openButton.setBounds (getContent().withSizeKeepingCentre (160, 44));
                for (auto& [p, slider] : sliders)
                    slider->setBounds (getContent().removeFromBottom (76).withSizeKeepingCentre (84, 76));
            }
            return;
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

        bandColumns.clear();
        if (showsReduction())
            area.removeFromBottom (24);
        if (const auto* e = view.getEffect(); e != nullptr && e->type == EffectType::ott)
            return layOutOtt (area);

        // Knobs, all one size, in as few rows as they need
        const auto count = (int) cells.size();
        if (count == 0)
            return;
        const auto alone = ! picture.isVisible();
        const auto [across, numRows] = getGrid (count, area.getWidth(), area.getHeight() - (alone ? 0 : 104));
        const auto width = juce::jmin (132, area.getWidth() / across), height = juce::jlimit (58, 112, (area.getHeight() - (alone ? 0 : 104)) / numRows);
        if (! alone)
        {
            picture.setBounds (area.removeFromTop (juce::jlimit (96, 190, area.getHeight() - height * numRows - 8)));
            area.removeFromTop (8);
        }
        const auto knobs = area;
        for (int i = 0; i < count; ++i)
        {
            const auto cell = juce::Rectangle<int> (knobs.getX() + (i % across) * width, knobs.getY() + (i / across) * height, width, height).reduced (3, 2);
            cells[(size_t) i]->setBounds (cells[(size_t) i] == &linkButton ? cell.withTrimmedBottom (28).withSizeKeepingCentre (juce::jmin (58, cell.getWidth()), 28) : cell);
        }
    }

private:
    static constexpr int autoTuneKey = 2, boyPitch = 0, boyFormant = 1, boyLink = 2;

    // Linked, the formant is kept as how far it is from the pitch, and shown as where that puts it
    static float getShown (const EffectSettings& e, int p)
    {
        const auto linked = e.type == EffectType::altarBoy && p == boyFormant && e.values[boyLink] > 0.5f;
        return linked ? juce::jlimit (-12.0f, 12.0f, e.values[boyFormant] + e.values[boyPitch]) : e.values[(size_t) p];
    }

    // Brings them together, so one moves with the other from here on. Turned off, both stay where they are.
    void linkPitch()
    {
        view.editEffect (view.effect, [] (EffectSettings& e)
        {
            const auto on = e.values[boyLink] > 0.5f;
            e.values[boyFormant] = on ? getShown (e, boyFormant) : 0.0f;
            e.values[boyLink] = on ? 0.0f : 1.0f;
        });
    }

    // What works on all of it on top, and a column for each band under it
    void layOutOtt (juce::Rectangle<int> area)
    {
        const auto place = [this] (const char* key, juce::Rectangle<int> where)
        {
            const auto& params = EffectInfo::get (EffectType::ott).params;
            for (auto& [p, slider] : sliders)
                if (juce::String (params[(size_t) p].key) == key)
                {
                    slider->setBounds (where.reduced (3, 2));
                    if (slider->name.length() > 2 && slider->name[slider->name.length() - 2] == ' ')    // the column says which band
                        slider->name = slider->name.dropLastCharacters (2);
                }
        };
        constexpr std::array<const char*, 7> whole { "depth", "time", "up", "down", "inGain", "outGain", "clean" };
        const auto height = juce::jlimit (62, 104, area.getHeight() / 4);
        for (size_t n = 0; n < whole.size();)
        {
            auto line = area.removeFromTop (height);
            const auto across = n == 0 ? 4 : 3;
            const auto width = juce::jmin (132, line.getWidth() / 4);
            for (int i = 0; i < across; ++i)
                place (whole[n++], line.removeFromLeft (width));
        }
        area.removeFromTop (6);
        const std::array<std::pair<const char*, const char*>, 3> bands { { { "Low", "L" }, { "Mid", "M" }, { "High", "H" } } };
        for (int left = 3; const auto& [name, letter] : bands)
        {
            auto column = area.removeFromLeft ((area.getWidth() - 6 * (left - 1)) / left);
            area.removeFromLeft (6);
            --left;
            column.setHeight (juce::jmin (column.getHeight(), 190));
            bandColumns.emplace_back (name, column);
            column.removeFromTop (18);
            for (const auto& pair : { std::pair ("gain", "thresh"), { "up", "down" } })
            {
                auto line = column.removeFromTop (pair.first == std::string_view ("gain") ? column.getHeight() - juce::jmin (54, column.getHeight() / 2) : column.getHeight());    // switches need less
                place ((juce::String (pair.first) + letter).toRawUTF8(), line.removeFromLeft (line.getWidth() / 2));
                place ((juce::String (pair.second) + letter).toRawUTF8(), line);
            }
        }
    }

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
        view.editEffect (view.effect, [p, value] (EffectSettings& e)
        {
            if (e.type == EffectType::altarBoy && p == boyFormant && e.values[boyLink] > 0.5f)
                e.values[boyPitch] = juce::jlimit (-12.0f, 12.0f, value - e.values[boyFormant]);
            else
                e.values[(size_t) p] = value;
        });
    }

    MixerView& view;
    juce::ToggleButton on;
    juce::TextButton closeButton { "X" }, removeButton { "Remove" }, openButton { "Open" }, linkButton { "Link" };
    std::vector<juce::Component*> cells;                  // the knobs and anything among them, in order
    EffectView picture;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> bandColumns;
    EqCurve curve;
    int band = 2;
    std::pair<std::uint32_t, int> shown {};
    std::optional<EffectSettings> drawn;
    std::vector<std::pair<int, std::unique_ptr<ParamSlider>>> sliders;
    float reduction = 0.0f;
};

//==============================================================================
MixerView::MixerView()
    : strips (std::make_unique<StripSheet> (*this)), rack (std::make_unique<Rack> (*this)), panel (std::make_unique<EffectPanel> (*this))
{
    addAndMakeVisible (*strips);
    addAndMakeVisible (*rack);
    addAndMakeVisible (*panel);
    addChildComponent (picker);
    picker.onPick = [this] (EffectType type) { add (track, EffectSettings (type)); };
    picker.onClose = [this] { close(); };
    shaper.onEdit = [this] (std::function<void (ShaperSettings&)> change)
    {
        editEffect (opened[shaperWindow], [&] (EffectSettings& e)
        {
            auto s = e.rack.get();
            change (s);
            e.rack.set (std::move (s));
        });
    };
    shaper.onMix = [this] (float v) { editEffect (opened[shaperWindow], [v] (EffectSettings& e) { e.values[0] = v; }); };
    const auto flip = [this] (int window) { return [this, window] { editEffect (opened[(size_t) window], [] (EffectSettings& e) { e.on = ! e.on; }); }; };
    const auto edit = [this] (int window) { return [this, window] (std::function<void (EffectSettings&)> change) { editEffect (opened[(size_t) window], std::move (change)); }; };
    shaper.onSwitch = flip (shaperWindow);
    shaper.onAutomateMix = [this] { onAutomate ({ Target::What::effect, findChannel (opened[shaperWindow]), opened[shaperWindow], 0 }); };
    eq.onSwitch = flip (eqWindow);
    eq.onAutomate = [this] (int p) { onAutomate ({ Target::What::effect, findChannel (opened[eqWindow]), opened[eqWindow], p }); };
    eq.onChange = [this] (std::vector<std::pair<int, float>> list)
    {
        editEffect (opened[eqWindow], [&] (EffectSettings& e) { for (const auto& [p, v] : list) e.values[(size_t) p] = v; });
    };
    tonalBalance.onSwitch = flip (tonalWindow);
    tonalBalance.onEdit = edit (tonalWindow);
    loudness.onSwitch = flip (loudnessWindow);
    loudness.onEdit = edit (loudnessWindow);
}

int MixerView::getWindow (EffectType type)
{
    switch (type)
    {
        case EffectType::shaper:     return shaperWindow;
        case EffectType::dynamicEq:  return eqWindow;
        case EffectType::tonal:      return tonalWindow;
        case EffectType::loudness:   return loudnessWindow;
        default:                     return -1;
    }
}

juce::Component& MixerView::getContent (int window)
{
    const std::array<juce::Component*, numWindows> all { &shaper, &eq, &tonalBalance, &loudness };
    return *all[(size_t) window];
}

void MixerView::openWindow (std::uint32_t id)
{
    const auto channel = findChannel (id);
    if (channel < 0)
        return;
    const auto& effects = settings.tracks[(size_t) channel].effects;
    const auto window = getWindow (effects[(size_t) indexOf (effects, id)].type);
    if (window < 0)
        return;
    opened[(size_t) window] = id;
    refresh();
    if (opened[(size_t) window] != 0)
        onWindow (window, true);
}

void MixerView::showWindows()
{
    for (int w = 0; w < numWindows; ++w)
    {
        auto& id = opened[(size_t) w];
        if (id == 0)
            continue;
        const auto channel = findChannel (id);
        if (channel < 0)
        {
            id = 0;
            onWindow (w, false);
            continue;
        }
        const auto& effects = settings.tracks[(size_t) channel].effects;
        const auto& e = effects[(size_t) indexOf (effects, id)];
        switch (w)
        {
            case shaperWindow:    shaper.show (e); break;
            case eqWindow:        eq.show (e); break;
            case tonalWindow:     tonalBalance.show (e); break;
            case loudnessWindow:  loudness.show (e); break;
        }
    }
}

int MixerView::findChannel (std::uint32_t id) const
{
    for (int t = 0; t < tracks::count; ++t)
        if (indexOf (settings.tracks[(size_t) t].effects, id) >= 0)
            return t;
    return -1;
}

juce::String MixerView::getTitle (int window) const
{
    constexpr std::array<EffectType, numWindows> types { EffectType::shaper, EffectType::dynamicEq, EffectType::tonal, EffectType::loudness };
    const auto channel = findChannel (opened[(size_t) window]);
    const juce::String name (EffectInfo::get (types[(size_t) window]).name);
    return channel < 0 ? name : name + " on " + names[(size_t) channel];
}

MixerView::~MixerView() = default;

void MixerView::showTrack (int t)    { select (t); }

void MixerView::showEffect (std::uint32_t id)
{
    if (const auto channel = findChannel (id); channel >= 0)
    {
        select (channel, id);
        openWindow (id);
    }
}

const EffectSettings* MixerView::getEffect() const
{
    const auto index = indexOf (getTrack().effects, effect);
    return index < 0 ? nullptr : &getTrack().effects[(size_t) index];
}

void MixerView::setMixer (const MixerSettings& s, const std::vector<int>& tracksShown, std::vector<juce::String> trackNames, const juce::String& key, int notes, double tempo)
{
    songKey = key;
    keyNotes = notes;
    bpm = tempo;
    names = std::move (trackNames);
    settings = s;
    if (std::exchange (shown, tracksShown) != tracksShown)
    {
        resized();
        strips->layOut();
    }
    if (std::find (shown.begin(), shown.end(), track) == shown.end())
        track = tracks::master;
    refresh();
}

void MixerView::refresh()
{
    if (getEffect() == nullptr)
        effect = getTrack().effects.empty() ? 0 : getTrack().effects.front().id;

    if (getTrack().effects.empty() && std::exchange (browsing, false))
        closed = false;                                    // it's what shows anyway
    if (std::exchange (wasOpen, isPanelOpen()) != isPanelOpen())
        resized();
    strips->refresh();
    rack->refresh();
    panel->refresh();
    picker.setCanClose (true);
    picker.setVisible (isBrowsing());
    panel->setVisible (! isBrowsing() && ! closed);

    showWindows();
}

void MixerView::select (int newTrack, std::uint32_t newEffect)
{
    if (track != newTrack || newEffect != 0)
        browsing = false;
    closed = closed && newEffect == 0;
    track = newTrack;
    effect = newEffect != 0 ? newEffect : effect;
    refresh();
    strips->showStrip (track);
}

void MixerView::browse (bool on)
{
    browsing = on;
    refresh();
}

void MixerView::close()
{
    // From the ones to add, back to the effect that was there
    if (! std::exchange (browsing, false))
        closed = true;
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
    openWindow (e.id);
}

void MixerView::remove (int t, std::uint32_t id)
{
    // The one after it is worked on next
    if (const auto& all = settings.tracks[(size_t) t].effects; id == effect && all.size() > 1)
    {
        const auto at = (size_t) indexOf (all, id);
        effect = all[at + 1 < all.size() ? at + 1 : at - 1].id;
    }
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
    if (! closed)
        select (t, id);
}

void MixerView::showEffectMenu (int t, std::uint32_t id, juce::Component& at)
{
    const auto& effects = settings.tracks[(size_t) t].effects;
    const auto index = indexOf (effects, id);
    if (index < 0)
        return;

    if (! closed)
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

void MixerView::updateMeters (Engine& engine)
{
    for (int t = 0; t < tracks::count; ++t)
        strips->strips[(size_t) t]->meter.update (engine.takeTrackPeak (t));
    panel->updateReduction (engine);
    if (const auto id = opened[shaperWindow]; id != 0)
        shaper.update (engine.getScope (id).get());
    if (const auto id = opened[eqWindow]; id != 0)
        eq.update (engine.getSound (id).get());
    if (const auto id = opened[tonalWindow]; id != 0)
        tonalBalance.update (engine.getSound (id).get());
    if (const auto id = opened[loudnessWindow]; id != 0)
        loudness.update (engine.getLoudness (id));
}

void MixerView::resized()
{
    // What the strips don't need goes to the effects
    constexpr int gap = 8;
    auto area = getLocalBounds().reduced (10, 8);
    const auto wanted = (int) shown.size() * StripSheet::stripWidth;
    auto right = area.removeFromRight (juce::jlimit (juce::jmin (690, area.getWidth() * 60 / 100), juce::jmax (690, juce::jmin (940, area.getWidth() * 70 / 100)), area.getWidth() - wanted - gap));
    area.removeFromRight (gap);
    const auto rackWidth = juce::jlimit (176, 220, right.getWidth() * 26 / 100);
    if (! isPanelOpen())                                      // its room goes to any strips that need it
        area.setWidth (juce::jlimit (area.getWidth(), right.getRight() - rackWidth - gap - area.getX(), wanted));
    strips->setBounds (area);
    rack->setBounds (right.withX (area.getRight() + gap).withWidth (rackWidth));
    right.removeFromLeft (rackWidth + gap);
    panel->setBounds (right);
    picker.setBounds (right);
}

} // namespace deadbeat
