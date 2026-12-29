#include "SynthView.h"
#include "engine/TableStore.h"

namespace deadbeat
{

namespace
{
    // A small button with a wave drawn on it
    struct ShapeButton final : juce::Button
    {
        ShapeButton (const juce::String& name, LfoShape s) : Button (name), shape (std::move (s))
        {
            setTitle (name);
            setTooltip (name);
            setWantsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            g.setColour (theme::drawKey (g, theme::Key::name, getLocalBounds().toFloat(), down, over));
            const auto area = getLocalBounds().toFloat().reduced (8.0f, 8.0f);
            juce::Path p;
            for (int i = 0; i <= 40; ++i)
            {
                const auto x = (float) i / 40.0f;
                const juce::Point<float> at (area.getX() + x * area.getWidth(), area.getBottom() - shape.at (x) * area.getHeight());
                i == 0 ? p.startNewSubPath (at) : p.lineTo (at);
            }
            g.strokePath (p, juce::PathStrokeType (2.0f));
        }

        LfoShape shape;
    };

    // Four octaves to click on. Lower down a key is louder.
    struct Keyboard final : juce::Component, juce::SettableTooltipClient
    {
        static constexpr int first = 36, numKeys = 48, numWhite = 28;
        std::function<void (int, int)> onKey;
        std::function<void()> onUp;

        Keyboard()
        {
            setTitle ("Keyboard");
            setTooltip ("Click the keys, or type A to L on your computer keyboard. Z and X change octave. Clicking lower down a key is louder");
        }

        static bool isBlack (int pitch)    { return juce::String ("010100101010")[pitch % 12] == '1'; }

        juce::Rectangle<float> getKey (int pitch) const
        {
            static constexpr int whites[] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };    // the white key it is, or sits after
            const auto w = (float) getWidth() / (float) numWhite, h = (float) getHeight();
            const auto place = (float) ((pitch - first) / 12 * 7 + whites[pitch % 12]);
            return isBlack (pitch) ? juce::Rectangle<float> ((place + 0.68f) * w, 0.0f, 0.64f * w, h * 0.6f) : juce::Rectangle<float> (place * w, 0.0f, w, h);
        }

        int getPitch (juce::Point<float> at) const
        {
            for (const auto black : { true, false })
                for (int p = first; p < first + numKeys; ++p)
                    if (isBlack (p) == black && getKey (p).contains (at))
                        return p;
            return -1;
        }

        void paint (juce::Graphics& g) override
        {
            for (const auto black : { false, true })
                for (int p = first; p < first + numKeys; ++p)
                    if (isBlack (p) == black)
                    {
                        const auto key = getKey (p);
                        const auto down = ((held[(size_t) (p / 64)] >> (p % 64)) & 1) != 0;
                        // Pressed ones are lit, with a gap round them in case the accent is the colour they already were
                        const auto shape = key.reduced (0.7f, 0.0f).withTrimmedTop (-8.0f);
                        g.setColour (black ? theme::back : theme::ink);
                        g.fillRoundedRectangle (shape, theme::round (shape, 2.5f));
                        if (down)
                        {
                            if (! black)
                            {
                                g.setColour (theme::back);
                                g.fillRoundedRectangle (shape.reduced (1.5f), theme::round (shape, 2.0f));
                            }
                            g.setColour (theme::accent);
                            g.fillRoundedRectangle (shape.reduced (4.0f), theme::round (shape, 1.5f));
                        }
                        const auto words = down ? theme::onAccent : black ? theme::mid : theme::back;
                        g.setColour (words);
                        const auto letter = p - typedFrom;
                        if (letter >= 0 && letter < typedKeys.length() && getHeight() >= 46)
                        {
                            g.setFont (theme::typed (12.5f));
                            g.drawText (typedKeys.substring (letter, letter + 1), key.withTrimmedBottom (black ? 3.0f : 16.0f), juce::Justification::centredBottom, false);
                        }
                        if (p % 12 == 0)
                        {
                            g.setFont (theme::typed (12.5f));
                            g.drawText (pitchName (p), key.withTrimmedBottom (2.0f), juce::Justification::centredBottom, false);
                        }
                    }
        }

        void play (const juce::MouseEvent& e)
        {
            const auto pitch = getPitch (e.position);
            if (pitch < 0 || pitch == playing)
                return;
            playing = pitch;
            onKey (pitch, juce::roundToInt (juce::jlimit (0.0f, 1.0f, e.position.y / getKey (pitch).getHeight()) * 60.0f) + 40);
        }

        void mouseDown (const juce::MouseEvent& e) override    { play (e); }
        void mouseDrag (const juce::MouseEvent& e) override    { play (e); }
        void mouseUp (const juce::MouseEvent&) override        { playing = -1; onUp(); }

        int playing = -1, typedFrom = -1000;
        juce::String typedKeys;
        std::array<std::uint64_t, 2> held {};
    };

    // Pushed up and down, and stays where it's put
    struct Wheel final : juce::Slider
    {
        Wheel() : Slider (LinearBarVertical, NoTextBox)
        {
            setRange (0.0, 1.0);
            setTitle ("Mod wheel");
            setTooltip ("Mod wheel. Link it to any knob.");
            setDoubleClickReturnValue (true, 0.0);
            setWantsKeyboardFocus (false);
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            theme::drawWell (g, area);
            const auto y = 3.0f + (1.0f - (float) getValue()) * (area.getHeight() - 14.0f);
            const auto lit = area.withTop (y).reduced (4.0f);
            g.setColour (theme::accent);
            g.fillRoundedRectangle (lit, theme::round (lit, 3.0f));
        }
    };

    // Everything that's linked, in the list on the right
    struct LinkList final : juce::Component
    {
        explicit LinkList (SynthFace& f) : face (f) {}
        static constexpr int rowHeight = 48;

        struct Amount final : juce::Slider
        {
            Amount() : Slider (LinearHorizontal, NoTextBox)
            {
                setRange (-1.0, 1.0, 0.01);
                setDoubleClickReturnValue (true, 0.0);
                setWantsKeyboardFocus (false);
            }

            void paint (juce::Graphics& g) override
            {
                const auto area = getLocalBounds().toFloat().reduced (5.0f, 0.0f);
                const auto y = area.getCentreY(), middle = area.getCentreX(), x = getX (getValue());
                theme::drawBar (g, area.withSizeKeepingCentre (area.getWidth(), 5.0f), 0.5f, (x - area.getX()) / area.getWidth());
                g.setColour (theme::low);
                g.fillRect (middle - 0.5f, y - 5.0f, 1.0f, 10.0f);
                theme::drawBlock (g, juce::Rectangle<float> (9.0f, 15.0f).withCentre ({ x, y }), theme::accent, theme::back, 5.0f);
            }

            float getX (double v) const    { return 5.0f + (float) (v + 1.0) * 0.5f * ((float) getWidth() - 10.0f); }
            void mouseDown (const juce::MouseEvent& e) override    { mouseDrag (e); }
            void mouseDrag (const juce::MouseEvent& e) override    { setValue ((e.position.x - 5.0f) / ((float) getWidth() - 10.0f) * 2.0f - 1.0f); }
            void mouseUp (const juce::MouseEvent&) override {}
        };

        struct Row { std::unique_ptr<Amount> amount; std::unique_ptr<juce::TextButton> remove; };

        void refresh()
        {
            const auto& links = face.patch.links;
            while (rows.size() < links.size())
            {
                const auto i = rows.size();
                auto& row = rows.emplace_back (Row { std::make_unique<Amount>(), std::make_unique<juce::TextButton> ("X") });
                addAndMakeVisible (*row.amount);
                theme::setKind ({ row.remove.get() }, theme::Key::name);
                setUpButton (*this, *row.remove, {}, [this, i] { face.onEdit ([i] (SynthPatch& p) { if (i < p.links.size()) p.links.erase (p.links.begin() + (std::ptrdiff_t) i); }); });
                row.amount->onValueChange = [this, i, slider = row.amount.get()]
                {
                    face.onEdit ([i, v = (float) slider->getValue()] (SynthPatch& p) { if (i < p.links.size()) p.links[i].amount = v; });
                };
            }
            for (size_t i = 0; i < rows.size(); ++i)
            {
                // Spare rows are hidden rather than deleted, as one may be in the middle of removing itself
                rows[i].amount->setVisible (i < links.size());
                rows[i].remove->setVisible (i < links.size());
                if (i >= links.size())
                    continue;
                rows[i].amount->setValue (links[i].amount, juce::dontSendNotification);
                rows[i].amount->setTitle (describe (links[i]));
                rows[i].remove->setTitle ("Remove " + describe (links[i]));
                rows[i].remove->setTooltip (rows[i].remove->getTitle());
            }
            setSize (getWidth(), juce::jmax (60, (int) links.size() * rowHeight));
            resized();
            repaint();
        }

        juce::String describe (const Link& l) const    { return face.patch.sourceName (l.source) + " to " + paramLabel (face.patch, l.target); }

        void resized() override
        {
            for (size_t i = 0; i < rows.size(); ++i)
            {
                auto row = getLocalBounds().withHeight (rowHeight).translated (0, (int) i * rowHeight).withTrimmedRight (4);
                rows[i].remove->setBounds (row.removeFromTop (26).removeFromRight (30));
                rows[i].amount->setBounds (row.removeFromTop (20).withTrimmedRight (54));
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::ink);
            if (face.patch.links.empty())
            {
                g.setFont (theme::heading (18.0f));
                g.drawFittedText ("Drag onto a knob", getLocalBounds().withHeight (50), juce::Justification::topLeft, 2, 1.0f);
            }
            for (size_t i = 0; i < face.patch.links.size(); ++i)
            {
                auto row = getLocalBounds().withHeight (rowHeight).translated (0, (int) i * rowHeight).withTrimmedRight (4);
                g.setColour (theme::low);
                g.fillRect (row.removeFromBottom (3).withHeight (1));
                g.setColour (theme::ink);
                g.setFont (theme::heading (16.0f));
                g.drawFittedText (describe (face.patch.links[i]), row.removeFromTop (24).withTrimmedRight (30), juce::Justification::centredLeft, 1, 0.75f);
                g.setFont (theme::typed (13.5f));
                g.drawText (linkText (face.patch.links[i]), row.removeFromTop (20).removeFromRight (54), juce::Justification::centredRight, false);
            }
        }

        SynthFace& face;
        std::vector<Row> rows;
    };

    LfoShape shapeOf (std::vector<LfoShape::Point> points, bool smooth)    { return { std::move (points), smooth, false }; }
}

//==============================================================================
struct SynthView::Parts
{
    enum class Size { sheet, label };
    struct Heading { juce::String text; juce::Rectangle<int> area; Size size = Size::sheet; };
    struct Panel { juce::Rectangle<int> area; std::vector<Heading> headings; };

    explicit Parts (SynthView& v) : view (v), face (v.face), list (face)
    {
        setUpButton (bar, previous, "Previous patch", [this] { view.onStepPatch (-1); });
        setUpButton (bar, patchButton, "Choose a patch", [this] { view.onPatchMenu (patchButton); });
        theme::setKind ({ &patchButton }, theme::Key::screen);
        setUpButton (bar, next, "Next patch", [this] { view.onStepPatch (1); });
        previous.setTitle ("Previous patch");
        next.setTitle ("Next patch");
        setUpButton (bar, save, "Keep this sound to use in any project", [this]
        {
            askForText (bar, patchButton.getBounds(), face.patch.name, [this] (const juce::String& name) { view.onSavePatch (name); });
        });
        previous.setBounds (0, 0, 32, 28);
        patchButton.setBounds (36, 0, 170, 28);
        next.setBounds (210, 0, 32, 28);
        save.setBounds (248, 0, getButtonWidth (save.getButtonText()), 28);
        effectsButton.setBounds (save.getRight() + 10, 0, getButtonWidth (effectsButton.getButtonText()), 28);
        setUpButton (bar, effectsButton, {}, [this] { view.showEffects (! effects.isVisible()); });
        theme::setKind ({ &effectsButton }, theme::Key::toggle);
        bar.setSize (effectsButton.getRight(), 28);
        view.addChildComponent (effects);
        view.addChildComponent (corner);
        effects.onEdit = [this] (std::function<void (SynthPatch&)> change) { face.onEdit (std::move (change)); };
        effects.getSound = [this] (std::uint32_t id) { return view.getSound != nullptr ? view.getSound (id) : nullptr; };

        for (int i = 0; i < param::numOscs; ++i)
        {
            auto& o = oscs[(size_t) i];
            const auto name = "Oscillator " + juce::String (i + 1);
            part (o.on, name, SynthPatch::osc1 + i);
            tableMenu (o.table, name + " waves", i);
            setUpButton (view, o.last, "The waves before these", [this, i] { stepTable (i, -1); });
            setUpButton (view, o.next, "The waves after these", [this, i] { stepTable (i, 1); });
            o.last.setTitle (name + " previous waves");
            o.next.setTitle (name + " next waves");
            select (o.warp, name + " warp", warpChoices, [i] (SynthPatch& p) -> int& { return p.warp[(size_t) i]; });
            select (o.route, name + " goes to", routeChoices, [i] (SynthPatch& p) -> int& { return p.route[(size_t) i]; });
            o.picture = std::make_unique<WavePicture> (face, i);
            view.addAndMakeVisible (*o.picture);
            for (int k = 0; k < param::perOsc; ++k)
                knob (o.knobs, param::osc (i, k));
        }
        part (subOn, "Sub", SynthPatch::sub);
        select (subShape, "Sub shape", subChoices, [] (SynthPatch& p) -> int& { return p.subShape; });
        knob (subKnobs, param::sub);
        knob (subKnobs, param::sub + 1);
        part (noiseOn, "Noise", SynthPatch::noise);
        select (noiseType, "Noise type", noiseChoices, [] (SynthPatch& p) -> int& { return p.noiseType; });
        knob (noiseKnobs, param::noise);
        knob (noiseKnobs, param::noise + 1);

        part (filterOn, "Filter", SynthPatch::filter1);
        filterOn.onClick = [this] { face.onEdit ([on = filterOn.getToggleState(), i = (size_t) (SynthPatch::filter1 + filterTab)] (SynthPatch& p) { p.on[i] = on; }); };
        select (filterType, "Filter type", filterChoices, [this] (SynthPatch& p) -> int& { return p.filter[(size_t) filterTab]; });
        filterType.onChange = [this]
        {
            if (const auto type = filterType.getSelectedId() - 1; type >= 0)
                face.onEdit ([type, f = filterTab] (SynthPatch& p)
                {
                    // A comb starts out in tune with the notes, and leaves the cutoff as it was found for the next type
                    const auto was = std::exchange (p.filter[(size_t) f], type);
                    if (isTunedComb (type) && ! isTunedComb (was))
                    {
                        p.values[(size_t) param::filter (f, param::cutoff)] = combTuned;
                        p.values[(size_t) param::filter (f, param::follow)] = 1.0f;
                        p.values[(size_t) param::filter (f, param::reso)] = juce::jmax (0.6f, p.values[(size_t) param::filter (f, param::reso)]);
                    }
                });
        };
        for (int i = 0; i < param::numFilters; ++i)
            tabs (filterTabs, juce::String (i + 1), "Filter " + juce::String (i + 1), [this, i] { filterTab = i; showTabs(); });
        for (int k = 0; k < param::perFilter; ++k)
            knob (filterKnobs, param::filter (0, k));
        view.addAndMakeVisible (filterPicture);

        for (int i = 0; i < param::numEnvs; ++i)
            tabs (envTabs, juce::String (i + 1), i == 0 ? "Envelope 1, which shapes the volume" : "Envelope " + juce::String (i + 1), [this, i] { envTab = i; showTabs(); });
        for (int k = 0; k < param::perEnv; ++k)
            knob (envKnobs, param::env (0, k));
        view.addAndMakeVisible (envPicture);

        for (int i = 0; i < param::numLfos; ++i)
            tabs (lfoTabs, juce::String (i + 1), "LFO " + juce::String (i + 1), [this, i] { lfoTab = i; showTabs(); });
        for (int k = 0; k < param::perLfo; ++k)
            knob (lfoKnobs, param::lfo (0, k));
        view.addAndMakeVisible (lfoPicture);
        const std::pair<const char*, LfoShape> shapes[] { { "Sine", shapeOf ({ { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } }, true) },
                                                          { "Triangle", shapeOf ({ { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } }, false) },
                                                          { "Saw", shapeOf ({ { 0.0f, 1.0f }, { 1.0f, 0.0f } }, false) },
                                                          { "Square", shapeOf ({ { 0.0f, 1.0f }, { 0.5f, 1.0f }, { 0.5f, 0.0f }, { 1.0f, 0.0f } }, false) } };
        for (const auto& [name, shape] : shapes)
        {
            auto* b = shapeButtons.add (new ShapeButton (name, shape));
            b->onClick = [this, s = shape] { editLfo ([=] (LfoShape& l) { l.points = s.points; l.smooth = s.smooth; }); };
            view.addAndMakeVisible (b);
        }
        button (smooth, "Round off the corners", [this] { editLfo ([] (LfoShape& l) { l.smooth = ! l.smooth; }); });
        button (trigger, {}, [this] { editLfo ([] (LfoShape& l) { l.perNote = true; }); });
        button (freely, {}, [this] { editLfo ([] (LfoShape& l) { l.perNote = false; }); });
        trigger.setTitle ("LFO trigger");
        freely.setTitle ("LFO free");
        trigger.setConnectedEdges (juce::Button::ConnectedOnRight);
        freely.setConnectedEdges (juce::Button::ConnectedOnLeft);

        for (int i = 0; i < param::numMacros; ++i)
        {
            knob (macroKnobs, param::macros + i);
            links.push_back (std::make_unique<LinkButton> (face, source::macros + i, ""));
        }
        links.push_back (std::make_unique<LinkButton> (face, source::envs, "Env 1"));
        links.push_back (std::make_unique<LinkButton> (face, source::lfos, "LFO 1"));
        links.push_back (std::make_unique<LinkButton> (face, source::velocity, "Velocity"));
        links.push_back (std::make_unique<LinkButton> (face, source::wheel, "Wheel"));
        for (auto& l : links)
        {
            l->onDrag = [this] (juce::Point<int> p) { view.drag (p); };
            l->onDrop = [this] (juce::Point<int> p) { view.drop (p); };
            view.addAndMakeVisible (*l);
        }

        scroller.setViewedComponent (&list, false);
        scroller.setScrollBarsShown (true, false);
        scroller.setScrollBarThickness (8);
        view.addAndMakeVisible (scroller);

        button (chords, "Every note gets its own voice, up to 16", [this] { face.onEdit ([] (SynthPatch& p) { p.mono = false; }); });
        button (oneNote, "Each note takes over from the last. Overlap them to slide.", [this] { face.onEdit ([] (SynthPatch& p) { p.mono = true; }); });
        theme::setKind ({ &smooth, &trigger, &freely, &chords, &oneNote }, theme::Key::toggle);
        knob (playKnobs, param::glide);
        knob (playKnobs, param::volume);

        wheel.onValueChange = [this] { face.set (param::wheel, (float) wheel.getValue()); };
        view.addAndMakeVisible (wheel);
        keys.onKey = [this] (int pitch, int volume) { view.onKey (pitch, volume); };
        keys.onUp = [this] { view.onKeysUp(); };
        view.addAndMakeVisible (keys);
    }

    void button (juce::TextButton& b, const juce::String& tip, std::function<void()> click)
    {
        setUpButton (view, b, tip, std::move (click));
    }

    void tabs (juce::OwnedArray<juce::TextButton>& row, const juce::String& text, const juce::String& title, std::function<void()> click)
    {
        auto* b = row.add (new juce::TextButton (text));
        setUpButton (view, *b, title, std::move (click));
        theme::setKind ({ b }, theme::Key::toggle);
        b->setTitle (title);
    }

    void part (juce::ToggleButton& b, const juce::String& title, int index)
    {
        b.setTitle (title + " on");
        b.setTooltip (title + " on or off");
        b.setWantsKeyboardFocus (false);
        b.onClick = [this, &b, index] { face.onEdit ([on = b.getToggleState(), index] (SynthPatch& p) { p.on[(size_t) index] = on; }); };
        view.addAndMakeVisible (b);
    }

    // The built-in waves, then a menu for each pack of yours
    static constexpr int firstOwn = 1000, addTables = 100000, showFolder = 100001;

    void tableMenu (juce::ComboBox& box, const juce::String& title, int osc)
    {
        box.setTitle (title);
        box.setTooltip (title);
        box.setWantsKeyboardFocus (false);
        box.onChange = [this, &box, osc]
        {
            const auto id = box.getSelectedId();
            if (id >= addTables)
            {
                showTables();                          // back to what it was
                (id == addTables ? view.onAddTables : view.onShowTables)();
            }
            else if (id > 0)
                setTable (osc, id >= firstOwn ? (int) waveChoices.size() + id - firstOwn : id - 1);
        };
        view.addAndMakeVisible (box);
    }

    void findTables()
    {
        ownTables = TableStore::get().findNames();
        for (auto& o : oscs)
        {
            auto& menu = *o.table.getRootMenu();
            menu.clear();
            for (size_t i = 0; i < waveChoices.size(); ++i)
                menu.addItem ((int) i + 1, waveChoices[i].name);

            std::vector<std::pair<juce::String, juce::PopupMenu>> packs;
            for (int i = 0; i < ownTables.size(); ++i)
            {
                const auto pack = ownTables[i].contains ("/") ? ownTables[i].upToLastOccurrenceOf ("/", false, false) : juce::String ("My tables");
                if (packs.empty() || packs.back().first != pack)
                    packs.push_back ({ pack, {} });
                packs.back().second.addItem (firstOwn + i, ownTables[i].fromLastOccurrenceOf ("/", false, false));
            }
            if (! packs.empty())
                menu.addSeparator();
            for (const auto& [pack, items] : packs)
                menu.addSubMenu (pack, items);
            menu.addSeparator();
            menu.addItem (addTables, "Add your own...");
            if (! packs.empty())
                menu.addItem (showFolder, "Show your waves in Explorer");
        }
        showTables();
    }

    void showTables()
    {
        for (size_t i = 0; i < oscs.size(); ++i)
        {
            auto& box = oscs[i].table;
            const auto& own = face.patch.ownTable[i];
            const auto place = ownTables.indexOf (own);
            if (own.isEmpty() || place >= 0)
                box.setSelectedId (own.isEmpty() ? face.patch.table[i] + 1 : firstOwn + place, juce::dontSendNotification);
            else
                box.setText ("Missing: " + own.fromLastOccurrenceOf ("/", false, false), juce::dontSendNotification);
        }
    }

    // Counting the built-in waves first, then yours
    void setTable (int osc, int index)
    {
        const auto builtIn = (int) waveChoices.size();
        const auto own = index >= builtIn ? ownTables[index - builtIn] : juce::String();
        const auto table = own.isEmpty() ? nullptr : TableStore::get().load (own);
        const auto isSound = table != nullptr && table->isFromSound();
        face.onEdit ([=] (SynthPatch& p)
        {
            p.ownTable[(size_t) osc] = own;
            p.table[(size_t) osc] = own.isEmpty() ? index : 0;
            if (isSound)
                p.warp[(size_t) osc] = Warp::grain;
        });
    }

    void stepTable (int osc, int by)
    {
        const auto builtIn = (int) waveChoices.size(), count = builtIn + ownTables.size();
        const auto& own = face.patch.ownTable[(size_t) osc];
        const auto now = own.isEmpty() ? face.patch.table[(size_t) osc] : builtIn + juce::jmax (0, ownTables.indexOf (own));
        setTable (osc, (now + by + count) % count);
    }

    template <size_t n, typename Get>
    void select (juce::ComboBox& box, const juce::String& title, const std::array<Choice, n>& choices, Get get)
    {
        for (size_t i = 0; i < n; ++i)
            box.addItem (choices[i].name, (int) i + 1);
        box.setTitle (title);
        box.setTooltip (title);
        box.setWantsKeyboardFocus (false);
        box.onChange = [this, &box, get] { if (const auto id = box.getSelectedId(); id > 0) face.onEdit ([=] (SynthPatch& p) { get (p) = id - 1; }); };
        selects.push_back ([this, &box, get] { box.setSelectedId (get (face.patch) + 1, juce::dontSendNotification); });
        view.addAndMakeVisible (box);
    }

    void knob (std::vector<SynthKnob*>& row, int index)
    {
        row.push_back (knobs.add (new SynthKnob (face, index)));
        view.addAndMakeVisible (row.back());
    }

    void editLfo (std::function<void (LfoShape&)> change)
    {
        face.onEdit ([i = (size_t) lfoTab, change = std::move (change)] (SynthPatch& p) { change (p.lfos[i]); });
    }

    void showTabs()
    {
        const auto light = [] (auto& row, int on) { for (int i = 0; i < row.size(); ++i) row[i]->setToggleState (i == on, juce::dontSendNotification); };
        light (filterTabs, filterTab);
        light (envTabs, envTab);
        light (lfoTabs, lfoTab);
        const auto point = [] (auto& row, int first) { for (size_t i = 0; i < row.size(); ++i) row[i]->setParam (first + (int) i); };
        point (filterKnobs, param::filter (filterTab, 0));
        point (envKnobs, param::env (envTab, 0));
        point (lfoKnobs, param::lfo (lfoTab, 0));
        filterPicture.setFilter (filterTab);
        envPicture.setEnvelope (envTab);
        lfoPicture.setLfo (lfoTab);
        links[param::numMacros]->setSource (source::envs + envTab, "Env " + juce::String (envTab + 1));
        links[param::numMacros + 1]->setSource (source::lfos + lfoTab, "LFO " + juce::String (lfoTab + 1));

        const auto& p = face.patch;
        const auto& lfo = p.lfos[(size_t) lfoTab];
        smooth.setToggleState (lfo.smooth, juce::dontSendNotification);
        trigger.setToggleState (lfo.perNote, juce::dontSendNotification);
        freely.setToggleState (! lfo.perNote, juce::dontSendNotification);
        filterOn.setToggleState (p.on[(size_t) (SynthPatch::filter1 + filterTab)], juce::dontSendNotification);
        // The first kind of comb is only offered where it's already used
        if (const auto wanted = p.filter[(size_t) filterTab] == FilterType::comb; wanted != (filterType.indexOfItemId (FilterType::comb + 1) >= 0))
        {
            filterType.clear (juce::dontSendNotification);
            for (int i = 0; i < (int) filterChoices.size(); ++i)
                if (i != FilterType::comb || wanted)
                    filterType.addItem (filterChoices[(size_t) i].name, i + 1);
        }
        for (const auto& select : selects)
            select();
        showTables();

        // Parts that are off fade back, but can still be set up
        const auto fade = [] (bool on, auto&&... all) { (all.setAlpha (on ? 1.0f : 0.4f), ...); };
        const auto fadeAll = [&] (bool on, auto& row) { for (auto* k : row) fade (on, *k); };
        for (size_t i = 0; i < oscs.size(); ++i)
        {
            auto& o = oscs[i];
            const auto on = p.on[SynthPatch::osc1 + i];
            o.on.setToggleState (on, juce::dontSendNotification);

            // A graintable has two knobs of its own, in place of the warp's and the width
            const auto n = (int) i;
            const auto isGrain = p.warp[i] == Warp::grain;
            const std::array wanted = isGrain ? std::array { param::osc (n, param::pos), param::grainMotion (n), param::grainShift (n), param::osc (n, param::unison), param::osc (n, param::detune), param::osc (n, param::pitch), param::osc (n, param::level) }
                                              : std::array { param::osc (n, 0), param::osc (n, 1), param::osc (n, 2), param::osc (n, 3), param::osc (n, 4), param::osc (n, 5), param::osc (n, 6) };
            for (size_t k = 0; k < o.knobs.size(); ++k)
                if (o.knobs[k]->getParam() != wanted[k])
                    o.knobs[k]->setParam (wanted[k]);
                else if (k == 0)
                    o.knobs[k]->refresh();
            fade (on, o.table, o.last, o.next, o.warp, o.route, *o.picture);
            fadeAll (on, o.knobs);
        }
        subOn.setToggleState (p.on[SynthPatch::sub], juce::dontSendNotification);
        noiseOn.setToggleState (p.on[SynthPatch::noise], juce::dontSendNotification);
        fadeAll (p.on[SynthPatch::sub], subKnobs);
        fadeAll (p.on[SynthPatch::noise], noiseKnobs);
        fade (filterOn.getToggleState(), filterPicture);
        fadeAll (filterOn.getToggleState(), filterKnobs);
        view.repaint();
    }

    void layOut (juce::Rectangle<int> area)
    {
        // Along the bottom of the window there's only room for small pictures, and choices go up beside the titles
        const auto small = area.getHeight() < 560;
        const auto gap = small ? 8 : 12;
        area.reduce (8, 6);
        panels.clear();
        const auto panel = [this] (juce::Rectangle<int> r) -> Panel& { panels.push_back ({ r, {} }); return panels.back(); };
        const auto take = [] (juce::Rectangle<int>& row, juce::Component& c, int width, int space = 6) { c.setBounds (row.removeFromLeft (width)); row.removeFromLeft (space); };
        const auto width = [] (const juce::TextButton& b) { return getButtonWidth (b.getButtonText()); };
        const auto spread = [] (juce::Rectangle<int> row, const std::vector<SynthKnob*>& all)
        {
            for (size_t i = 0; i < all.size(); ++i)
            {
                const auto free = row.getWidth() - SynthKnob::width * (int) all.size();
                const auto x = all.size() == 2 ? free / 4 + (int) i * (SynthKnob::width + free / 2) : (int) i * SynthKnob::width + (all.size() > 1 ? (int) i * free / ((int) all.size() - 1) : 0);
                all[i]->setBounds (row.getX() + x, row.getY(), SynthKnob::width, SynthKnob::height);
            }
        };

        auto side = area.removeFromRight (256);
        area.removeFromRight (gap);
        auto bottom = area.removeFromBottom (small ? 52 : 82);
        area.removeFromBottom (gap);

        // A sheet: its ruled title row, and whatever goes below
        const auto header = [small] (juce::Rectangle<int>& inside) { auto r = inside.removeFromTop (28); inside.removeFromTop (small ? 8 : 12); return r; };
        const auto choicesRow = small ? 0 : 36;
        const auto pictures = (area.getHeight() - gap - 260 - choicesRow) / 2;
        auto row = area.removeFromTop (130 + choicesRow + pictures);
        area.removeFromTop (gap);

        auto extras = row.removeFromRight (small ? 232 : 200);
        row.removeFromRight (gap);
        for (size_t i = 0; i < oscs.size(); ++i)
        {
            auto& o = oscs[i];
            auto r = i == 0 ? row.removeFromLeft ((row.getWidth() - gap) / 2) : row;
            row.removeFromLeft (gap);
            auto& p = panel (r);
            r = r.reduced (small ? 10 : 16, 8);
            auto head = header (r);
            take (head, o.on, 28);
            if (small)
            {
                // The arrows keep their size, and the lists share what's left
                const auto lists = juce::jmin (282, head.getWidth() - 56);
                o.route.setBounds (head.removeFromRight (lists * 32 / 100).reduced (0, 1));
                o.warp.setBounds (head.removeFromRight (lists * 31 / 100).reduced (3, 1));
                o.next.setBounds (head.removeFromRight (28).reduced (1, 1));
                o.table.setBounds (head.removeFromRight (lists - lists * 32 / 100 - lists * 31 / 100).reduced (2, 1));
                o.last.setBounds (head.removeFromRight (28).reduced (1, 1));
                p.headings.push_back ({ "Osc " + juce::String (i + 1), head });
                spread (r.removeFromBottom (SynthKnob::height), o.knobs);
                r.removeFromBottom (6);
                o.picture->setBounds (r);
                continue;
            }
            o.next.setBounds (head.removeFromRight (28).reduced (0, 1));
            o.table.setBounds (head.removeFromRight (156).reduced (4, 1));
            o.last.setBounds (head.removeFromRight (28).reduced (0, 1));
            p.headings.push_back ({ "Oscillator " + juce::String (i + 1), head });
            spread (r.removeFromBottom (SynthKnob::height), o.knobs);
            r.removeFromBottom (6);
            auto choices = r.removeFromBottom (28);
            p.headings.push_back ({ "Warp", choices.removeFromLeft (44), Size::label });
            o.warp.setBounds (choices.removeFromLeft (100));
            o.route.setBounds (choices.removeFromRight (116));
            p.headings.push_back ({ "Goes to", choices.removeFromRight (60), Size::label });
            r.removeFromBottom (8);
            o.picture->setBounds (r);
        }
        {
            auto& p = panel (extras);
            extras = extras.reduced (16, 8);
            auto upper = extras.removeFromTop (extras.getHeight() / 2);
            if (small)          // each one's knobs go beside its name
                upper.removeFromBottom (4);
            for (auto [r, on, choice, knobRow, name] : { std::tuple (upper, &subOn, &subShape, &subKnobs, "Sub"), std::tuple (extras, &noiseOn, &noiseType, &noiseKnobs, "Noise") })
            {
                if (small)
                {
                    r = r.withSizeKeepingCentre (r.getWidth(), SynthKnob::height);
                    spread (r.removeFromRight (2 * SynthKnob::width), *knobRow);
                    r.removeFromRight (6);
                    auto head = r.removeFromTop (30);
                    take (head, *on, 28);
                    p.headings.push_back ({ name, head, Size::label });
                    choice->setBounds (r.removeFromTop (32).withTrimmedTop (4));
                    continue;
                }
                auto head = r.removeFromTop (30);
                r.removeFromTop (juce::jmin (12, r.getHeight() - SynthKnob::height));
                take (head, *on, 28);
                choice->setBounds (head.removeFromRight (86).reduced (0, 1));
                p.headings.push_back ({ name, head });
                spread (r.removeFromTop (SynthKnob::height), *knobRow);
            }
        }

        const auto third = (area.getWidth() - 2 * gap) / 3;
        {
            auto r = area.removeFromLeft (third);
            area.removeFromLeft (gap);
            auto& p = panel (r);
            r = r.reduced (16, 8);
            auto head = header (r);
            take (head, filterOn, 28);
            filterType.setBounds (head.removeFromRight (112).reduced (0, 1));
            head.removeFromRight (6);
            for (int i = filterTabs.size(); --i >= 0;)
                filterTabs[i]->setBounds (head.removeFromRight (32).reduced (2, 1));
            p.headings.push_back ({ "Filter", head });
            spread (r.removeFromBottom (SynthKnob::height), filterKnobs);
            r.removeFromBottom (6);
            filterPicture.setBounds (r);
        }
        {
            auto r = area.removeFromLeft (third);
            area.removeFromLeft (gap);
            auto& p = panel (r);
            r = r.reduced (16, 8);
            auto head = header (r);
            links[param::numMacros]->setBounds (head.removeFromRight (88).reduced (0, 1));
            head.removeFromRight (6);
            for (int i = envTabs.size(); --i >= 0;)
                envTabs[i]->setBounds (head.removeFromRight (32).reduced (2, 1));
            p.headings.push_back ({ "Envelope", head });
            spread (r.removeFromBottom (SynthKnob::height), envKnobs);
            r.removeFromBottom (6);
            envPicture.setBounds (r);
        }
        {
            auto r = area;
            auto& p = panel (r);
            r = r.reduced (16, 8);
            auto head = header (r);
            links[param::numMacros + 1]->setBounds (head.removeFromRight (88).reduced (0, 1));
            head.removeFromRight (6);
            for (int i = lfoTabs.size(); --i >= 0;)
                lfoTabs[i]->setBounds (head.removeFromRight (32).reduced (2, 1));
            p.headings.push_back ({ "LFO", head });
            auto low = r.removeFromBottom (SynthKnob::height);
            auto buttons = low.removeFromRight (178).reduced (0, 2);
            spread (low, lfoKnobs);
            auto shapesRow = buttons.removeFromTop (30);
            for (int i = 0; i < shapeButtons.size(); ++i)
                shapeButtons[i]->setBounds (shapesRow.getX() + i * 45, shapesRow.getY(), 42, 30);
            buttons.removeFromTop (5);
            trigger.setBounds (buttons.removeFromLeft (61).withHeight (30));
            buttons.removeFromLeft (2);
            freely.setBounds (buttons.removeFromLeft (45).withHeight (30));
            smooth.setBounds (buttons.removeFromRight (64).withHeight (30));
            r.removeFromBottom (6);
            lfoPicture.setBounds (r);
        }

        panel (bottom);
        effects.setBounds (view.getLocalBounds().withBottom (bottom.getY() - 2));
        corner.setBounds (view.getLocalBounds().withTop (bottom.getY() - 2).withLeft (bottom.getRight() + 1));
        bottom = bottom.reduced (small ? 10 : 16, small ? 3 : 7);
        auto buttons = bottom.removeFromLeft (104);
        links[param::numMacros + 2]->setBounds (buttons.removeFromTop (buttons.getHeight() / 2 - 2));
        links[param::numMacros + 3]->setBounds (buttons.withTrimmedTop (4));
        bottom.removeFromLeft (10);
        wheel.setBounds (bottom.removeFromLeft (24));
        bottom.removeFromLeft (12);
        keys.setBounds (bottom);

        // What moves the sound
        auto& movers = panel (side);
        side = side.reduced (18, 8);
        movers.headings.push_back ({ "Macros", header (side) });
        spread (side.removeFromTop (SynthKnob::height), macroKnobs);
        side.removeFromTop (4);
        for (int i = 0; i < param::numMacros; ++i)
            links[(size_t) i]->setBounds (macroKnobs[(size_t) i]->getBounds().withY (side.getY()).withHeight (26).reduced (3, 0));
        side.removeFromTop (small ? 30 : 34);
        movers.headings.push_back ({ "Matrix", header (side) });
        auto playing = side.removeFromBottom (SynthKnob::height);
        auto ways = playing.removeFromLeft (88);
        chords.setBounds (ways.removeFromTop (32));
        oneNote.setBounds (ways.withTrimmedTop (4).withHeight (32));
        spread (playing, playKnobs);
        side.removeFromBottom (small ? 8 : 12);
        movers.headings.push_back ({ "Playing", side.removeFromBottom (28) });
        side.removeFromBottom (6);
        scroller.setBounds (side.withTrimmedRight (-8));
        list.setSize (side.getWidth() - 2, list.getHeight());
    }

    SynthView& view;
    SynthFace& face;
    std::vector<Panel> panels;
    std::vector<std::function<void()>> selects;
    juce::OwnedArray<SynthKnob> knobs;

    juce::Component bar;
    juce::OwnedArray<juce::TextButton> filterTabs, envTabs, lfoTabs;
    juce::TextButton previous { "<" }, patchButton, next { ">" }, save { "Save as new" }, effectsButton { "Effects" };
    SynthEffects effects;
    struct Corner final : juce::Component { void paint (juce::Graphics& g) override { g.fillAll (theme::plate); } } corner;     // hides what's beside the keys while they show

    struct Osc
    {
        juce::ToggleButton on;
        juce::ComboBox table, warp, route;
        juce::TextButton last { "<" }, next { ">" };
        std::unique_ptr<WavePicture> picture;
        std::vector<SynthKnob*> knobs;
    };
    std::array<Osc, param::numOscs> oscs;
    juce::StringArray ownTables;                         // their names, in the menus' order
    juce::ToggleButton subOn, noiseOn, filterOn;
    juce::ComboBox subShape, noiseType, filterType;
    std::vector<SynthKnob*> subKnobs, noiseKnobs, filterKnobs, envKnobs, lfoKnobs, macroKnobs, playKnobs;
    int filterTab = 0, envTab = 1, lfoTab = 0;
    FilterPicture filterPicture { face };
    EnvelopePicture envPicture { face };
    LfoPicture lfoPicture { face };
    juce::OwnedArray<ShapeButton> shapeButtons;
    juce::TextButton smooth { "Smooth" }, trigger { "Trigger" }, freely { "Free" }, chords { "Chords" }, oneNote { "One note" };
    std::vector<std::unique_ptr<LinkButton>> links;      // the macros, then the envelope, LFO, velocity and wheel
    LinkList list;
    juce::Viewport scroller;
    Wheel wheel;
    Keyboard keys;
};

//==============================================================================
SynthView::SynthView() : onEdit (face.onEdit)
{
    parts = std::make_unique<Parts> (*this);
    face.onArm = [this] { repaint(); };
    parts->findTables();
    face.onAutomate = [this] (int p) { onAutomate ({ Target::What::synth, synth, 0, p }); };
    refresh();
}

SynthView::~SynthView() = default;

void SynthView::refreshTables()    { parts->findTables(); refresh(); }

void SynthView::setTypedKeys (const juce::String& keys, int lowest)
{
    parts->keys.typedKeys = keys;
    parts->keys.typedFrom = lowest;
    parts->keys.repaint();
}

juce::Component& SynthView::getPatchBar()    { return parts->bar; }

void SynthView::setSynth (const SynthPatch& p, int index)
{
    const auto isSame = std::exchange (synth, index) == index;
    if (! isSame)
        face.armed = -1;
    const auto old = std::exchange (face.patch, p);
    if (! face.sounding)
        face.live = p.values;
    else if (isSame)                              // so a turned knob shows at once, not when the sound next says where it is
        for (size_t i = 0; i < face.live.size(); ++i)
            if (p.values[i] != old.values[i])
                face.live[i] = juce::jlimit (0.0f, 1.0f, face.live[i] + p.values[i] - old.values[i]);
    if (! isSame || ! refreshMoved (old))
        refresh();
}

// After knobs, links' amounts or an LFO's points have moved, only those are drawn again. False if anything else has changed, or nothing has.
bool SynthView::refreshMoved (const SynthPatch& old)
{
    const auto& now = face.patch;
    auto same = old;
    same.values = now.values;
    same.effects = now.effects;
    same.effectsOn = now.effectsOn;
    if (same.links.size() == now.links.size())
        for (size_t i = 0; i < same.links.size(); ++i)
            same.links[i].amount = now.links[i].amount;
    for (size_t i = 0; i < same.lfos.size(); ++i)
        same.lfos[i].points = now.lfos[i].points;
    if (same != now || old == now)
        return false;

    auto& p = *parts;
    if (old.effects != now.effects || old.effectsOn != now.effectsOn)
        p.effects.show (now);
    std::array<bool, param::count> moved {};
    for (size_t i = 0; i < moved.size(); ++i)
        moved[i] = old.values[i] != now.values[i];
    for (size_t i = 0; i < p.oscs.size(); ++i)
        if (moved[(size_t) param::osc ((int) i, param::pos)] || moved[(size_t) param::osc ((int) i, param::warp)])
            p.oscs[i].picture->refresh();
    if (moved[(size_t) param::filter (p.filterTab, param::cutoff)] || moved[(size_t) param::filter (p.filterTab, param::reso)])
        p.filterPicture.setFilter (p.filterTab);
    for (int i = 0; i < param::perEnv; ++i)
        if (moved[(size_t) param::env (p.envTab, i)])
            p.envPicture.setEnvelope (p.envTab);
    if (old.lfos != now.lfos)
        p.lfoPicture.setLfo (p.lfoTab);
    if (moved[param::wheel])
        p.wheel.setValue (now.values[param::wheel], juce::dontSendNotification);
    if (old.links != now.links)
    {
        for (size_t i = 0; i < now.links.size(); ++i)
            if (old.links[i] != now.links[i])
                moved[(size_t) now.links[i].target] = true;
        p.list.refresh();
    }
    for (auto* k : p.knobs)
        if (moved[(size_t) k->getParam()])
            k->refresh();
    return true;
}

void SynthView::refresh()
{
    auto& p = *parts;
    p.patchButton.setButtonText (face.patch.name);
    p.effects.show (face.patch);
    for (auto* k : p.knobs)
        k->refresh();
    for (auto& o : p.oscs)
        o.picture->refresh();
    for (int i = 0; i < param::numMacros; ++i)
        p.links[(size_t) i]->setSource (source::macros + i, "");
    p.chords.setToggleState (! face.patch.mono, juce::dontSendNotification);
    p.oneNote.setToggleState (face.patch.mono, juce::dontSendNotification);
    p.wheel.setValue (face.patch.values[param::wheel], juce::dontSendNotification);
    p.list.refresh();
    p.showTabs();
}

void SynthView::setSong (double bpm, int key)    { parts->effects.setSong (bpm, key); }

void SynthView::showEffects (bool shown)
{
    auto& p = *parts;
    p.effects.setVisible (shown);
    p.effects.toFront (false);
    p.corner.setVisible (shown);
    p.corner.toFront (false);
    p.effectsButton.setToggleState (shown, juce::dontSendNotification);
    if (shown)
        face.arm (-1);
}

void SynthView::update (const SynthScope& scope)
{
    face.read (scope);
    auto& p = *parts;
    if (p.effects.isVisible())                    // which covers the rest
        p.effects.update();
    else
    {
        for (auto* k : p.knobs)
            k->animate();
        for (auto& o : p.oscs)
            o.picture->animate();
        p.filterPicture.animate();
        p.envPicture.animate();
        p.lfoPicture.animate();
    }

    const std::array<std::uint64_t, 2> held { scope.held[0].load(), scope.held[1].load() };
    if (held != p.keys.held)
    {
        p.keys.held = held;
        p.keys.repaint();
    }
}

bool SynthView::handleKey (const juce::KeyPress& key)
{
    if (key != juce::KeyPress (juce::KeyPress::escapeKey) || face.armed < 0)
        return false;
    face.arm (-1);
    return true;
}

void SynthView::drag (juce::Point<int> screen)
{
    tag = getLocalPoint (nullptr, screen);
    repaint();
}

void SynthView::drop (juce::Point<int> screen)
{
    tag.reset();
    if (auto* knob = dynamic_cast<SynthKnob*> (getComponentAt (getLocalPoint (nullptr, screen))))
        face.link (knob->getParam());
    else
        face.arm (-1);
}

void SynthView::resized()    { parts->layOut (getLocalBounds()); }

void SynthView::paint (juce::Graphics& g)
{
    for (const auto& p : parts->panels)
    {
        if (! g.clipRegionIntersects (p.area))             // a knob being turned only needs its own
            continue;
        theme::drawPanel (g, p.area.toFloat());
        if (theme::isMachine())
            for (const auto x : { p.area.getX() + 8, p.area.getRight() - 8 })
                for (const auto y : { p.area.getY() + 8, p.area.getBottom() - 8 })
                    theme::drawScrew (g, juce::Point<int> (x, y).toFloat());
        for (const auto& [text, area, size] : p.headings)
        {
            g.setColour (size == Parts::Size::label ? theme::mid : theme::ink);
            g.setFont (theme::heading (size == Parts::Size::label ? 15.0f : 20.0f));
            g.drawText (text, area, juce::Justification::centredLeft, false);
        }
    }

    const auto count = (int) face.patch.links.size();
    const auto& movers = parts->panels.back();
    if (! g.clipRegionIntersects (movers.area))
        return;
    g.setFont (theme::typed (14.0f));
    g.setColour (theme::mid);
    g.drawText (juce::String (count), movers.headings[1].area, juce::Justification::centredRight, false);
}

void SynthView::paintOverChildren (juce::Graphics& g)
{
    if (face.armed < 0)
        return;

    // Beside the mouse while it's dragged. After a click, over the keyboard, as only knobs matter until then.
    const auto text = face.patch.sourceName (face.armed);
    const juce::Rectangle<int> size (getButtonWidth (text), 28);
    const auto box = tag ? size.withPosition (*tag + juce::Point (14, 10)).constrainedWithin (getLocalBounds()) : size.withCentre (parts->keys.getBounds().getCentre());
    g.setColour (theme::drawKey (g, theme::Key::action, box.toFloat(), true, false));
    g.setFont (theme::heading (17.0f));
    g.drawText (text, box, juce::Justification::centred, false);
}

} // namespace deadbeat
