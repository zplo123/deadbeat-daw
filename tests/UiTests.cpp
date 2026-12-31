// Clicks, drags and types in the real window, off screen, then checks what a save would write.
// With --pictures "folder" it also saves a picture of every screen.
#include "engine/DrumPatterns.h"
#include "ui/MainComponent.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

extern "C" __declspec (dllimport) long __stdcall DwmGetWindowAttribute (void* window, unsigned long attribute, void* value, unsigned long size);

using namespace deadbeat;

static juce::File pictures;

struct Window
{
    juce::TemporaryFile settingsFile { ".settings" }, projectFile { ".deadbeat" };
    juce::PropertiesFile settings { settingsFile.getFile(), {} };
    juce::File patches = juce::File::createTempFile ("patches"), tables = juce::File::createTempFile ("tables"), chains = juce::File::createTempFile ("chains");
    std::unique_ptr<MainComponent> main;
    juce::StringArray pages;                                // the web pages it asked for

    explicit Window (const Project& project, const juce::File& samples = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("deadbeat-no-samples"))
    {
        settings.setValue ("sampleFolder", samples.getFullPathName());
        settings.setValue ("patchFolder", patches.getFullPathName());
        settings.setValue ("wavetableFolder", tables.getFullPathName());
        settings.setValue ("mixerPresetFolder", chains.getFullPathName());
        main = std::make_unique<MainComponent> (settings, false);
        main->onTitleChange = [] (const juce::String&) {};
        main->onWebPage = [this] (const juce::URL& page) { pages.add (page.toString (true)); };     // and never a real browser
        project.save (projectFile.getFile());
        main->openFile (projectFile.getFile());
        wait();
    }

    ~Window()
    {
        key ('s', juce::ModifierKeys::commandModifier);   // so it never asks about unsaved changes
        main = nullptr;
        tables.deleteRecursively();
        chains.deleteRecursively();
        patches.deleteRecursively();                        // a folder made just for this window
    }

    static void wait (int ms = 60)    { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    void key (int key, int modifiers = 0)
    {
        main->keyPressed (juce::KeyPress (key, modifiers, 0));
        wait();
    }

    Project saved()
    {
        key ('s', juce::ModifierKeys::commandModifier);
        Project p;
        Project::load (projectFile.getFile(), p);
        return p;
    }

    template <typename Match>
    static juce::Component* find (juce::Component& in, Match&& match)
    {
        for (auto* child : in.getChildren())
            if (child->isVisible())
            {
                if (match (*child))
                    return child;
                if (auto* found = find (*child, match))
                    return found;
            }
        return nullptr;
    }

    template <typename Type>
    static Type& findAs (juce::Component& in)    { return dynamic_cast<Type&> (*find (in, [] (juce::Component& c) { return dynamic_cast<Type*> (&c) != nullptr; })); }

    juce::Component& titled (const juce::String& title)
    {
        auto* found = find (*main, [&] (juce::Component& c) { return c.getTitle() == title; });
        if (found == nullptr)
            throw std::runtime_error (("Nothing called " + title).toStdString());
        return *found;
    }

    juce::Button& button (const juce::String& text)
    {
        auto* found = find (*main, [&] (juce::Component& c) { auto* b = dynamic_cast<juce::Button*> (&c); return b != nullptr && b->getButtonText() == text; });
        if (found == nullptr)
            throw std::runtime_error (("No button " + text).toStdString());
        return dynamic_cast<juce::Button&> (*found);
    }

    void click (const juce::String& text)
    {
        if (button (text).isEnabled())
            button (text).onClick();
        wait();
    }

    // Presses, moves in a few steps and lets go. Everything between is one press, as with a real mouse.
    void drag (juce::Component& c, juce::Point<float> from, juce::Point<float> to, int modifiers = juce::ModifierKeys::leftButtonModifier, int clicks = 1)
    {
        juce::ModifierKeys::currentModifiers = juce::ModifierKeys (modifiers);
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&] (juce::Point<float> at, bool moved)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, modifiers, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, moved);
        };
        c.mouseDown (event (from, false));
        if (from != to)
            for (int i = 1; i <= 5; ++i)
                c.mouseDrag (event (from + (to - from) * ((float) i / 5.0f), true));
        juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
        c.mouseUp (event (to, from != to));
        if (clicks == 2)
            c.mouseDoubleClick (event (to, false));
        wait();
    }

    // Puts an effect on the chosen mixer track
    void addEffect (const juce::String& name)
    {
        if (! has ("Effects to add"))
            press ("Add mixer effect");
        click (name);
    }

    bool has (const juce::String& title)    { return find (*main, [&] (juce::Component& c) { return c.getTitle() == title; }) != nullptr; }
    void press (const juce::String& title)  { auto& b = dynamic_cast<juce::Button&> (titled (title)); if (b.isEnabled()) b.onClick(); wait(); }
    PopWindow& window (const juce::String& name)    { return dynamic_cast<PopWindow&> (titled (name + " window")); }
    bool isOpen (const juce::String& name)          { return has (name + " window"); }
    bool isOnTop (const juce::String& name)         { auto& w = window (name); auto* desk = w.getParentComponent(); return desk->getChildComponent (desk->getNumChildComponents() - 1) == &w; }

    // Brings a window to the front with its button, whether or not it's open
    void show (const juce::String& name)            { if (! isOpen (name) || ! isOnTop (name)) press ("Show " + name); }

    // A real press on a component also reaches the listeners of what it's inside, as this does
    void touch (juce::Component& c)
    {
        const auto now = juce::Time::getCurrentTime();
        main->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, {}, now, 1, false));
        wait();
    }

    void click (juce::Component& c, juce::Point<float> at, int modifiers = juce::ModifierKeys::leftButtonModifier)    { drag (c, at, at, modifiers); }

    // Every button on screen that's too small to hit easily, or whose words don't fit
    static void checkSizes (juce::Component& in, juce::StringArray& found)
    {
        for (auto* child : in.getChildren())
            if (child->isVisible() && child->getWidth() > 0 && child->getHeight() > 0)
            {
                if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && ! b->getTitle().startsWith ("Step"))
                {
                    const auto name = (b->getTitle() + " | " + b->getButtonText() + " " + juce::String (b->getWidth()) + "x" + juce::String (b->getHeight()));
                    if (juce::jmin (b->getWidth(), b->getHeight()) < 26)
                        found.addIfNotAlreadyThere ("SMALL " + name);
                    if (auto* t = dynamic_cast<juce::TextButton*> (b); t != nullptr && t->getButtonText().length() > 3 && t->getProperties()["icon"].toString().isEmpty())
                        if (juce::GlyphArrangement::getStringWidth (theme::heading (juce::jmin (21.0f, (float) t->getHeight() * 0.62f)), t->getButtonText()) > (float) t->getWidth() - 8.0f)
                            found.addIfNotAlreadyThere ("TIGHT " + name);
                }
                checkSizes (*child, found);
            }
    }
    static inline juce::StringArray sizes;

    void picture (const juce::String& name, bool atOnce = false)
    {
        checkSizes (*main, sizes);
        if (pictures == juce::File())
            return;
        if (! atOnce)
            wait();
        const auto file = pictures.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (main->createComponentSnapshot (main->getLocalBounds()), out);
    }
};

// Notes which parts of a window would be drawn again, and draws them
struct Redraws final : juce::CachedComponentImage
{
    explicit Redraws (juce::Component& c) : of (c), image (juce::Image::RGB, c.getWidth() * 5 / 4, c.getHeight() * 5 / 4, true, juce::SoftwareImageType())
    {
        c.setVisible (true);                               // nothing's drawn again in one that isn't
        c.setCachedComponentImage (this);
        dirty.clear();
    }

    void paint (juce::Graphics&) override {}
    bool invalidateAll() override                          { dirty = of.getLocalBounds(); return true; }
    bool invalidate (const juce::Rectangle<int>& r) override    { dirty.add (r); return true; }
    void releaseResources() override {}

    double getArea() const
    {
        auto area = 0.0;
        for (const auto& r : dirty)
            area += (double) r.getWidth() * r.getHeight();
        return area / ((double) of.getWidth() * of.getHeight());
    }

    void draw()
    {
        // In whole pixels first and then scaled, as a real window does
        juce::RectangleList<int> pixels;
        for (const auto& r : dirty)
            pixels.add ((r.toFloat() * 1.25f).getSmallestIntegerContainer());
        juce::Graphics g (image);
        if (! g.reduceClipRegion (pixels))
            return dirty.clear();
        g.addTransform (juce::AffineTransform::scale (1.25f));
        of.paintEntireComponent (g, true);
        dirty.clear();
    }

    juce::Component& of;
    juce::Image image;
    juce::RectangleList<int> dirty;
};

struct UiTests final : juce::UnitTest
{
    UiTests() : UnitTest ("Window") {}

    // Where things are on the piano roll's grid, from the layout in PianoRoll.cpp
    struct Roll
    {
        juce::Component& grid;
        int steps = 64;
        static int getLowest (int rows)    { return 48 + (24 - rows) / 2; }      // an empty melody opens around C5
        juce::Point<float> at (double step, int pitch) const
        {
            const auto height = (float) grid.getHeight() - 20.0f;
            const auto notes = height - juce::jlimit (46.0f, 140.0f, height * 0.2f);
            const auto rows = juce::jlimit (12, 40, (int) (notes / 14.0f));
            return { 64.0f + (float) (step / steps) * ((float) grid.getWidth() - 64.0f), 20.0f + ((float) (getLowest (rows) + rows - 1 - pitch) + 0.5f) * notes / (float) rows };
        }
    };

    // And on the playlist, from PlaylistView.cpp
    struct List
    {
        juce::Component& line;
        juce::Point<float> at (double bar, double lane) const
        {
            const auto lanes = line.getLocalBounds().withTrimmedRight (14).withTrimmedBottom (14).withTrimmedTop (44).withTrimmedLeft (240).toFloat();
            return { lanes.getX() + (float) (bar / 32.0) * lanes.getWidth(), lanes.getY() + (float) (lane + 0.5) * 52.0f };
        }
        juce::Point<float> section (double bar) const    { return { at (bar, 0).x, 12.0f }; }
        juce::Point<float> ruler (double bar) const      { return { at (bar, 0).x, 34.0f }; }
    };

    static const Pattern& named (const Project& p, const juce::String& name)
    {
        for (const auto& pattern : p.song.patterns)
            if (pattern.name == name)
                return pattern;
        throw std::runtime_error (("No pattern " + name).toStdString());
    }

    // A drum machine and three synths, each with an empty clip four bars long
    static Project basic()
    {
        Project p;
        for (const auto& t : std::vector<Track> (p.song.tracks))
            p.song.addClip (t.id, 0, 64);
        return p;
    }

    // What a track's clips play, in the order they're in the song
    static const Pattern& on (const Project& p, int row, int index = 0)
    {
        std::vector<Clip> all;
        std::copy_if (p.song.clips.begin(), p.song.clips.end(), std::back_inserter (all), [&] (const Clip& c) { return c.track == p.song.tracks[(size_t) row].id; });
        std::sort (all.begin(), all.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
        if (index >= (int) all.size())
            throw std::runtime_error (("No clip " + juce::String (index) + " on track " + juce::String (row)).toStdString());
        return *p.song.find (all[(size_t) index].pattern);
    }

    static juce::String notes (const Project& p, int row, int index = 0)
    {
        juce::StringArray all;
        for (const auto& n : on (p, row, index).notes)
            all.add (pitchName (n.pitch) + "@" + juce::String (n.start) + "+" + juce::String (n.length));
        all.sort (false);
        return all.joinIntoString (" ");
    }

    static juce::String before (Window& w, int row)    { return w.saved().song.tracks[(size_t) row].name; }

    static juce::String clips (const Project& p)
    {
        juce::StringArray all;
        for (const auto& c : p.song.clips)
        {
            const auto name = p.song.find (c.pattern)->name;
            all.add ((name.isEmpty() ? name : name + " ") + juce::String (p.song.findTrack (c.track) - p.song.tracks.data()) + ":" + juce::String (c.start) + "+" + juce::String (c.length) + (c.muted ? " muted" : ""));
        }
        all.sort (false);
        return all.joinIntoString (", ");
    }

    // --part 1/3 runs a third of the groups, so the rest can run at the same time. --only mixer,tip runs the ones with those words in their names.
    int part = 0, numParts = 1, numGroups = 0;
    juce::StringArray only;
    bool group (const juce::String& title)
    {
        if (numGroups++ % numParts != part)
            return false;
        if (! only.isEmpty() && std::none_of (only.begin(), only.end(), [&] (const juce::String& word) { return title.containsIgnoreCase (word); }))
            return false;
        beginTest (title);
        return true;
    }

    void runTest() override
    {
        try { run(); }
        catch (const std::exception& e) { expect (false, e.what()); }
    }

    void run()
    {
        using juce::KeyPress;
        constexpr auto ctrl = juce::ModifierKeys::commandModifier, right = juce::ModifierKeys::rightButtonModifier, left = juce::ModifierKeys::leftButtonModifier;

        if (group ("Windows are drawn without the graphics card"))
        {
            juce::Component window;
            window.setSize (60, 60);
            window.addToDesktop (juce::ComponentPeer::windowHasTitleBar);
            theme::drawSteadily (window);
            auto* peer = window.getPeer();
            expectEquals (peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()], juce::String ("Software Renderer"));
        }

        if (group ("Drum steps, triplets and rolls go into the beat, and undo"))
        {
            Window w { basic() };
            w.click ("Kick step 1");
            w.click ("Snare step 5");
            const auto now = [&] { return on (w.saved(), 0); };
            expect (now().hasHit (0, 0) && now().hasHit (1, 4));
            w.key ('z', ctrl);
            expect (now().hasHit (0, 0) && ! now().hasHit (1, 4));
            w.key ('y', ctrl);
            expect (now().hasHit (1, 4));

            // Right-clicks go round 2, 3 and 4 fast hits, then back to one
            auto& hat = w.button ("Hat step 3");
            for (const auto times : { 2, 3, 4, 1 })
            {
                w.click (hat, { 5.0f, 5.0f }, right);
                expectEquals (now().getHit (3, 2), times);
            }
            w.click (hat, { 5.0f, 5.0f }, right);

            auto& sheet = dynamic_cast<DrumSheet&> (w.titled ("Drum machine"));
            sheet.onGrid (3, 12);
            w.click ("Hat step 12");
            expect (now().rows[3].steps == 12 && now().hasHit (3, 11) && now().rows[0].steps == 16);
            expect (w.has ("Hat step 12") && ! w.has ("Hat step 13") && w.has ("Kick step 13"));
            sheet.onGrid (4, 24);
            w.click ("Open hat step 24");
            expect (now().hasHit (4, 23));
            w.picture ("drums-triplets");
            w.click ("Clear");
            expect (now().isEmpty());
            w.key ('z', ctrl);
            expect (! now().isEmpty());

            // A new clip has a beat of its own
            w.press ("New clip");
            w.click ("Kick step 9");
            auto p = w.saved();
            expectEquals (clips (p), juce::String ("0:0+64, 0:64+64, 1:0+64, 2:0+64, 3:0+64"));
            expect (on (p, 0, 1).hasHit (0, 8) && ! on (p, 0, 0).hasHit (0, 8));
            expectEquals (dynamic_cast<juce::Button&> (w.titled ("Choose clip")).getButtonText(), juce::String ("Bars 5-8"));
            w.press ("Previous clip");
            expect (! w.button ("Kick step 13").getToggleState() && w.button ("Kick step 1").getToggleState());
        }

        if (group ("Notes: add, move, stretch, select, erase and undo"))
        {
            Window w { basic() };
            w.press ("Edit Synth 1");
            expect (w.isOnTop ("Editor") && w.window ("Editor").isParentOf (&w.titled ("Notes")));
            const Roll roll { w.titled ("Notes") };
            const auto now = [&] { return notes (w.saved(), 1); };

            w.click (roll.grid, roll.at (5.2, 60));                          // snaps back to the half beat
            expectEquals (now(), juce::String ("C5@4+4"));
            w.click (roll.grid, roll.at (16.5, 61));                         // C# isn't in C minor
            expectEquals (now(), juce::String ("C5@16+4 C5@4+4"));

            w.drag (roll.grid, roll.at (5, 60), roll.at (13, 63));
            expectEquals (now(), juce::String ("C5@16+4 D#5@12+4"));
            w.key ('z', ctrl);                                             // the whole drag at once
            expectEquals (now(), juce::String ("C5@16+4 C5@4+4"));
            w.key ('y', ctrl);

            w.drag (roll.grid, roll.at (15.9, 63), roll.at (21.9, 63));
            expectEquals (now(), juce::String ("C5@16+4 D#5@12+10"));
            w.click (roll.grid, roll.at (40, 55));                           // new notes take the last length
            expectEquals (now(), juce::String ("C5@16+4 D#5@12+10 G4@40+10"));

            w.drag (roll.grid, roll.at (10, 65), roll.at (30, 58), ctrl | left);
            w.key (KeyPress::upKey, ctrl);
            expectEquals (now(), juce::String ("C6@16+4 D#6@12+10 G4@40+10"));
            w.key (KeyPress::deleteKey);
            expectEquals (now(), juce::String ("G4@40+10"));
            w.click (roll.grid, roll.at (41, 55), right);
            expectEquals (now(), juce::String());
            w.key ('z', ctrl);
            w.key ('z', ctrl);
            expectEquals (now(), juce::String ("C6@16+4 D#6@12+10 G4@40+10"));

            w.drag (roll.grid, roll.at (41, 55), roll.at (500, 55));         // can't leave the pattern
            expectEquals (now(), juce::String ("C6@16+4 D#6@12+10 G4@54+10"));
        }

        if (group ("Chords stay in key, copy, and change volume"))
        {
            Window w { basic() };
            w.main->addTrack (Pattern::Kind::notes);                         // the fourth, and the one on show from now on
            const Roll roll { w.titled ("Notes") };
            const auto now = [&] { return notes (w.saved(), 4); };

            w.click ("Minor chord");
            w.click (roll.grid, roll.at (0, 60));
            w.click (roll.grid, roll.at (16, 56));                           // G# minor becomes G# major in C minor
            expectEquals (now(), juce::String ("C5@0+4 C5@16+4 D#5@0+4 D#5@16+4 G#4@16+4 G5@0+4"));
            w.press ("Duplicate notes");
            expectEquals (now(), juce::String ("C5@0+4 C5@16+4 C5@20+4 D#5@0+4 D#5@16+4 D#5@20+4 G#4@16+4 G#4@20+4 G5@0+4"));
            w.click ("Longer");
            w.click ("Later");
            expectEquals (now(), juce::String ("C5@0+4 C5@16+4 C5@22+6 D#5@0+4 D#5@16+4 D#5@22+6 G#4@16+4 G#4@22+6 G5@0+4"));

            const auto bottom = (float) roll.grid.getHeight();
            w.click (roll.grid, { roll.at (0, 60).x + 4.0f, bottom - 0.5f });
            const auto after = w.saved();
            for (const auto& n : on (after, 4).notes)
                expectEquals (n.volume, n.start == 0 ? 1 : 80);

            // Dragging a chord moves it through the key: C minor up one is D diminished
            w.key ('z', ctrl);
            w.click (roll.grid, roll.at (40, 60));
            w.drag (roll.grid, roll.at (41, 60), roll.at (41, 62));
            expect (now().contains ("D5@40") && now().contains ("F5@40") && now().contains ("G#5@40"), now());
            w.drag (roll.grid, roll.at (41, 62), roll.at (41, 60));
            expect (now().contains ("C5@40") && now().contains ("D#5@40") && now().contains ("G5@40"), now());
            w.key (KeyPress::upKey);
            expect (now().contains ("D5@40") && now().contains ("F5@40") && now().contains ("G#5@40"), now());

            w.click ("Stay in key");
            w.click ("One note");
            w.click (roll.grid, roll.at (32, 61));
            expect (now().contains ("C#5@32"));
        }

        if (group ("Chords, Bassline and Melody write parts that fit, and leave your own notes alone"))
        {
            Window w { basic() };
            w.press ("Edit Synth 1");
            const Roll roll { w.titled ("Notes") };
            const auto by = [&] (int row, Note::By who)
            {
                const auto p = w.saved();
                std::vector<std::array<int, 3>> all;
                for (const auto& n : on (p, row).notes)
                    if (n.by == who)
                        all.push_back ({ n.start, n.pitch, n.length });
                std::sort (all.begin(), all.end());
                return all;
            };
            using By = Note::By;

            // Rent Money plays one note at a time, so chords change that. All of it is one undo.
            expect (w.saved().synths[0].mono);
            w.click (roll.grid, roll.at (4, 60));
            w.press ("Write chords");
            const auto chords = by (1, By::chords);
            expect (chords.size() >= 12 && ! w.saved().synths[0].mono);
            w.picture ("written-chords");
            w.press ("Write chords");
            const auto again = by (1, By::chords);
            expect (! again.empty() && again != chords, "another one, in place of the last");
            expectEquals ((int) by (1, By::you).size(), 1);
            w.key ('z', ctrl);
            expect (by (1, By::chords) == chords);
            w.key ('z', ctrl);
            expect (by (1, By::chords).empty() && w.saved().synths[0].mono && by (1, By::you).size() == 1);
            w.key ('y', ctrl);

            // The others follow them from another synth
            w.press ("Edit Synth 2");
            w.press ("Write bassline");
            w.press ("Edit Synth 3");
            w.press ("Write melody");
            w.press ("Write melody");
            w.picture ("written-melody");
            const auto p = w.saved();
            juce::Random random (1);
            Writer writer (p.song, random);
            std::vector<Note> written;
            std::copy_if (on (p, 1).notes.begin(), on (p, 1).notes.end(), std::back_inserter (written), [] (const Note& n) { return n.by == By::chords; });
            for (const auto& c : writer.findChords (written, 64))
            {
                const auto& bass = on (p, 2).notes;
                const auto first = std::find_if (bass.begin(), bass.end(), [&] (const Note& n) { return n.start == c.start; });
                expect (first != bass.end() && writer.isInChord (first->pitch, c.degree));
                for (const auto& n : on (p, 3).notes)
                    if (n.start == c.start)
                        expect (writer.isInChord (n.pitch, c.degree));
            }
            expect (! on (p, 3).notes.empty() && std::all_of (on (p, 3).notes.begin(), on (p, 3).notes.end(), [] (const Note& n) { return n.by == By::melody; }));

            // Asking for other chords brings the bassline and melody along, all in one undo
            const auto fitsNow = [&]
            {
                const auto song = w.saved();
                std::vector<Note> now;
                std::copy_if (on (song, 1).notes.begin(), on (song, 1).notes.end(), std::back_inserter (now), [] (const Note& n) { return n.by == By::chords; });
                auto right = true;
                for (const auto& c : writer.findChords (now, 64))
                    for (const auto row : { 2, 3 })
                        for (const auto& n : on (song, row).notes)
                            right = right && (n.start != c.start || writer.isInChord (n.pitch, c.degree));
                return right;
            };
            w.press ("Edit Synth 1");
            const auto bassBefore = by (2, By::bass), tuneBefore = by (3, By::melody);
            for (int i = 0; i < 4; ++i)
            {
                w.press ("Write chords");
                expect (fitsNow());
                expect (by (2, By::bass).size() == bassBefore.size() && by (3, By::melody).size() == tuneBefore.size());
            }
            for (int i = 0; i < 4; ++i)
                w.key ('z', ctrl);
            expect (by (1, By::chords) == chords && by (2, By::bass) == bassBefore && by (3, By::melody) == tuneBefore);

            // A new key moves all of them, and the top bar and the mixer say so
            w.main->changeKey (4, true);
            w.wait();
            expectEquals (w.titled ("Project key").getDescription(), juce::String ("E minor"));
            for (const auto row : { 1, 2, 3 })
                for (const auto now = w.saved(); const auto& n : on (now, row).notes)
                    expect (w.saved().song.isInKey (n.pitch));
            const auto movedBass = by (2, By::bass);
            expect (movedBass.size() == bassBefore.size() && movedBass[0][1] == bassBefore[0][1] + 4);
            w.picture ("key-changed");
            w.key ('z', ctrl);
            expect (by (2, By::bass) == bassBefore && w.titled ("Project key").getDescription() == "C minor");
            w.click (w.titled ("Project key"), { 20.0f, 20.0f });            // it opens a menu
            juce::PopupMenu::dismissAllActiveMenus();

            // Another button in the same clip clears what the last one wrote, and never the user's own notes
            w.press ("Edit Synth 1");
            w.press ("Write melody");
            expect (by (1, By::chords).empty() && ! by (1, By::melody).empty() && by (1, By::you).size() == 1);
            w.press ("Write bassline");
            expect (by (1, By::melody).empty() && ! by (1, By::bass).empty() && by (1, By::you).size() == 1);
            w.key ('z', ctrl);
            w.key ('z', ctrl);
            expect (by (1, By::chords) == chords);
        }

        if (group ("Clips: place, repeat, move, split, copy, erase and jump"))
        {
            Window w { Project() };
            w.show ("Playlist");
            const List list { w.titled ("Song") };
            const auto now = [&] { return clips (w.saved()); };

            w.click (list.line, list.at (0.5, 0));
            expectEquals (now(), juce::String ("0:0+64"));
            const auto bars = on (w.saved(), 0).bars;
            w.press ("Drag ends to loop");
            w.drag (list.line, list.at (3.95, 0), list.at (7.95, 0));
            expectEquals (now(), juce::String ("0:0+128"));
            expectEquals (on (w.saved(), 0).bars, bars);
            w.key ('z', ctrl);
            w.press ("Drag ends to extend");
            w.drag (list.line, list.at (3.95, 0), list.at (7.95, 0));
            expectEquals (now(), juce::String ("0:0+128"));
            expect (on (w.saved(), 0).bars == 8 && bars < 8);
            w.key ('z', ctrl);
            expectEquals (now(), juce::String ("0:0+64"));
            w.key ('y', ctrl);

            // It can go on another synth, but not on the drums
            w.click (list.line, list.at (4.2, 2));
            expectEquals (now(), juce::String ("0:0+128, 2:64+64"));
            w.drag (list.line, list.at (5, 2), list.at (9, 3));
            expectEquals (now(), juce::String ("0:0+128, 3:128+64"));
            w.drag (list.line, list.at (9, 3), list.at (13, 0));
            expectEquals (now(), juce::String ("0:0+128, 3:192+64"));
            w.key ('z', ctrl);
            w.click (list.line, list.at (6.5, 3));                           // stops where the next clip starts
            expectEquals (now(), juce::String ("0:0+128, 3:128+64, 3:96+32"));
            w.key ('z', ctrl);

            w.click (list.line, list.at (1, 0));
            expect (w.button ("Split").isEnabled());
            w.click (list.line, list.ruler (3.1));
            w.click ("Split");
            expectEquals (now(), juce::String ("0:0+48, 0:48+80, 3:128+64"));
            w.click (list.line, list.at (9, 3));                             // half way through a melody
            w.click (list.line, list.ruler (10.1));
            w.click ("Split");
            expectEquals (now(), juce::String ("0:0+48, 0:48+80, 3:128+32, 3:160+32"));
            const auto cut = w.saved();
            expect (std::any_of (cut.song.clips.begin(), cut.song.clips.end(), [] (const Clip& c) { return c.start == 160 && c.offset == 0; }));
            w.key ('z', ctrl);

            // A copy goes in the first place it fits, and is the one that's chosen
            w.click (list.line, list.at (1, 0));
            w.show ("Playlist");
            w.key ('d', ctrl);
            expectEquals (now(), juce::String ("0:0+48, 0:128+48, 0:48+80, 3:128+64"));
            w.press ("Mute clip");
            expect (now().contains ("0:128+48 muted"), now());
            w.press ("Mute clip");
            expectEquals (now(), juce::String ("0:0+48, 0:128+48, 0:48+80, 3:128+64"));
            w.key (KeyPress::deleteKey);
            w.drag (list.line, list.at (2, 0), list.at (6, 0), right);
            expectEquals (now(), juce::String ("3:128+64"));

            w.press ("Mute Drums 1 track");
            w.press ("Solo Synth 2 track");
            const auto p = w.saved();
            expect (p.mixer.tracks[tracks::firstDrums].mute && p.mixer.tracks[tracks::firstSynth + 1].solo);
        }

        if (group ("Several clips: highlight, copy, paste, duplicate, drag copies and nudge"))
        {
            Window w { basic() };
            w.show ("Playlist");
            const List list { w.titled ("Song") };
            const auto now = [&] { return clips (w.saved()); };
            const auto start = juce::String ("0:0+64, 1:0+64, 2:0+64, 3:0+64");
            constexpr auto shift = juce::ModifierKeys::shiftModifier;

            // Ctrl+drag over two of them, then move them together
            w.drag (list.line, list.at (5, 0), list.at (3, 1), left | ctrl);
            w.drag (list.line, list.at (1, 1), list.at (9, 1));
            expectEquals (now(), juce::String ("0:128+64, 1:128+64, 2:0+64, 3:0+64"));
            w.picture ("clips-highlighted");
            w.key ('z', ctrl);
            expectEquals (now(), start);

            // Shift+drag leaves the original behind, and it's all one undo
            w.key (KeyPress::escapeKey);
            w.drag (list.line, list.at (1, 2), list.at (5, 3), left | shift);
            expectEquals (now(), juce::String ("0:0+64, 1:0+64, 2:0+64, 3:0+64, 3:64+64"));
            expect (on (w.saved(), 3, 1).id != on (w.saved(), 2).id);
            w.key ('z', ctrl);
            expectEquals (now(), start);

            // Copy goes to the playhead, on the chosen track if it can play it
            w.click (list.line, list.at (1, 1));
            w.key ('c', ctrl);
            w.click (list.line, list.ruler (8.1));
            w.key ('v', ctrl);
            expectEquals (now(), juce::String ("0:0+64, 1:0+64, 1:128+64, 2:0+64, 3:0+64"));
            w.key ('x', ctrl);
            expectEquals (now(), start);
            w.click (list.line, list.at (1, 3));
            w.key ('v', ctrl);
            expectEquals (now(), juce::String ("0:0+64, 1:0+64, 2:0+64, 3:0+64, 3:128+64"));
            w.key ('z', ctrl);

            w.key ('a', ctrl);
            w.key ('b', ctrl);
            expectEquals (now(), juce::String ("0:0+64, 0:64+64, 1:0+64, 1:64+64, 2:0+64, 2:64+64, 3:0+64, 3:64+64"));
            w.key (KeyPress::rightKey, shift);
            expectEquals (now(), juce::String ("0:0+64, 0:80+64, 1:0+64, 1:80+64, 2:0+64, 2:80+64, 3:0+64, 3:80+64"));
            w.key (KeyPress::deleteKey);
            expectEquals (now(), start);

            // From the front, in either way of dragging
            w.drag (list.line, list.at (0.05, 1), list.at (1.05, 1));
            expect (now().contains ("1:16+48"), now());
            const auto shorter = w.saved();
            expectEquals (shorter.song.findClipNear (shorter.song.tracks[1].id, 0, 1)->offset, 16);
        }

        if (group ("A beat of several bars shows one at a time"))
        {
            auto p = basic();
            p.song.setPatternBars (p.song.clips[0].pattern, 4);
            Window w { p };
            expect (w.has ("Bars of this beat"));
            auto& bars = w.titled ("Bars of this beat");
            w.click (bars, { bars.getWidth() * 0.6f, 8.0f });
            w.click ("Kick step 2");
            const auto beat = on (w.saved(), 0);
            expect (beat.bars == 4 && beat.hasHit (0, 33) && ! beat.hasHit (0, 1));
            w.picture ("drum-bars");
            w.click (bars, { 5.0f, 8.0f });
            expect (! w.button ("Kick step 2").getToggleState());
        }

        if (group ("Recordings: cut from both ends, stretched, cleaned, locked and consolidated"))
        {
            const juce::TemporaryFile sound { ".wav" }, folder { "takes" };
            {
                juce::AudioBuffer<float> made (1, 48000 * 4);
                juce::Random random (5);
                for (int i = 0; i < made.getNumSamples(); ++i)
                    made.setSample (0, i, (i / 24000 % 2 == 0 ? 0.3f * (float) std::sin (0.03 * i) : 0.0f) + 0.004f * (random.nextFloat() - 0.5f));
                std::unique_ptr<juce::OutputStream> stream = sound.getFile().createOutputStream();
                auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
                writer->writeFromAudioSampleBuffer (made, 0, made.getNumSamples());
            }
            auto p = basic();
            p.bpm = 120.0;
            const auto vocal = *p.addTrack (Pattern::Kind::audio, "Vocals");
            auto& take = p.song.add (vocal);
            take.audio.path = sound.getFile().getFullPathName();
            take.audio.seconds = 4.0;
            take.audio.tempo = 120.0;
            p.song.place (take.id, vocal.id, 32, 32);
            const auto row = (int) p.song.tracks.size() - 1;
            Window w { p };
            w.settings.setValue ("recordingFolder", folder.getFile().getFullPathName());
            w.show ("Playlist");
            w.wait (300);
            const List list { w.titled ("Song") };
            const auto clip = [&] (int index = 0)
            {
                std::vector<Clip> all;
                const auto s = w.saved().song;
                std::copy_if (s.clips.begin(), s.clips.end(), std::back_inserter (all), [&] (const Clip& c) { return c.track == s.tracks[(size_t) row].id; });
                std::sort (all.begin(), all.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
                return index < (int) all.size() ? all[(size_t) index] : Clip();
            };

            const auto snapTo = [&] (int which) { dynamic_cast<juce::ComboBox&> (w.titled ("Snap")).setSelectedId (which, juce::sendNotificationSync); w.wait(); };
            snapTo (2);
            w.drag (list.line, list.at (2.1, row), list.at (2.6, row));
            w.drag (list.line, list.at (3.9, row), list.at (3.4, row));
            expect (clip().start == 40 && clip().offset == 8 && clip().length == 16, juce::String (clip().start) + "/" + juce::String (clip().offset) + "+" + juce::String (clip().length));
            snapTo (1);
            w.drag (list.line, list.at (3.4, row), list.at (3.33, row));
            expect (clip().trimEnd > 0.0 && clip().trimEnd < 1.0);
            w.key ('z', ctrl);
            w.key ('z', ctrl);
            w.key ('z', ctrl);
            expect (clip().start == 32 && clip().length == 32);

            snapTo (4);
            w.press ("Drag ends to stretch");
            w.drag (list.line, list.at (3.9, row), list.at (4.9, row));
            expect (clip().length == 48 && std::abs (on (w.saved(), row).audio.stretch - 1.5) < 0.001, juce::String (on (w.saved(), row).audio.stretch));
            w.picture ("audio-stretched");

            // Three ways out of stretching, and then the same end cuts it instead
            const auto stretching = [&] { return dynamic_cast<juce::Button&> (w.titled ("Drag ends to stretch")).getToggleState(); };
            w.press ("Drag ends to stretch");
            expect (! stretching() && dynamic_cast<juce::Button&> (w.titled ("Drag ends to extend")).getToggleState());
            w.press ("Drag ends to stretch");
            w.key (juce::KeyPress::escapeKey);
            expect (! stretching());
            w.press ("Drag ends to stretch");
            w.press ("Drag ends to extend");
            expect (! stretching());
            w.drag (list.line, list.at (4.9, row), list.at (3.9, row));
            expect (clip().length == 32 && std::abs (on (w.saved(), row).audio.stretch - 1.5) < 0.001);
            w.key ('z', ctrl);

            // And from the clip itself
            w.drag (list.line, list.at (3, row), list.at (3, row), left, 2);
            w.click ("Unstretch");
            expect (clip().length == 32 && on (w.saved(), row).audio.stretch == 1.0);
            w.click ("Double");
            expect (clip().length == 64 && on (w.saved(), row).audio.stretch == 2.0);
            w.picture ("audio-editor-stretched");
            dynamic_cast<juce::Slider&> (w.titled ("Stretch")).setValue (0.5, juce::sendNotificationSync);
            expect (clip().length == 16, juce::String (clip().length));
            dynamic_cast<juce::Slider&> (w.titled ("Noise removal amount")).setValue (0.35, juce::sendNotificationSync);
            expectWithinAbsoluteError (on (w.saved(), row).audio.clean, 0.35, 1.0e-6);
            w.click ("Revert to original");
            expect (clip().start == 32 && clip().length == 32 && on (w.saved(), row).audio.stretch == 1.0 && on (w.saved(), row).audio.clean == 0.0);
            w.key (juce::KeyPress::escapeKey);                  // the editor has a button with the same name

            w.click (list.line, list.at (3, row));
            w.click ("Remove noise");
            expectWithinAbsoluteError (on (w.saved(), row).audio.clean, 0.7, 1.0e-6);
            dynamic_cast<juce::Slider&> (w.titled ("Amount of noise removal")).setValue (0.4, juce::sendNotificationSync);
            expectWithinAbsoluteError (on (w.saved(), row).audio.clean, 0.4, 1.0e-6);
            expect (w.button ("Lock to tempo").getToggleState());
            w.click ("Lock to tempo");
            expectEquals (on (w.saved(), row).audio.tempo, 0.0);
            w.click ("Lock to tempo");
            expectEquals (on (w.saved(), row).audio.tempo, 120.0);
            w.wait (1500);
            w.picture ("audio-highlighted");
            w.drag (list.line, list.at (3, row), list.at (3, row), left, 2);
            w.wait (500);
            w.picture ("audio-clean");
            auto& editor = *w.titled ("Noise removal amount").getParentComponent();
            const auto wave = juce::Point<float> ((float) editor.getWidth() * 0.6f, 120.0f);
            w.drag (editor, wave, wave.translated ((float) editor.getWidth() * 0.1f, 0.0f));
            const auto audio = on (w.saved(), row).audio;
            expect (audio.noiseTo > audio.noiseFrom && audio.noiseTo < 4.0, juce::String (audio.noiseFrom) + " to " + juce::String (audio.noiseTo));
            w.picture ("audio-noise-picked");

            // Two halves become one recording in the same place, and undo brings them back
            w.show ("Playlist");
            w.click (list.line, list.at (3, row));
            w.click (list.line, list.ruler (3.02));
            w.click ("Split");
            expect (clip (1).length == 16);
            w.drag (list.line, list.at (5.5, row), list.at (2.5, row), left | ctrl);
            w.click ("Consolidate");
            for (int i = 0; i < 100 && ! clips (w.saved()).contains ("joined"); ++i)
                w.wait (100);
            w.wait (300);
            const auto files = folder.getFile().findChildFiles (juce::File::findFiles, false, "*.wav");
            expectEquals (files.size(), 1);
            expect (clip().start == 32 && clip().length >= 32 && clip().length <= 33 && clips (w.saved()).endsWith (", Vocals joined 1 4:32+32"), clips (w.saved()));
            expect (files.size() == 1 && on (w.saved(), row).audio.path == files[0].getFullPathName());
            w.key ('z', ctrl);
            expect (clip (1).length == 16);

            // A beat becomes a recording through its own channel, and is kept, muted
            w.click (list.line, list.at (0.5, 0));
            w.click ("Consolidate");
            for (int i = 0; i < 100 && w.saved().song.tracks.size() == p.song.tracks.size(); ++i)
                w.wait (100);
            w.wait (300);
            const auto after = w.saved();
            expect (after.song.tracks.size() == p.song.tracks.size() + 1 && after.song.tracks[1].name == "Drums 1 audio" && after.song.clips[0].muted);
            expectEquals (on (after, 1).audio.channel, (int) tracks::firstDrums);
            w.picture ("consolidated");
            folder.getFile().deleteRecursively();
        }

        if (group ("The sidechain knob on the mixer, for synths and audio but not drums"))
        {
            auto project = basic();
            Track vocals;
            vocals.kind = Pattern::Kind::audio;
            vocals.name = "Vocals";
            project.song.tracks.push_back (vocals);
            Window w { project };
            w.show ("Mixer");
            expect (w.has ("Synth 1 sidechain") && w.has ("Vocals sidechain") && ! w.has ("Drums 1 sidechain") && ! w.has ("Master sidechain"));
            auto& knob = dynamic_cast<juce::Slider&> (w.titled ("Synth 2 sidechain"));
            const auto now = [&] { return w.saved().mixer.tracks[tracks::firstSynth + 1].duck; };
            const auto middle = knob.getLocalBounds().getCentre().toFloat();
            w.drag (knob, middle, middle.translated (0.0f, -90.0f));
            const auto turned = now();
            expect (turned > 0.4 && turned < 0.8, juce::String (turned));
            expectEquals (w.saved().mixer.tracks[tracks::firstSynth].duck, 0.0);
            w.picture ("sidechain");
            w.key ('z', ctrl);
            expectEquals (now(), 0.0);                       // a whole turn is one undo, and the knob goes back with it
            expectEquals (knob.getValue(), 0.0);
            w.key ('y', ctrl);
            expectWithinAbsoluteError (knob.getValue(), turned, 1.0e-9);
            w.drag (w.titled ("Vocals sidechain"), middle, middle.translated (0.0f, -200.0f));
            expectEquals (w.saved().mixer.tracks[tracks::firstAudio].duck, 1.0);
        }

        if (group ("There are no sends until one is made, and removing it takes its knobs away"))
        {
            Window w { basic() };
            w.show ("Mixer");
            expect (! w.has ("Synth 1 send A") && ! w.has ("Send A channel") && w.has ("Synth 1 pan"));
            w.click ("+ Send");                              // it opens a menu
            juce::PopupMenu::dismissAllActiveMenus();
            w.wait();
            auto p = w.saved();
            expectEquals (p.addSend (EffectType::reverb), (int) tracks::firstSend);
            p.mixer.tracks[tracks::firstSynth].sendDb[0] = -6.0;
            Window w2 { p };
            w2.show ("Mixer");
            expect (w2.has ("Synth 1 send A") && w2.has ("Send A channel") && ! w2.has ("Synth 1 send B") && ! w2.has ("Send B channel"));
            w2.picture ("one-send");
            w2.press ("Remove Send A");
            expect (! w2.has ("Synth 1 send A") && ! w2.has ("Send A channel"));
            const auto after = w2.saved();
            expect (! after.mixer.sends[0] && after.mixer.tracks[tracks::firstSend].effects.empty());
            expectEquals (after.mixer.tracks[tracks::firstSynth].sendDb[0], TrackSettings::minDb);
            w2.key ('z', ctrl);
            expect (w2.has ("Synth 1 send A"));
            expectEquals (w2.saved().mixer.tracks[tracks::firstSynth].sendDb[0], -6.0);
        }

        if (group ("Auto-tune is on the effects list and says which key it follows"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.click ("Synth 1");
            dynamic_cast<juce::Button&> (w.button ("Auto-tune")).onClick();
            w.wait();
            w.picture ("auto-tune");
            expect (w.has ("Tune") && w.has ("Speed"));

            // Every knob of these is there, and none lies over another
            for (const auto type : { EffectType::ott, EffectType::altarBoy })
            {
                const auto& info = EffectInfo::get (type);
                w.addEffect (info.name);
                std::vector<juce::Component*> knobs;
                for (const auto& p : info.params)
                    if (auto* knob = Window::find (w.window ("Mixer"), [&] (juce::Component& c) { return dynamic_cast<ParamSlider*> (&c) != nullptr && c.getTitle() == p.label; }))
                        knobs.push_back (knob);
                expectEquals ((int) knobs.size(), (int) info.params.size() - (type == EffectType::altarBoy ? 1 : 0));     // its Link is a button
                for (size_t i = 0; i < knobs.size(); ++i)
                {
                    expect (knobs[i]->getWidth() >= 30 && knobs[i]->getHeight() >= (dynamic_cast<ParamSlider*> (knobs[i])->isSwitch() ? 40 : 55), knobs[i]->getTitle() + " " + knobs[i]->getBounds().toString());
                    for (size_t j = 0; j < i; ++j)
                        expect (! knobs[i]->getBounds().intersects (knobs[j]->getBounds()));
                }
                w.picture (info.key);

                // On and off is a switch: one click each way, and a drag does no more than that
                const auto on = [&] (const char* label)
                {
                    const auto e = w.saved().mixer.tracks[tracks::firstSynth].effects.back();
                    for (size_t i = 0; i < info.params.size(); ++i)
                        if (juce::String (info.params[i].label) == label)
                            return e.values[i];
                    return -1.0f;
                };
                if (type == EffectType::altarBoy)
                {
                    // Linked, pitch and formant move together, either one leading, and stay put when unlinked
                    const auto knob = [&] (const char* name) -> ParamSlider& { return dynamic_cast<ParamSlider&> (*Window::find (w.window ("Mixer"), [&] (juce::Component& c) { return dynamic_cast<ParamSlider*> (&c) != nullptr && c.getTitle() == name; })); };
                    const auto turn = [&] (const char* name, double to) { knob (name).setValue (to, juce::sendNotificationSync); w.wait(); };
                    turn ("Pitch", -5.0);
                    expectWithinAbsoluteError (knob ("Formant").getValue(), 0.0, 1.0e-4, "not linked");
                    w.press ("Link pitch and formant");
                    expectEquals (on ("Link"), 1.0f);
                    expectWithinAbsoluteError (knob ("Formant").getValue(), -5.0, 1.0e-4);
                    turn ("Pitch", -7.0);
                    expectWithinAbsoluteError (knob ("Formant").getValue(), -7.0, 1.0e-4);
                    turn ("Formant", 3.0);
                    expectWithinAbsoluteError (knob ("Pitch").getValue(), 3.0, 1.0e-4);
                    w.picture ("linked");
                    w.press ("Link pitch and formant");
                    turn ("Pitch", 0.0);
                    expect (on ("Link") == 0.0f && std::abs (on ("Formant") - 3.0f) < 1.0e-4f);
                }
                const auto* label = type == EffectType::ott ? "Up L" : "Mode";
                if (type == EffectType::ott)
                {
                auto& choice = *Window::find (w.window ("Mixer"), [&] (juce::Component& c) { return dynamic_cast<ParamSlider*> (&c) != nullptr && c.getTitle() == label; });
                const auto was = on (label);
                w.click (choice, { 20.0f, 20.0f });
                expectEquals (on (label), 1.0f - was);
                w.click (choice, { 20.0f, 20.0f });
                expectEquals (on (label), was);
                w.drag (choice, { 20.0f, 20.0f }, { 20.0f, -60.0f });
                expectEquals (on (label), 1.0f - was);
                }
                if (type == EffectType::altarBoy)
                {
                    auto& mode = *Window::find (w.window ("Mixer"), [&] (juce::Component& c) { return dynamic_cast<ParamSlider*> (&c) != nullptr && c.getTitle() == "Mode"; });
                    for (const auto expected : { 1.0f, 2.0f, 0.0f })
                    {
                        w.click (mode, { 20.0f, 20.0f });
                        expectEquals (on ("Mode"), expected);
                    }
                }
            }
            const auto p = w.saved();
            const auto& effects = p.mixer.tracks[tracks::firstSynth].effects;
            expect (effects.size() == 3 && effects[0].type == EffectType::autoTune && effects[0].values[0] == 100.0f && effects[0].values[1] == 100.0f && effects[0].values[2] == 0.0f);
        }

        if (group ("Mixer presets: saved, never over one another, and put on another track"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.click ("Synth 1");
            expect (! w.titled ("Save mixer preset").isEnabled(), "nothing to save yet");
            w.addEffect ("Reverb");
            w.addEffect ("Tilt EQ");
            for (int i = 0; i < 2; ++i)
            {
                w.press ("Save mixer preset");
                auto& name = dynamic_cast<juce::TextEditor&> (w.titled ("Name"));
                name.setText ("Vocal chain");
                name.onReturnKey();
                w.wait();
            }
            const ChainShelf shelf (w.chains);
            expectEquals (shelf.getNames().joinIntoString (", "), juce::String ("Vocal chain, Vocal chain 2"));
            const auto chain = shelf.load ("Vocal chain");
            expect (chain && chain->size() == 2 && ! shelf.load ("nothing"));

            w.click ("Master");
            w.press ("Mixer presets");
            if (auto* menu = juce::Component::getCurrentlyModalComponent())
            {
                menu->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                menu->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
            }
            else
                expect (false, "no menu");
            w.wait (200);
            const auto p = w.saved();
            const auto& there = p.mixer.tracks[tracks::master].effects;
            const auto& here = p.mixer.tracks[tracks::firstSynth].effects;
            expect (there.size() == here.size() && there.size() == 2 && there[0].type == here[0].type && there[1].type == here[1].type && there[0].id != here[0].id);
            w.key ('z', ctrl);
            expect (w.saved().mixer.tracks[tracks::master].effects.size() != 2 || w.saved().mixer.tracks[tracks::master].effects[0].id != there[0].id, "undone in one go");
        }

        if (group ("Every effect shows its picture, and its knobs fit"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.click ("Synth 1");
            for (const auto& each : EffectGroup::all())
                for (const auto type : each.types)
                {
                    const auto& info = EffectInfo::get (type);
                    expect (type != EffectType::multiband);
                    w.addEffect (info.name);
                    auto* found = Window::find (w.window ("Mixer"), [] (juce::Component& c) { return dynamic_cast<EffectView*> (&c) != nullptr; });
                    expect ((found != nullptr) == EffectPicture::exists (type), info.name);
                    if (found != nullptr)
                    {
                        auto& view = dynamic_cast<EffectView&> (*found);
                        for (int i = 0; i < 100 && ! view.isReady(); ++i)
                            w.wait (30);
                        expect (view.isReady() && view.getHeight() >= 40 && view.getWidth() > 300, juce::String (info.name) + " " + view.getBounds().toString());
                        for (auto* sibling : view.getParentComponent()->getChildren())
                            expect (sibling == &view || ! sibling->isVisible() || ! sibling->getBounds().intersects (view.getBounds()), juce::String (info.name) + ": " + sibling->getTitle());
                        w.picture ("effect-" + juce::String (info.key));
                        if (type == EffectType::tilt)
                        {
                            const auto middle = view.getLocalBounds().toFloat().getCentre();
                            w.drag (view, middle, middle.translated (60.0f, -20.0f));
                            const auto e = w.saved().mixer.tracks[tracks::firstSynth].effects.back();
                            expect (e.values != EffectSettings (type).values, "dragged by its picture");
                        }
                    }
                    else
                        w.picture ("effect-" + juce::String (info.key));
                    if (MixerView::getWindow (type) >= 0)
                        w.show ("Mixer");                 // its own window opened over it
                    w.press ("Remove effect");
                }
        }

        if (group ("The Dynamic EQ: bands dragged, added, switched and undone, in its own window"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.click ("Synth 1");
            w.addEffect ("Dynamic EQ");
            expect (w.isOnTop ("Dynamic EQ"));
            const auto now = [&] { return w.saved().mixer.tracks[tracks::firstSynth].effects.back(); };
            const auto get = [&] (int p) { return now().values[(size_t) p]; };
            auto& plot = dynamic_cast<EqPlot&> (w.titled ("Dynamic EQ curve"));
            expect (plot.getWidth() > 700 && plot.getHeight() > 160, plot.getBounds().toString());
            const auto from = plot.getPoint (1);
            w.drag (plot, from, from.translated (60.0f, -40.0f));
            expect (get (dyn::band (1, dyn::gain)) > 3.0f && get (dyn::band (1, dyn::freq)) > 450.0f, juce::String (get (dyn::band (1, dyn::gain))));
            w.key ('z', ctrl);
            expect (get (dyn::band (1, dyn::gain)) == 0.0f, "one undo for the whole drag");

            const juce::Point<float> empty { (float) plot.getWidth() * 0.62f, (float) plot.getHeight() * 0.3f };
            w.drag (plot, empty, empty, left, 2);
            expect (get (dyn::band (4, dyn::on)) == 1.0f && get (dyn::band (4, dyn::gain)) > 5.0f, "a double click adds one");
            w.drag (plot, plot.getPoint (4), plot.getPoint (4), left, 2);
            expect (get (dyn::band (4, dyn::on)) == 0.0f, "and takes it away");

            w.press ("Band 2");
            w.click ("Dynamics");
            expect (get (dyn::band (1, dyn::moves)) == 1.0f && w.has ("Band 2 threshold"));
            w.press ("Moves when");
            expect (get (dyn::band (1, dyn::when)) == 1.0f);
            w.click ("Solo");
            expect (get (dyn::listen) == 2.0f);
            w.click ("Solo");
            w.click ("Low cut");
            w.click ("On");
            expect (get (dyn::lowCut) == 40.0f && EqPlot::isOn (now().values, EqPlot::low));
            w.click ("Whole");
            w.click ("On");
            expect (get (dyn::wide) == 1.0f && w.has ("Whole threshold"));
            w.click ("Linear phase");
            w.click ("Match loudness");
            expect (get (dyn::linear) == 1.0f && get (dyn::match) == 1.0f);

            // With sound going through it, moving some bands
            auto e = now();
            e.values[(size_t) dyn::band (1, dyn::gain)] = 6.0f;
            e.values[(size_t) dyn::band (2, dyn::gain)] = -5.0f;
            auto scope = std::make_unique<SoundScope>();
            juce::Random random (3);
            std::vector<float> in (32768), out (32768);
            for (size_t i = 0; i < in.size(); ++i)
            {
                in[i] = 0.1f * (random.nextFloat() - 0.5f) + 0.2f * std::sin ((float) i * 0.01f);
                out[i] = in[i] * 0.6f;
            }
            scope->write (in.data(), out.data(), (int) in.size());
            scope->moved[1] = -4.0f;
            plot.show (e.values, 1);
            plot.show (scope.get());
            w.picture ("dynamic-eq");
            for (auto* child : plot.getParentComponent()->getChildren())
                for (auto* other : plot.getParentComponent()->getChildren())
                    expect (child == other || ! child->isVisible() || ! other->isVisible() || ! child->getBounds().intersects (other->getBounds()), child->getTitle() + " over " + other->getTitle());
            w.show ("Mixer");
            w.press ("Remove effect");
            expect (! w.isOpen ("Dynamic EQ"));
        }

        if (group ("Both meters, in windows of their own"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.click ("Master");
            w.addEffect ("Loudness Meter");
            expect (w.isOnTop ("Loudness Meter"));
            const auto last = [&] { return w.saved().mixer.tracks[tracks::master].effects.back(); };
            auto scope = std::make_shared<LoudnessScope>();
            juce::Random random (5);
            for (size_t i = 0; i < 700; ++i)
            {
                const auto level = -16.0f + 6.0f * (float) std::sin ((double) i * 0.02);
                scope->history[i].shortTerm = level;
                scope->history[i].momentary = level + 3.0f * random.nextFloat();
                scope->history[i].peak = level + 13.0f;
                ++scope->spread[(size_t) ((level + 70.0f) * 10.0f)];
            }
            scope->count = 700;
            scope->set ({ -13.2f, -14.1f, -12.8f, 6.4f, -0.4f, -0.4f, -9.1f, -10.0f, -0.4f });
            auto* found = Window::find (*w.main, [] (juce::Component& c) { return dynamic_cast<LoudnessView*> (&c) != nullptr; });
            expect (found != nullptr);
            if (found != nullptr)
            {
                // The mixer gives it back its own at the next tick
                dynamic_cast<LoudnessView&> (*found).update (scope);
                w.picture ("loudness", true);
                dynamic_cast<LoudnessView&> (*found).update (scope);
                w.press ("Reset loudness");
                expect (scope->wantsReset.load());
            }
            w.click ("Restart on play");
            expect (last().values[loud::restart] == 0.0f);

            w.show ("Mixer");
            w.addEffect ("Tonal Balance");
            expect (w.isOnTop ("Tonal Balance") && w.isOpen ("Loudness Meter"), "both at once");
            found = Window::find (*w.main, [] (juce::Component& c) { return dynamic_cast<TonalView*> (&c) != nullptr; });
            expect (found != nullptr);
            if (found != nullptr)
            {
                auto& view = dynamic_cast<TonalView&> (*found);
                auto sound = std::make_unique<SoundScope>();
                view.update (sound.get());
                auto slow = 0.0f;
                std::vector<float> mix (8192);
                for (int turn = 0; turn < 20; ++turn)
                {
                    for (auto& x : mix)
                    {
                        slow += 0.02f * (random.nextFloat() - 0.5f - slow);
                        x = 1.5f * slow + 0.02f * (random.nextFloat() - 0.5f);
                    }
                    sound->write (mix.data(), mix.data(), (int) mix.size());
                    view.update (sound.get());
                }
                w.picture ("tonal-broad");
                w.click ("Fine");
                expect (last().values[tonal::view] == 1.0f);
                w.picture ("tonal-fine");
                w.press ("Solo High mid");
                expect (last().values[tonal::listen] == 3.0f);
                w.press ("Solo High mid");
                expect (last().values[tonal::listen] == 0.0f);
            }
        }

        if (group ("A synth's own effects: added, turned, moved, switched off, undone and saved"))
        {
            Window w { Project::fresh() };
            w.show ("Editor");
            w.click (w.titled ("Edit Synth 1"), { 20, 8 });
            w.click ("Sound");
            w.click ("Effects");
            const auto now = [&] { return w.saved().synths[0]; };
            auto& page = dynamic_cast<SynthEffects&> (w.titled ("Synth effects"));
            expect (page.isVisible());
            const EffectSettings comb (EffectType::comb), dirt (EffectType::distortion), eq (EffectType::dynamicEq);
            page.onEdit ([&] (SynthPatch& p) { p.effects = { comb, dirt, eq }; });
            w.wait();
            expect (now().effects.size() == 3 && w.has ("Comb Filter 1") && w.has ("Dynamic EQ 3"));
            w.drag (w.titled ("Ring 1"), { 28, 20 }, { 28, -200 });
            expect (now().effects[0].values[2] == 100.0f, juce::String (now().effects[0].values[2]));
            w.picture ("synth-effects");
            auto& row = w.titled ("Comb Filter 1");
            w.drag (row, { 90, 10 }, { 90, 10.0f + (float) (row.getHeight() + 4) });
            expect (now().effects[0].type == EffectType::distortion && now().effects[1].type == EffectType::comb, "dragged down one");
            w.click (w.titled ("Dynamic EQ 3"), { 90, 10 });
            expect (w.has ("Dynamic EQ curve"));
            w.picture ("synth-effects-eq");
            dynamic_cast<juce::Button&> (w.titled ("Distortion 1 on")).onClick();
            w.wait();
            expect (! now().effects[0].on && now().effects[1].on);
            w.press ("Every effect on");
            expect (! now().effectsOn);
            const auto played = w.saved().getPlayedMixer().tracks[tracks::firstSynth].effects;
            expect (played.size() == 3 && std::none_of (played.begin(), played.end(), [] (const EffectSettings& e) { return e.on; }));
            w.press ("Remove synth effect");
            expect (now().effects.size() == 2);
            w.key ('z', ctrl);
            expect (now().effects.size() == 3);
            w.click ("Effects");
            expect (! page.isVisible());
        }

        if (group ("Typing what you want: it's done, undone in one go, asked about or pointed out"))
        {
            Window w { Project::fresh() };
            const auto type = [&] (const char* text)
            {
                auto& box = dynamic_cast<juce::TextEditor&> (w.titled ("Ask Deadbeat"));
                box.setText (text);
                box.onReturnKey();
                w.wait();
            };
            const auto said = [&] { return w.has ("Answer") ? w.titled ("Answer").getDescription() : juce::String(); };
            const auto before = w.saved();
            type ("add a nasty riddim bass and put ott on it");
            auto now = w.saved();
            expect (now.song.tracks.size() == before.song.tracks.size() + 1, said());
            expect (now.mixer.tracks[(size_t) tracks::getChannel (now.song.tracks.back())].effects.size() == 1, said());
            w.picture ("ask-done");
            w.key ('z', ctrl);
            expect (w.saved().toJson() == before.toJson(), "one undo takes all of it back");

            type ("write some sad chords");
            now = w.saved();
            expect (std::any_of (now.song.patterns.begin(), now.song.patterns.end(), [] (const Pattern& p) { return ! p.notes.empty(); }), said());

            // Asking, and picking
            type ("put reverb on the xylophone");
            expect (said().isNotEmpty(), "says why not");
            w.picture ("ask-unsure");

            // A question opens the place and points
            type ("how do i sidechain?");
            expect (w.has ("Answer") && said().containsIgnoreCase ("sidechain"), said());
            w.picture ("ask-help");
            w.press ("Close answer");
            expect (! w.has ("Answer"));

            expect (dynamic_cast<juce::TextEditor&> (w.titled ("Ask Deadbeat")).isEmpty());

            // Whatever an answer talks about is there, and gets pointed at
            for (int t = 0; t < assistant::numTopics; ++t)
            {
                // Some need a clip or an effect to be open first, and the audio box is a window of its own
                using T = assistant::Topic;
                constexpr std::array later { T::monitor, T::latency, T::tempoLock, T::denoise, T::consolidate, T::split, T::linearPhase, T::targets, T::midSide, T::loop };
                if (std::find (later.begin(), later.end(), (T) t) != later.end())
                    continue;
                assistant::Request r;
                r.verb = assistant::Verb::help;
                r.topic = (assistant::Topic) t;
                r.sure = 1.0f;
                w.key (juce::KeyPress::escapeKey);
                w.main->carryOut ({ r });
                w.wait();
                const juce::String answer (assistant::HelpAnswer::get (r.topic).find);
                expect (w.has ("Answer") && (answer.isEmpty() || w.has ("Pointer")), "nothing called " + answer + " for " + assistant::HelpAnswer::get (r.topic).say);
            }

            type ("asdf qwerty zxcv");
            expect (said().isNotEmpty());
            type ("open the mixer");
            type ("");
            const auto bpm = w.saved().bpm;
            type ("set the tempo to 143");
            expect (w.saved().bpm == 143.0 && bpm != 143.0, said());
            type ("undo");
            expect (w.saved().bpm == bpm, "undo by asking");
        }

        if (group ("Tracks are renamed where their names are"))
        {
            Window w { Project::fresh() };
            const auto type = [&] (const char* name)
            {
                auto& box = dynamic_cast<juce::TextEditor&> (w.titled ("Name"));
                box.setText (name);
                box.onReturnKey();
                w.wait();
            };
            w.show ("Editor");
            w.drag (w.titled ("Edit Synth 1"), { 20, 8 }, { 20, 8 }, left, 2);
            type ("Bass");
            expect (w.has ("Edit Bass"));
            w.show ("Mixer");
            auto& name = w.button ("Bass");
            w.drag (name, { 10, 5 }, { 10, 5 }, left, 2);
            type ("Lead");
            expect (w.has ("Lead volume"));
            w.show ("Playlist");
            auto* pencil = Window::find (*w.main, [] (juce::Component& c) { return c.getTitle() == "Rename Lead"; });
            expect (pencil == nullptr, "only there with the mouse");
            auto* more = Window::find (*w.main, [] (juce::Component& c) { return c.getTitle() == "More for Lead"; });
            expect (more != nullptr);
            if (more != nullptr)
            {
                auto& head = *more->getParentComponent();
                const auto now = juce::Time::getCurrentTime();
                head.mouseEnter (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0, 0, 0, 0, 0, &head, &head, now, {}, now, 0, false));
                w.picture ("rename");
                w.press ("Rename Lead");
                type ("Growl");
            }
            auto p = w.saved();
            expect (p.song.tracks[1].name == "Growl" && w.has ("More for Growl"));
        }

        if (group ("The shaper: its curve drawn, shapers added, moved and split, and all of it undone"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.addEffect ("Shaper Cox");
            expect (w.has ("Shaper curve"), "it opens as soon as it's added");
            expect (w.isOnTop ("Shaper Cox") && w.isOpen ("Mixer") && ! w.window ("Mixer").isParentOf (&w.titled ("Shaper curve")), "in a window of its own");
            w.picture ("shaper-window");
            w.press ("Synth 1 channel");
            expect (w.has ("Shaper curve"), "choosing another track leaves it there");
            w.show ("Mixer");
            w.key (KeyPress::escapeKey);
            expect (! w.isOpen ("Mixer") && w.isOpen ("Shaper Cox"), "and so does closing the mixer");
            w.key ('z', ctrl);
            expect (! w.isOpen ("Shaper Cox"), "it goes when its effect does");
            w.key ('y', ctrl);
            w.show ("Mixer");
            w.press ("Drums 1 channel");
            w.press ("Open its window");
            expect (w.isOnTop ("Shaper Cox"));
            const auto now = [&]
            {
                for (const auto p = w.saved(); const auto& t : p.mixer.tracks)
                    for (const auto& e : t.effects)
                        if (e.type == EffectType::shaper)
                            return e.rack.get();
                return ShaperSettings();
            };
            const auto volume = [&] { const auto s = now(); const auto* u = s.find (ShaperKind::volume); return u != nullptr ? u->bands[ShaperUnit::middle].waves[0] : ShaperWave(); };
            auto& curve = dynamic_cast<ShaperCurve&> (w.titled ("Shaper curve"));
            expect (now().units.size() == 1 && curve.getHeight() > 200);
            w.picture ("shaper");

            // Points: made, moved on the grid, turned to a curve, bent between, and removed
            w.click ("Shapes");
            juce::PopupMenu::dismissAllActiveMenus();
            w.wait();
            curve.onChange ([] { ShaperWave flat; flat.points = { { 0.0f, 0.5f }, { 1.0f, 0.5f } }; return flat; }());
            w.wait();
            w.click (curve, curve.toScreen (0.26f, 0.9f));
            expect (volume().points.size() == 3 && std::abs (volume().points[1].x - 0.25f) < 1.0e-4f && std::abs (volume().points[1].y - 0.9f) < 0.01f, "a click adds a point on the grid");
            w.drag (curve, curve.toScreen (0.25f, 0.9f), curve.toScreen (0.51f, 0.2f));
            expect (volume().points.size() == 3 && std::abs (volume().points[1].x - 0.5f) < 1.0e-4f && std::abs (volume().points[1].y - 0.2f) < 0.01f, "dragging moves it");
            w.drag (curve, curve.toScreen (0.25f, 0.35f), curve.toScreen (0.25f, 0.25f));
            expect (volume().points.size() == 3 && std::abs (volume().at (0.25) - 0.25) < 0.02, "a dragged line goes through the mouse: " + juce::String (volume().at (0.25)));
            w.click (curve, curve.toScreen (0.5f, 0.2f), left | juce::ModifierKeys::shiftModifier);
            expect (volume().points[1].soft, "shift-click smooths a corner");
            w.picture ("shaper-bent");
            w.drag (curve, curve.toScreen (0.5f, 0.2f), curve.toScreen (0.5f, 0.2f), left, 2);
            expect (volume().points.size() == 2, "a double-click removes it");
            w.key ('z', ctrl);
            expect (volume().points.size() == 3);
            w.drag (curve, curve.toScreen (0.4f, 0.05f), curve.toScreen (0.6f, 0.36f));
            w.key (KeyPress::deleteKey);
            expect (volume().points.size() == 2, "a box around it and Delete remove it too");

            // Drawing with a pen
            w.click ("Steps");
            w.drag (curve, curve.toScreen (0.01f, 0.8f), curve.toScreen (0.24f, 0.8f));
            for (const auto& [x, y] : { std::pair (0.1, 0.8), { 0.2, 0.8 }, { 0.3, 0.5 } })
                expectWithinAbsoluteError (volume().at (x), y, 0.02);
            w.key ('z', ctrl);
            expect (volume().points.size() == 2, "a whole stroke is one undo");
            w.click ("Points");

            // The knob for the whole curve goes there and back without losing its shape
            auto& height = dynamic_cast<juce::Slider&> (w.titled ("Volume height"));
            height.setValue (0.8, juce::sendNotificationSync);
            expectWithinAbsoluteError (volume().at (0.5), 0.8, 0.01);

            // Splitting off the lows copies what was there
            dynamic_cast<juce::Slider&> (w.titled ("Low band up to")).setValue (150.0, juce::sendNotificationSync);
            w.wait();
            expect (w.has ("Solo this band") && now().units[0].hasLow());
            expectWithinAbsoluteError (now().units[0].bands[ShaperUnit::low].waves[0].at (0.5), 0.8, 0.01);
            w.click ("Low");
            w.press ("Solo this band");
            expectEquals (now().units[0].solo, (int) ShaperUnit::low);

            // More of them, in another order
            auto s = now();
            for (int k = 1; k < numShaperKinds; ++k)
                s.units.emplace_back ((ShaperKind) k);
            auto p = w.saved();
            for (auto& t : p.mixer.tracks)
                for (auto& e : t.effects)
                    if (e.type == EffectType::shaper)
                        e.rack.set (s);
            Window w2 { p };
            w2.show ("Mixer");
            w2.press ("Open its window");
            const auto order = [&]
            {
                juce::StringArray all;
                for (const auto p = w2.saved(); const auto& t : p.mixer.tracks)
                    for (const auto& e : t.effects)
                        for (const auto& u : e.rack.get().units)
                            all.add (ShaperInfo::get (u.kind).key);
                return all.joinIntoString (" ");
            };
            expect (order().startsWith ("volume time filter"), order());
            auto& first = w2.titled ("Volume shaper");
            const auto middle = first.getLocalBounds().getCentre().toFloat();
            w2.drag (first, middle, middle.translated ((float) first.getWidth() * 2.2f, 0.0f));
            expect (order().startsWith ("time filter volume"), order());
            for (int k = 0; k < numShaperKinds; ++k)
            {
                const auto& info = ShaperInfo::get ((ShaperKind) k);
                w2.press (juce::String (info.name) + " shaper");
                w2.picture ("shaper-" + juce::String (info.key));
            }
            w2.press ("Next preset");
            expectEquals (order(), juce::String ("volume"), "starts at the first preset, Sidechain");
            for (int i = 0; i < 4; ++i)
                w2.press ("Next preset");
            expectEquals (order(), juce::String ("filter drive volume"), "French pump");
            w2.picture ("shaper-preset");
            w2.press ("Previous preset");
            expectEquals (order(), juce::String ("volume"));
            for (int i = 0; i < 6; ++i)
                w2.key ('z', juce::ModifierKeys::commandModifier);
            expect (order().startsWith ("time filter volume"), "undo brings back what was there: " + order());
            auto& pop = w2.window ("Shaper Cox");
            pop.setSize (980, 434);
            w2.press ("Filter shaper");
            for (const auto* text : { "Play once", "Snap", "Arch", "+ Add shaper", "Presets" })
                expect (w2.button (text).getWidth() >= getButtonWidth (text), juce::String (text) + " fits in the smallest window");
            w2.picture ("shaper-small");
            w2.press (juce::String (ShaperInfo::get ((ShaperKind) (numShaperKinds - 1)).name) + " shaper");
            w2.press ("Remove shaper");
            w2.wait();
            expect (! w2.has (juce::String (ShaperInfo::get ((ShaperKind) (numShaperKinds - 1)).name) + " shaper"));
            w2.key (KeyPress::escapeKey);
            expect (! w2.has ("Shaper curve") && w2.isOnTop ("Mixer"), "Esc goes back to the mixer");
        }

        if (group ("Changing one clip leaves its copy alone"))
        {
            Window w { basic() };
            w.click ("Kick step 1");
            w.show ("Playlist");
            const List list { w.titled ("Song") };
            w.click (list.line, list.at (1, 0));
            w.show ("Playlist");
            w.key ('d', ctrl);
            w.drag (list.line, list.at (5, 0), list.at (5, 0), left, 2);
            expect (w.isOnTop ("Editor") && w.button ("Kick step 1").getToggleState());
            w.click ("Snare step 5");
            const auto p = w.saved();
            expect (on (p, 0, 1).hasHit (0, 0) && on (p, 0, 1).hasHit (1, 4));
            expect (on (p, 0, 0).hasHit (0, 0) && ! on (p, 0, 0).hasHit (1, 4));
        }

        if (group ("The editor: every sound one click away, its notes or its sound"))
        {
            Window w { Project::fresh() };
            const auto isLit = [&] (const juce::String& title) { return dynamic_cast<juce::Button&> (w.titled (title)).getToggleState(); };
            expect (w.isOnTop ("Editor") && w.has ("Kick step 1") && isLit ("Edit Drums 1") && isLit ("What it plays"));
            w.press ("Edit Synth 1");
            expect (w.has ("Notes") && ! w.has ("Kick step 1") && isLit ("Edit Synth 1") && ! isLit ("Edit Drums 1"));
            w.press ("How it sounds");
            expect (w.has ("Keyboard") && ! w.has ("Notes") && w.has ("Next patch"));
            w.press ("Edit Drums 1");                                        // stays on the sound side
            expect (w.has ("Kick step 1") && w.has ("Genres") && ! w.has ("Keyboard") && ! w.has ("Next patch"));
            w.press ("What it plays");
            expect (w.has ("Kick step 1") && ! w.has ("Genres"));
            w.press ("Edit Synth 1");
            expect (w.has ("Notes"));

            // Going to another sound keeps the place in the song
            w.press ("Edit Drums 1");
            w.press ("New clip");
            w.press ("Edit Synth 1");
            expect (! w.has ("Next clip") || dynamic_cast<juce::Button&> (w.titled ("Choose clip")).getButtonText() == "Bars 1-4");
            w.press ("New clip");
            w.press ("Edit Drums 1");
            expectEquals (dynamic_cast<juce::Button&> (w.titled ("Choose clip")).getButtonText(), juce::String ("Bars 5-8"));

            // A sound with nothing in the song offers to start
            w.show ("Playlist");
            const List list { w.titled ("Song") };
            w.drag (list.line, list.at (1, 1), list.at (6, 1), right);
            w.show ("Editor");
            w.press ("Edit Synth 1");
            expect (! w.has ("Notes"));
            w.picture ("no-clips");
            w.click ("Start one at bar 5");
            expect (w.has ("Notes") && clips (w.saved()).contains ("1:64+64"), clips (w.saved()));
        }

        if (group ("Clip mode loops this part of the song with every sound in it"))
        {
            auto start = basic();
            start.song.addClip (start.song.tracks[1].id, 64, 64);
            Window w { start };
            auto& engine = w.main->getEngine();
            engine.prepare (48000.0);
            std::vector<float> l (512), r (512);
            float* outs[] { l.data(), r.data() };
            const auto getLength = [&] { engine.render (nullptr, 0, outs, 2, 512); return engine.transport.getLengthBeats(); };
            w.show ("Editor");
            expectEquals (getLength(), 16.0);
            w.press ("Edit Synth 1");
            w.press ("Next clip");
            w.click ("Song");
            expectEquals (getLength(), 32.0);
            w.click ("Clip");
            expectEquals (getLength(), 16.0);

            // Clicking bar 6 on the piano roll of a clip at bar 5 starts from its second bar
            Window::findAs<PianoRollView> (*w.main).onSeek (16.0);
            w.wait();
            engine.render (nullptr, 0, outs, 2, 512);
            expectEquals (engine.transport.getBeat(), 4.0);
        }

        if (group ("Windows: open, come to the front, move, resize, fill and close"))
        {
            Window w { Project::fresh() };
            expect (w.isOpen ("Playlist") && w.window ("Playlist").isFilled() && w.isOpen ("Editor") && w.has ("Kick step 1") && ! w.isOpen ("Mixer"), "opens on the drums, over the playlist");
            w.picture ("fresh");
            for (const auto* title : { "Choose clip", "Fill Editor", "Close Editor", "Show Mixer" })
                expect (w.main->getLocalBounds().contains (w.main->getLocalArea (&w.titled (title), w.titled (title).getLocalBounds())) && w.titled (title).getParentComponent()->getLocalBounds().contains (w.titled (title).getBounds()), title);

            // The buttons and keys: open, bring to the front, then close
            w.press ("Show Mixer");
            expect (w.isOnTop ("Mixer") && w.isOpen ("Editor"));
            w.press ("Show Editor");
            expect (w.isOnTop ("Editor") && w.isOpen ("Mixer"));
            w.press ("Show Editor");
            expect (! w.isOpen ("Editor") && w.isOnTop ("Mixer"));
            w.press ("Show Mixer");
            expect (! w.isOpen ("Mixer"), "one press is enough");
            for (const auto& [code, title] : { std::pair (KeyPress::F6Key, "Editor"), { KeyPress::F9Key, "Mixer" }, { KeyPress::F5Key, "Playlist" }, { KeyPress::F7Key, "Editor" }, { KeyPress::F9Key, "Mixer" }, { KeyPress::F8Key, "Editor" } })
            {
                w.key (code);
                expect (w.isOnTop (title), title);
            }
            expect (w.has ("Genres"), "a drum machine has two sides as well");
            w.press ("Edit Synth 1");
            expect (w.has ("Keyboard"));
            w.key (KeyPress::F7Key);
            expect (w.has ("Notes"));
            w.press ("Edit Drums 1");
            w.show ("Mixer");

            // Clicking in one brings it forward. The playlist fills the desk, so it stays behind and covers nothing.
            w.touch (w.titled ("Kick"));
            expect (w.isOnTop ("Editor"));
            w.touch (w.titled ("Song"));
            expect (w.isOnTop ("Editor"));
            w.press ("Close Mixer");
            expect (! w.isOpen ("Mixer") && w.isOpen ("Editor"));

            auto& drums = w.window ("Editor");
            const auto before = drums.getBounds();
            w.drag (drums, { 200, 15 }, { 260, -25 });
            expect (drums.getPosition() != before.getPosition() && drums.getWidth() == before.getWidth());
            w.drag (drums, { 200, 15 }, { 9000, -9000 });
            expect (drums.getParentComponent()->getLocalBounds().contains (drums.getBounds()), "can't be lost off the edge");
            w.press ("Fill Editor");
            expect (drums.isFilled() && drums.getBounds() == drums.getParentComponent()->getLocalBounds());
            const auto filled = drums.getBounds();
            w.drag (drums, { 200, 15 }, { 260, 95 });
            expect (drums.getBounds() == filled);
            w.press ("Fill Editor");
            expect (! drums.isFilled() && drums.getWidth() == before.getWidth());
            for (auto* edge : drums.getChildren())
                if (dynamic_cast<juce::ResizableBorderComponent*> (edge) != nullptr)
                {
                    const auto low = drums.getBounds();
                    w.drag (*edge, { 2.0f, (float) low.getHeight() * 0.5f }, { 42.0f, (float) low.getHeight() * 0.5f });
                    expectEquals (drums.getWidth(), low.getWidth() - 40);
                    w.drag (*edge, { 2.0f, (float) low.getHeight() * 0.5f }, { 2000.0f, (float) low.getHeight() * 0.5f });
                    expect (drums.getWidth() >= 640 + EditorView::listWidth);
                }

            // They're where they were left after the window changes size
            const auto put = drums.getBounds();
            w.main->setSize (1500, 950);
            w.wait();
            expect (drums.getBounds() == put);
            w.main->setSize (1440, 900);
            w.touch (w.titled ("Kick"));
            w.key (KeyPress::escapeKey);
            expect (! w.isOpen ("Editor") && w.isOpen ("Playlist"));
        }

        if (group ("The title bar: Deadbeat's own colours, and it still acts like a window"))
        {
            Window w { Project::fresh() };
            juce::DocumentWindow window ("My song - Deadbeat", theme::back, juce::DocumentWindow::allButtons, false);     // never on the screen
            theme::frame (window);
            window.setContentNonOwned (w.main.get(), true);
            window.setResizable (true, false);
            w.wait();
            expect (window.getTitleBarHeight() == theme::titleBarHeight && window.getHeight() >= w.main->getHeight() + theme::titleBarHeight);

            const auto image = window.createComponentSnapshot (window.getLocalBounds());
            const auto colour = image.getPixelAt (window.getWidth() / 2, 16);
            expect (colour == theme::back, colour.toString());
            auto lit = 0;
            for (int x = 30; x < 160; ++x)
                for (int y = 8; y < 32; ++y)
                    lit += image.getPixelAt (x, y).getBrightness() > 0.4f;
            expect (lit > 100, "the song's name is there");
            if (pictures != juce::File())
            {
                juce::FileOutputStream out (pictures.getChildFile ("title-bar.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (image, out);
            }

            using Kind = juce::Component::WindowControlKind;
            const auto width = (float) window.getWidth(), height = (float) window.getHeight();
            expect (window.findControlAtPoint ({ 400.0f, 18.0f }) == Kind::caption);
            for (const auto& [control, x] : { std::pair (window.getCloseButton(), 25), { window.getMaximiseButton(), 72 }, { window.getMinimiseButton(), 118 } })
                expect (control != nullptr && control->getBounds().contains (window.getWidth() - x, 18));     // Windows is told about these only when there's a real window
            expect (window.findControlAtPoint ({ 400.0f, height * 0.5f }) == Kind::client);
            expect (window.findControlAtPoint ({ 1.0f, height * 0.5f }) == Kind::sizeLeft && window.findControlAtPoint ({ width - 1.0f, height - 1.0f }) == Kind::sizeBottomRight);
            window.clearContentComponent();

            juce::DocumentWindow real ("Edges", theme::back, juce::DocumentWindow::allButtons, true);     // a real window, but never shown
            theme::frame (real);
            theme::drawSteadily (real);
            int dark = 0;
            DwmGetWindowAttribute (real.getPeer()->getNativeHandle(), 20, &dark, sizeof (dark));
            expect (dark != 0, "no white line down the sides");
        }

        if (group ("Sounds: added, renamed on the mixer too, and removed"))
        {
            Window w { Project::fresh() };
            w.main->addTrack (Pattern::Kind::drums);
            w.click ("Kick step 1");
            expect (dynamic_cast<juce::Button&> (w.titled ("Edit Drums 2")).getToggleState());
            w.main->addTrack (Pattern::Kind::notes, SynthPatch::factory ("Broke Choir"));
            expect (w.isOnTop ("Editor") && w.has ("Notes") && w.has ("Edit Synth 2"));
            auto p = w.saved();
            expectEquals (p.synths[1].name, juce::String ("Broke Choir"));
            expect (on (p, 2).hasHit (0, 0) && ! on (p, 0).hasHit (0, 0), "two drum machines, each with its own beat");

            const Roll roll { w.titled ("Notes") };
            w.click (roll.grid, roll.at (0, 60));
            expect (notes (w.saved(), 3) == "C5@0+4" && notes (w.saved(), 1).isEmpty());

            w.main->addTrack (Pattern::Kind::audio);
            expect (w.isOnTop ("Editor") && w.has ("Microphone") && ! w.has ("What it plays"));
            w.picture ("audio-empty");

            // Taking away what's being edited goes to another
            w.key ('z', ctrl);
            w.wait();
            expect (! w.has ("Microphone") && ! w.has ("Edit Audio 1") && w.isOpen ("Editor"));
            w.press ("Show Mixer");
            expect (w.has ("Drums 2 volume") && ! w.has ("Drums 1 kick volume"));
            w.click ("Show every drum");
            expect (w.has ("Drums 1 kick volume") && w.has ("Drums 2 hat volume"));
            expect (w.titled ("Drums 2 hat channel").isVisible() && dynamic_cast<juce::Button&> (w.titled ("Drums 2 hat channel")).getButtonText() == "Hat");
            w.picture ("mixer-drums");

            w.press ("Edit Drums 1");

            // As many as there can be, then no more
            for (int i = 0; i < maxSynths; ++i)
                w.main->addTrack (Pattern::Kind::notes);
            expectEquals ((int) w.saved().synths.size(), maxSynths);
            w.picture ("many-sounds");
            expect (Window::find (*w.main, [] (juce::Component& c) { return dynamic_cast<juce::TooltipWindow*> (&c) != nullptr; }) == nullptr, "nothing pops up");
        }

        if (group ("Recording notes, and the first press of Record shows the mic"))
        {
            Window w { Project::fresh() };
            w.press ("Edit Synth 1");
            w.key (KeyPress::F8Key);
            w.click ("Record");
            w.key ('d');
            w.click ("Record");
            expectEquals (notes (w.saved(), 1), juce::String ("E4@0+1"));
            w.key ('z', ctrl);
            expectEquals (notes (w.saved(), 1), juce::String());

            w.press ("Edit Drums 1");
            w.click ("Record");
            expect (w.isOnTop ("Editor") && w.has ("Microphone") && w.saved().song.tracks.size() == 3);
        }

        if (group ("On the playlist, clips open what they play and names open the instrument"))
        {
            Window w { basic() };
            w.show ("Playlist");
            w.press ("Close Editor");
            const List list { w.titled ("Song") };
            const auto isChosen = [&] (const juce::String& title) { return dynamic_cast<juce::Button&> (w.titled ("Edit " + title)).getToggleState(); };

            // Dragging one only moves it
            w.drag (list.line, list.at (1, 3), list.at (5, 3));
            expect (! w.isOpen ("Editor") && clips (w.saved()).contains ("3:64+64"), clips (w.saved()));
            w.key ('z', ctrl);

            // One click only highlights it, and two open it
            const auto open = [&] (float bar, int row) { w.drag (list.line, list.at (bar, row), list.at (bar, row), left, 2); };
            w.click (list.line, list.at (1, 3));
            expect (! w.isOpen ("Editor") && w.button ("Split").isEnabled());
            open (1, 3);
            expect (w.isOnTop ("Editor") && w.has ("Notes") && isChosen ("Synth 3"));
            auto& grid = w.titled ("Notes");
            auto& window = w.window ("Editor");
            const auto over = window.getLocalPoint (&grid, grid.getLocalBounds().getCentre());
            expect (window.getComponentAt (over) != &grid);
            w.wait (juce::MouseEvent::getDoubleClickTimeout() + 100);
            expect (window.getComponentAt (over) == &grid);

            // Whichever side was open before
            const auto clickName = [&] (const juce::String& title) { w.click (w.titled (title + " track"), { 20.0f, 20.0f }); };
            clickName ("Synth 1");
            expect (w.isOnTop ("Editor") && w.has ("Keyboard") && ! w.has ("Notes") && isChosen ("Synth 1"));
            open (1, 2);
            expect (w.has ("Notes") && ! w.has ("Keyboard") && isChosen ("Synth 2"));
            clickName ("Synth 2");
            expect (w.has ("Keyboard") && isChosen ("Synth 2"));
            open (1, 0);
            expect (w.has ("Kick step 1") && ! w.has ("Genres"));
            clickName ("Synth 1");
            clickName ("Drums 1");
            expect (w.has ("Kick step 1") && ! w.has ("Genres") && isChosen ("Drums 1"));
            w.press ("Close Editor");
            clickName ("Synth 3");
            expect (w.isOnTop ("Editor") && w.has ("Keyboard"));

            w.click (list.line, list.at (1, 0));
            w.show ("Playlist");
            w.key (KeyPress::deleteKey);
            expectEquals (clips (w.saved()), juce::String ("1:0+64, 2:0+64, 3:0+64"));

            // On an empty place, one click starts a clip and two open it
            w.press ("Close Editor");
            w.click (list.line, list.at (9.5, 2));
            expect (! w.isOpen ("Editor") && clips (w.saved()).contains ("2:144+64"), clips (w.saved()));
            open (9.5, 2);
            expect (w.isOnTop ("Editor") && w.has ("Notes"));
        }

        if (group ("Clicking a drum lists the sounds it could have"))
        {
            const auto packs = juce::File::createTempFile ("packs");
            for (const auto* sound : { "HIPHOP/KICKS/zz boom.wav", "HIPHOP/KICKS/aa thud.wav", "HOUSE/HATS/tick.wav" })
            {
                const auto file = packs.getChildFile (sound);
                file.getParentDirectory().createDirectory();
                std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
                auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
                juce::AudioBuffer<float> wave (1, 2000);
                wave.clear();
                wave.setSample (0, 3, 0.5f);
                writer->writeFromAudioSampleBuffer (wave, 0, wave.getNumSamples());
            }
            {
                Window w (Project::fresh(), packs);
                w.wait (500);
                expect (! w.has ("Genres"));
                w.click ("Kick");
                expect (w.has ("Genres") && w.has ("Kick step 1"), "beside the drums");
                const auto list = [&] (const char* which) -> juce::ListBoxModel& { return *dynamic_cast<juce::ListBox&> (w.titled (which)).getListBoxModel(); };
                const auto names = [&] (const char* which) { juce::StringArray all; for (int i = 0; i < list (which).getNumRows(); ++i) all.add (list (which).getNameForRow (i)); return all.joinIntoString (", "); };
                const auto twice = [&] (int row)
                {
                    auto& box = dynamic_cast<juce::ListBox&> (w.titled ("Sounds"));
                    box.selectRow (row);
                    list ("Sounds").listBoxItemDoubleClicked (row, juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0, 0, 0, 0, 0, &box, &box, {}, {}, {}, 2, false));
                    w.wait (300);
                };
                expectEquals (names ("Genres"), juce::String ("All genres, Hip hop, House"));
                expectEquals (names ("Types"), juce::String ("All drums, Kicks, Hats"));
                expectEquals (names ("Sounds"), juce::String ("Hip hop kick 1, Hip hop kick 2"));
                twice (1);
                expectEquals (juce::File (w.saved().kits[0][0].path).getFileName(), juce::String ("zz boom.wav"));
                expect (w.has ("Genres") && names ("Sounds") == "Hip hop kick 1, Hip hop kick 2", "stays, to try another");
                w.picture ("sounds");

                // Another drum shows its own
                w.click ("Hat");
                expectEquals (names ("Sounds"), juce::String ("House hat 1"));
                twice (0);
                auto p = w.saved();
                expect (juce::File (p.kits[0][3].path).getFileName() == "tick.wav" && juce::File (p.kits[0][0].path).getFileName() == "zz boom.wav");
                dynamic_cast<juce::ListBox&> (w.titled ("Genres")).selectRow (1);
                w.wait();
                expectEquals (names ("Sounds"), juce::String ("Hip hop kick 1, Hip hop kick 2"));
                auto& search = dynamic_cast<juce::TextEditor&> (w.titled ("Search"));
                search.setText ("kick 2");
                w.wait();
                expectEquals (names ("Sounds"), juce::String ("Hip hop kick 2"));

                // How it plays is on the other tab
                w.press ("Edit drum sound");
                expect (! w.has ("Genres") && w.titled ("Drum waveform").getHeight() < 100, w.titled ("Drum waveform").getBounds().toString());
                const auto turn = [&] (const char* name, double to) { dynamic_cast<juce::Slider&> (w.titled (name)).setValue (to, juce::sendNotificationSync); w.wait(); };
                turn ("Pitch", 3.0);
                turn ("Reverb", 50.0);
                turn ("Decay", 200.0);
                w.click ("Reverse");
                w.wait (400);
                w.picture ("sampler");
                auto pad = w.saved().kits[0][3];
                expectWithinAbsoluteError (pad.pitch, 3.0, 0.01);
                expect (pad.isShaped() && pad.shape[SoundShape::room] == 50.0f && pad.shape[SoundShape::decay] == 200.0f && pad.reverse);
                for (const auto* knob : { "Volume", "Fade out", "Cutoff", "Boost", "Ring", "Group" })
                    expect (w.titled (knob).getWidth() >= 40 && w.titled (knob).getBottom() <= w.titled (knob).getParentHeight(), knob);
                w.press ("Reset drum");
                expect (! w.saved().kits[0][3].isShaped() && w.saved().kits[0][3].path == pad.path);
                w.press ("Drum sounds list");
                expect (w.has ("Genres"));
                w.click ("Hat");                          // the drum it's on, so it goes away, and comes back
                expect (! w.has ("Genres") && w.has ("Kick step 1"));
                w.click ("Hat");
                expect (w.has ("Genres"));
                w.press ("Close drum sounds");
                expect (! w.has ("Genres") && ! w.has ("Close drum sounds"));
                w.click ("Kick");
                expect (w.has ("Genres"));
                w.press ("What it plays");
                expect (! w.has ("Genres") && w.has ("Kick step 1"));
            }
            packs.deleteRecursively();                      // made just for this test
        }

        if (group ("Drum patterns by genre, straight into the beat"))
        {
            Window w { basic() };
            w.press ("Edit Drums 1");
            if (juce::Desktop::getMousePosition().x < 850)    // a menu follows the real mouse if that's over it, so it opens on the other side
                w.main->setTopLeftPosition (700, 0);
            w.press ("Drum patterns");
            auto* menu = juce::Component::getCurrentlyModalComponent();
            expect (menu != nullptr);
            if (menu != nullptr)
            {
                for (const auto key : { juce::KeyPress::downKey, juce::KeyPress::rightKey })
                    menu->keyPressed (juce::KeyPress (key));
                auto& desktop = juce::Desktop::getInstance();      // the genre's own menu is the newest window
                auto* beats = desktop.getComponent (desktop.getNumComponents() - 1);
                expect (beats != nullptr && beats != menu);
                if (beats != nullptr)
                    beats->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                w.wait (300);
            }
            const auto p = w.saved();
            const auto rows = DrumGenre::all()[0].patterns[0].getRows();
            const auto& made = *p.song.find (p.song.clips[0].pattern);
            for (int i = 0; i < made.bars * 16; ++i)
                expect (made.getHit (0, i) == rows[0].get (i % 16) && made.getHit (3, i) == rows[3].get (i % 16));
            w.picture ("beat");
            w.key ('z', ctrl);
            const auto undone = w.saved();                // where it has another number
            expect (undone.song.find (undone.song.clips[0].pattern)->rows != made.rows);
        }

        if (group ("Drum tools: the arrows, Randomize and Swing"))
        {
            Window w { basic() };
            w.press ("Edit Drums 1");
            const auto beat = [&] { const auto p = w.saved(); return *p.song.find (p.song.clips[0].pattern); };
            const auto name = [&] { return dynamic_cast<juce::Button&> (w.titled ("Drum patterns")).getButtonText(); };
            const auto& all = DrumChoice::all();
            for (const auto wanted : { 0, 1, 2 })
            {
                w.press ("Next pattern");
                expect (DrumChoice::find (beat()) == wanted && name() == all[(size_t) wanted].getName(), name());
            }
            w.picture ("drum-tools");
            w.press ("Previous pattern");
            expect (DrumChoice::find (beat()) == 1);

            // A changed one is nobody's, and the arrows carry on from where they were
            w.click ("Perc step 2");
            expect (name() == "Patterns");
            w.press ("Next pattern");
            expect (DrumChoice::find (beat()) == 2);
            for (int i = 0; i < 3; ++i)
                w.press ("Previous pattern");
            expect (DrumChoice::find (beat()) == (int) all.size() - 1, "round to the last");

            auto last = beat().rows;
            for (int i = 0; i < 5; ++i)
            {
                w.click ("Randomize");
                expect (beat().rows != last && name() == "Patterns");
                last = beat().rows;
            }
            w.key ('z', ctrl);
            expect (beat().rows != last);

            dynamic_cast<juce::Slider&> (w.titled ("Swing")).setValue (60.0, juce::sendNotificationSync);
            w.wait();
            expect (w.saved().song.tracks[0].swing == 60);
            w.picture ("drum-swing");
            w.key ('z', ctrl);
            expect (w.saved().song.tracks[0].swing == 0 && dynamic_cast<juce::Slider&> (w.titled ("Swing")).getValue() == 0.0);
        }

        if (group ("The synth: knobs, pictures, links, tabs, patches and undo"))
        {
            Window w { basic() };
            w.press ("Edit Synth 1");
            w.key (KeyPress::F8Key);
            const auto now = [&] (int synth = 0) { return w.saved().synths[(size_t) synth]; };
            for (const auto perNote : { true, false, true })
            {
                w.press (perNote ? "LFO trigger" : "LFO free");
                expect (now().lfos[0].perNote == perNote);
            }
            w.picture ("lfo-modes");
            w.press ("LFO free");
            const auto centre = [] (juce::Component& c) { return c.getLocalBounds().getCentre().toFloat(); };
            const auto between = [&] (juce::Component& from, juce::Component& to) { return from.getLocalPoint (&to, centre (to)); };
            const auto before = now();
            expectEquals (before.name, juce::String ("Rent Money"));

            // Turning a knob, all in one undo
            auto& level = w.titled ("Osc 2 level");
            w.drag (level, { 28, 20 }, { 28, 37 });
            expectWithinAbsoluteError (now().values[param::osc (1, param::level)], before.values[param::osc (1, param::level)] - 0.1f, 0.01f);
            w.key ('z', ctrl);
            expect (now() == before);

            // Linking by dragging, then by clicking, and never twice
            auto& link = w.titled ("Link LFO 1");
            w.drag (link, centre (link), between (link, level));
            expect (now().links.back() == Link { source::lfos, param::osc (1, param::level), 0.3f });
            // Its amount is on the knob: drag the badge, and right-click it to take the link away
            {
                auto& linked = dynamic_cast<SynthKnob&> (level);
                const auto badge = linked.getBadge (0).getCentre();
                w.drag (level, badge, badge.translated (0.0f, -20.0f));
                expectWithinAbsoluteError (now().links.back().amount, 0.45f, 0.021f);
                expect (now().values == before.values, "the knob itself stays put");
                w.picture ("synth-amount");
                w.drag (level, badge, badge.translated (0.0f, 200.0f));
                expectEquals (now().links.back().amount, -1.0f);
                w.key ('z', ctrl);
                w.key ('z', ctrl);
                expectWithinAbsoluteError (now().links.back().amount, 0.3f, 0.001f);
                w.drag (level, badge, badge, juce::ModifierKeys::rightButtonModifier);
                expectEquals (now().links.size(), before.links.size());
                w.key ('z', ctrl);
                expectEquals (now().links.size(), before.links.size() + 1);
            }
            w.click (link, centre (link));
            w.picture ("synth-linking");
            w.click (level, centre (level));
            expectEquals (now().links.size(), before.links.size() + 1);
            w.click (link, centre (link));
            w.click (w.titled ("LFO 1 rate"), { 28, 20 });                    // it can't move itself
            expectEquals (now().links.size(), before.links.size() + 1);
            w.click (link, centre (link));
            w.key (KeyPress::escapeKey);
            w.drag (level, { 28, 20 }, { 28, 20 });
            expectEquals (now().links.size(), before.links.size() + 1);
            w.drag (link, centre (link), { -5.0f, 60.0f });                   // dropped on nothing
            auto& wheelLink = w.titled ("Link Mod wheel");
            auto& cutoff = w.titled ("Filter 1 cutoff");
            w.drag (wheelLink, centre (wheelLink), between (wheelLink, cutoff));
            expect (now().links.back() == Link { source::wheel, param::filter (0, param::cutoff), 0.3f });
            auto& amount = w.titled ("Mod wheel to Filter 1 cutoff");
            w.drag (amount, centre (amount), { 5.0f, 10.0f });
            expectEquals (now().links.back().amount, -1.0f);
            auto& remove = dynamic_cast<juce::Button&> (w.titled ("Remove Mod wheel to Filter 1 cutoff"));
            remove.onClick();
            w.wait();
            expectEquals (now().links.size(), before.links.size() + 1);

            // Tabs point the same knobs somewhere else
            dynamic_cast<juce::Button&> (w.titled ("Envelope 3")).onClick();
            dynamic_cast<juce::Button&> (w.titled ("Filter 2")).onClick();
            w.drag (w.titled ("Env 3 sustain"), { 28, 20 }, { 28, -200 });
            w.drag (w.titled ("Filter 2 reso"), { 28, 20 }, { 28, -200 });
            expectEquals (now().values[param::env (2, param::sustain)], 1.0f);
            expectEquals (now().values[param::filter (1, param::reso)], 1.0f);
            dynamic_cast<juce::ToggleButton&> (w.titled ("Filter on")).triggerClick();
            w.wait();
            dynamic_cast<juce::ComboBox&> (w.titled ("Filter type")).setSelectedId (FilterType::combPlus + 1);
            w.wait();
            expect (now().on[SynthPatch::filter2] && now().filter[1] == FilterType::combPlus && now().filter[0] == before.filter[0] && now().values[param::filter (1, param::follow)] == 1.0f);
            w.picture ("synth-comb");

            // Pictures
            auto& curve = w.titled ("Filter curve");
            w.click (curve, centre (curve));
            expectWithinAbsoluteError (now().values[param::filter (1, param::cutoff)], 0.5f, 0.01f);
            auto& lfo = w.titled ("LFO shape");
            const auto width = (float) lfo.getWidth(), height = (float) lfo.getHeight();
            w.drag (lfo, { width * 0.25f, height * 0.2f }, { width * 0.9f, height - 8.0f });
            auto points = now().lfos[0].points;
            expect (points.size() == 4 && points[1].x == points[2].x && points[1].y < 0.01f, "stops at the next point");
            w.click (lfo, { width * 0.5f, height - 8.0f }, right);
            expectEquals ((int) now().lfos[0].points.size(), 3);
            w.click (lfo, { 2.0f, height - 8.0f }, right);
            expectEquals ((int) now().lfos[0].points.size(), 3);
            w.click ("Smooth");
            expect (now().lfos[0].smooth != before.lfos[0].smooth);
            auto& env = w.titled ("Envelope shape");
            w.drag (env, { 12.0f, 10.0f }, { (float) env.getWidth(), 10.0f });
            expectEquals (now().values[param::env (2, param::attack)], 1.0f);

            // Patches
            w.press ("Next patch");
            expectEquals (now().name, SynthPatch::groups()[1].patches[1].name);
            w.key ('z', ctrl);
            expectEquals (now().name, juce::String ("Rent Money"));
            w.main->addTrack (Pattern::Kind::notes);
            w.key (KeyPress::F8Key);
            w.drag (w.titled ("Volume"), { 28, 20 }, { 28, 200 });
            expectEquals (now (3).name, juce::String ("Blank"));              // as every new synth is
            expect (now (3).values[param::volume] == 0.0f && now().values[param::volume] == before.values[param::volume] && w.has ("Edit Synth 4"));
            w.click ("Save as new");
            auto& box = dynamic_cast<juce::TextEditor&> (w.titled ("Name"));
            box.setText ("Eviction");
            box.keyPressed (KeyPress (KeyPress::returnKey));
            w.wait();
            expectEquals (now (3).name, juce::String ("Eviction"));
            expect (SynthPatch::fromVar (juce::JSON::parse (w.patches.getChildFile ("Eviction.deadpatch"))) == now (3));
            w.press ("Next patch");
            expectEquals (now (3).name, juce::String ("Blank"));              // round to the start
            w.press ("Previous patch");
            expectEquals (now (3).values[param::volume], 0.0f);
        }

        if (group ("Your own wavetables: in the menus, stepped through, undone, and missing"))
        {
            Window w { Project::fresh() };
            const auto make = [&] (const juce::String& table, int frames)
            {
                const auto file = w.tables.getChildFile (table + ".wav");
                file.create();
                juce::AudioBuffer<float> audio (1, frames * 2048);
                for (int i = 0; i < audio.getNumSamples(); ++i)
                    audio.setSample (0, i, std::sin (juce::MathConstants<float>::twoPi * (float) (i % 2048) * (float) (1 + i / 2048) / 2048.0f));
                juce::WavAudioFormat format;
                std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
                const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24));
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            };
            make ("BassTables/BassTables 01", 9);
            make ("BassTables/BassTables 02", 40);
            make ("Growls/Growl 1", 3);
            w.press ("Edit Synth 1");
            w.key (KeyPress::F8Key);
            Window::findAs<SynthView> (*w.main).refreshTables();
            const auto now = [&] { return w.saved().synths[0]; };
            auto& menu = dynamic_cast<juce::ComboBox&> (w.titled ("Oscillator 1 waves"));
            const auto built = (int) waveChoices.size();
            const auto before = now();

            menu.setSelectedId (1001);
            w.wait();
            expect (now().ownTable[0] == "BassTables/BassTables 02" && now().ownTable[1].isEmpty() && menu.getText() == "BassTables 02");
            w.picture ("own-waves");
            w.press ("Oscillator 1 next waves");
            expect (now().ownTable[0] == "Growls/Growl 1" && menu.getText() == "Growl 1");
            w.press ("Oscillator 1 next waves");
            expect (now().ownTable[0].isEmpty() && now().table[0] == 0, "round to the built-in ones");
            w.press ("Oscillator 1 previous waves");
            expect (now().ownTable[0] == "Growls/Growl 1");
            for (int i = 0; i < 4; ++i)
                w.key ('z', juce::ModifierKeys::commandModifier);
            expect (now() == before);
            menu.setSelectedId (built);
            w.wait();
            expect (now().ownTable[0].isEmpty() && now().table[0] == built - 1);

            // A project whose table is gone says so, and doesn't forget it
            menu.setSelectedId (1000);
            w.wait();
            w.tables.getChildFile ("BassTables").deleteRecursively();
            Window::findAs<SynthView> (*w.main).refreshTables();
            expect (menu.getText() == "Missing: BassTables 01", menu.getText());
            w.drag (w.titled ("Osc 1 waves"), { 30, 60 }, { 30, 20 });
            expect (now().ownTable[0] == "BassTables/BassTables 01");
        }

        if (group ("Automation: made from a knob, drawn, and lengthened"))
        {
            Window w { Project() };
            const auto automateBass = [&]
            {
                w.show ("Mixer");
                dynamic_cast<KnobSlider&> (w.titled ("Synth 1 volume")).onAutomate();
                w.wait();
            };
            automateBass();
            const auto now = [&] { return on (w.saved(), 4); };
            expect (now().target == Target { Target::What::volume, tracks::firstSynth });
            expectWithinAbsoluteError (now().curve.at (0.5f), TrackSettings::toPosition (0.0), 0.001f);
            expectEquals (clips (w.saved()), juce::String ("Synth 1 volume 4:0+64"));

            auto& curve = w.titled ("Automation curve");
            const auto width = (float) curve.getWidth(), height = (float) curve.getHeight();
            w.click (curve, { width * 0.5f, height - 8.0f });
            expectWithinAbsoluteError (now().curve.at (0.5f), 0.0f, 0.02f);
            w.click ("8 bars");
            expectEquals (clips (w.saved()), juce::String ("Synth 1 volume 4:0+128"));
            w.click ("Smooth");
            expect (now().curve.smooth);
            w.picture ("curve");
            for (int i = 0; i < 3; ++i)
                w.key ('z', ctrl);
            expectEquals ((int) now().curve.points.size(), 2);

            // The same knob again goes back to the same curve
            automateBass();
            w.titled ("Automation curve");
            expectEquals (clips (w.saved()), juce::String ("Synth 1 volume 4:0+64"));
            expect (w.isOnTop ("Editor") && w.saved().song.tracks.size() == 5 && w.saved().song.tracks.back().name == "Synth 1 volume");
        }

        if (group ("Picking a pattern pastes copies of it, and only where it can play"))
        {
            auto start = basic();
            start.song.find (start.song.clips[0].pattern)->setHit (0, 0, 1);
            start.song.find (start.song.clips[1].pattern)->notes.push_back ({ 60, 0, 8, 80 });
            Window w { start };
            w.show ("Playlist");
            const List list { w.titled ("Song") };
            const auto usual = juce::String ("0:0+64, 1:0+64, 2:0+64, 3:0+64");
            expect (w.has ("Pick Drums 1") && w.has ("Pick Synth 1") && ! w.has ("Pick Synth 2"));     // that one is empty

            w.press ("Pick Synth 1");
            w.click (list.line, list.at (8.2, 2));
            auto now = w.saved();
            expectEquals (clips (now), juce::String ("0:0+64, 1:0+64, 2:0+64, 2:128+64, 3:0+64"));
            expect (on (now, 2, 1).sounds (on (now, 1)));
            w.click (list.line, list.at (8.2, 0));                             // not on the drums
            expectEquals (clips (w.saved()), clips (now));
            list.line.mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), list.at (16.2, 1), {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &list.line, &list.line, {}, {}, {}, 1, false));
            w.picture ("PlaylistPicker");

            // It can be pasted even once the last one is gone, and follows undo
            w.press ("Pick Drums 1");
            w.click (list.line, list.at (0.5, 0), juce::ModifierKeys::rightButtonModifier);
            expect (w.saved().song.findClipNear (now.song.tracks[0].id, 0, 1) == nullptr && w.has ("Pick Drums 1"));
            w.click (list.line, list.at (4.2, 0));
            now = w.saved();
            expect (on (now, 0).hasHit (0, 0) && now.song.findClipNear (now.song.tracks[0].id, 0, 1)->start == 64);

            // Picking it again lets go, so clicking makes an empty one as before
            w.press ("Pick Drums 1");
            w.click (list.line, list.at (12.2, 0));
            expect (on (w.saved(), 0, 1).isEmpty());
            w.press ("Pick Drums 1");
            w.press ("Pick an empty clip");
            w.click (list.line, list.at (20.2, 0));
            expect (on (w.saved(), 0, 2).isEmpty());
        }

        if (group ("Any colours can be told apart, and a look survives being saved"))
        {
            using theme::getContrast;
            const std::vector<juce::uint32> all { 0xff000000, 0xff1c1c1c, 0xff0b1430, 0xff2a0a0d, 0xff0a2114, 0xff1d0d2e, 0xff24150a, 0xffffffff, 0xffb8b8b8, 0xffece6e2, 0xffffe14a, 0xff4dff7c,
                                                  0xff5cc8ff, 0xffb99aff, 0xffff7ad1, 0xffff2a36, 0xffff9130, 0xff808080, 0xff777777 };
            auto words = 21.0f, lit = 21.0f, onLit = 21.0f, quiet = 21.0f;
            theme::Look look;
            for (const auto main : all)
                for (const auto secondary : all)
                    for (const auto accent : all)
                    {
                        look.main = juce::Colour (main);
                        look.secondary = juce::Colour (secondary);
                        look.accent = juce::Colour (accent);
                        theme::apply (look);
                        words = juce::jmin (words, getContrast (theme::ink, theme::back));
                        lit = juce::jmin (lit, getContrast (theme::accent, theme::back));
                        onLit = juce::jmin (onLit, getContrast (theme::onAccent, theme::accent));
                        quiet = juce::jmin (quiet, getContrast (theme::mid, theme::back));
                    }
            expect (words >= 4.0f && lit >= 2.0f && onLit >= 3.5f && quiet >= 2.0f, juce::String (words) + " " + juce::String (lit) + " " + juce::String (onLit) + " " + juce::String (quiet));

            look.style = theme::Look::machine;
            look.font = theme::Look::gothic;
            expect (theme::Look::fromString (look.toString()) == look);
            for (const auto* odd : { "", "nonsense", "99 -4 x y z", "1", "{}" })
            {
                const auto read = theme::Look::fromString (odd);
                expect (juce::isPositiveAndBelow (read.style, (int) theme::Look::numStyles) && juce::isPositiveAndBelow (read.font, (int) theme::Look::numFonts), odd);
            }
            theme::apply ({});
        }

        if (group ("Looks that are gone become the usual one, and keep their colours"))
        {
            const theme::Look usual;
            expect (usual.style == theme::Look::lcd && usual.main == juce::Colour (0xff000000) && usual.secondary == juce::Colour (0xffffffff) && usual.accent == juce::Colour (0xff99141b));
            for (const auto* old : { "Round", "Dither" })
            {
                const auto read = theme::Look::fromString (juce::String (old) + " Gothic ff0b1430 ffece6e2 ffff9130");
                expect (read.style == theme::Look::lcd && read.font == theme::Look::gothic && read.main == juce::Colour (0xff0b1430) && read.accent == juce::Colour (0xffff9130), old);
            }
            expect (theme::Look::fromString ("Machine Machine ff0a0a0b ffece6e2 ffff2a36").style == theme::Look::machine);
        }

        if (group ("Turning a synth knob only draws what it changes, and undoes in one go"))
        {
            Window w { basic() };
            w.main->setSize (1536, 800);
            w.show ("Editor");
            w.press ("Edit " + before (w, 1));
            w.press ("How it sounds");
            const auto old = w.saved();
            auto* redraws = new Redraws (*w.main);                 // the window deletes it
            const auto turn = [&] (const juce::String& ending)
            {
                auto& knob = *Window::find (*w.main, [&] (juce::Component& c) { return dynamic_cast<SynthKnob*> (&c) != nullptr && c.getTitle().endsWithIgnoreCase (ending); });
                const auto middle = knob.getLocalBounds().toFloat().getCentre();
                redraws->dirty.clear();
                const auto before = dynamic_cast<juce::Slider&> (knob).getValue();
                w.drag (knob, middle, middle.translated (0.0f, before > 0.5 ? 40.0f : -40.0f));
                expect (std::abs (dynamic_cast<juce::Slider&> (knob).getValue() - before) > 0.1, ending + " turned");
                expect (redraws->getArea() > 0.001 && redraws->getArea() < 0.12, ending + " drew " + juce::String (redraws->getArea() * 100.0, 1) + "% again");
            };
            turn ("position");
            const auto after = w.saved();
            const auto place = (size_t) param::osc (0, param::pos);
            expect (after.synths[0].values[place] != old.synths[0].values[place]);
            auto same = after;
            same.synths[0].values[place] = old.synths[0].values[place];
            // By what's saved, as every load numbers its tracks and clips afresh
            expect (same.toJson() == old.toJson(), "nothing else changed");
            w.key ('z', juce::ModifierKeys::commandModifier);
            expect (w.saved().toJson() == old.toJson(), "undone at once");
            w.key ('y', juce::ModifierKeys::commandModifier);
            expect (w.saved().toJson() == after.toJson(), "and redone");
            for (const auto* name : { "warp", "cutoff", "attack" })
                turn (name);

            w.show ("Mixer");
            for (const auto* name : { "Master volume", "Synth 1 volume" })
            {
                auto& fader = w.titled (name);
                const auto middle = fader.getLocalBounds().toFloat().getCentre();
                redraws->dirty.clear();
                w.drag (fader, middle, middle.translated (0.0f, 40.0f));
                expect (redraws->getArea() > 0.001 && redraws->getArea() < 0.12, name + (" drew " + juce::String (redraws->getArea() * 100.0, 1)) + "% again");
            }
        }

        if (group ("The Tip button opens the tip page"))
        {
            Window w { basic() };
            const auto before = w.saved().toJson();
            expect (w.pages.isEmpty());
            w.press ("Tip");
            expectEquals (w.pages.joinIntoString (" "), juce::String ("https://streamelements.com/spaghettisauce123_/tip"));
            expect (w.saved().toJson() == before);
            for (const auto width : { 1396, 1536 })
            {
                w.main->setSize (width, 700);
                const auto& tip = w.titled ("Tip");
                expect (tip.getWidth() >= 60 && tip.getHeight() >= 26 && tip.getX() > 0, "Tip fits at " + juce::String (width));
                w.picture ("tip-" + juce::String (width));
            }
        }

        if (group ("Settings change the look right away, and it's remembered"))
        {
            Window w { basic() };
            const auto before = w.saved();
            w.click ("Settings");
            expect (w.has ("Settings"));
            w.picture ("settings");
            // Each style has its own colours, and gets back the ones it had
            w.press ("Accent green");
            w.press ("Machine style");
            expect (theme::getLook().main == juce::Colour (0xff0a0a0b) && theme::getLook().secondary == juce::Colour (0xffece6e2) && theme::getLook().accent == juce::Colour (0xffb8141f));
            w.press ("Accent orange");
            w.press ("LCD style");
            expect (theme::getLook().main == juce::Colour (0xff000000) && theme::getLook().accent == juce::Colour (0xff4dff7c));
            w.press ("Accent dark red");
            expect (theme::getLook() == theme::Look());
            w.press ("Machine style");
            expect (theme::getLook().accent == juce::Colour (0xffff9130));
            w.press ("Accent dark red");
            expect (theme::getLook() == theme::Look::usual (theme::Look::machine));
            w.press ("Main navy");
            w.press ("Secondary cream");
            w.press ("Accent red");
            w.press ("Gothic font");
            auto look = theme::getLook();
            expect (look.style == theme::Look::machine && look.font == theme::Look::gothic);
            expect (theme::back == juce::Colour (0xff0b1430) && theme::ink == juce::Colour (0xffece6e2) && theme::accent == juce::Colour (0xffff2a36));
            expect (theme::Look::fromString (w.settings.getValue ("look")) == look);

            // Any colour at all
            w.press ("Any accent colour");
            w.picture ("settings-any");
            dynamic_cast<juce::ColourSelector&> (w.titled ("Any colour")).setCurrentColour (juce::Colour (0xff12d6a0), juce::sendNotificationSync);
            expect (theme::accent == juce::Colour (0xff12d6a0), theme::accent.toString());
            w.press ("Any accent colour");
            expect (! w.has ("Any colour") && w.has ("Marker font"));

            w.key (juce::KeyPress::escapeKey);
            expect (! w.has ("Close settings"));
            look = theme::getLook();
            theme::apply ({});
            MainComponent again (w.settings, false);
            expect (theme::getLook() == look, "still there next time");
            theme::apply ({});

            // Gothic became the usual font, once: a look from before it gets it, and one picked since stays
            {
                w.settings.removeValue ("gothicFont");
                w.settings.setValue ("look", "LCD Machine ff0b1430 ffece6e2 ffff9130");
                MainComponent first (w.settings, false);
                expect (theme::getLook().font == theme::Look::gothic && theme::getLook().accent == juce::Colour (0xffff9130));
            }
            {
                w.settings.setValue ("look", "LCD Marker ff0b1430 ffece6e2 ffff9130");
                MainComponent second (w.settings, false);
                expect (theme::getLook().font == theme::Look::marker);
            }
            theme::apply ({});
            expectEquals (clips (w.saved()), clips (before));
        }

        if (group ("Updates are looked for from Settings, and the song comes back afterwards"))
        {
            const auto root = juce::File::createTempFile ("update"), zip = root.getChildFile ("new.zip"), app = root.getChildFile ("app/Deadbeat.exe");
            app.create();
            app.replaceWithText ("old app");
            juce::ZipFile::Builder builder;
            builder.addEntry (new juce::MemoryInputStream ("new app", 7, true), 9, "Deadbeat DAW/Deadbeat.exe", juce::Time::getCurrentTime());
            {
                juce::FileOutputStream out (zip);
                builder.writeToStream (out, nullptr);
            }
            updates::Release found;
            found.version = DEADBEAT_VERSION;
            found.page = updates::downloadPage;
            found.zip = juce::URL (zip);
            found.size = zip.getSize();
            found.sha256 = juce::SHA256 (zip).toHexString();

            Window w { basic() };
            w.main->app = app;
            w.main->findUpdate = [&found] (updates::Release& r) { r = found; return juce::Result::ok(); };
            std::vector<juce::File> restarts;
            w.main->onRestart = [&] (const juce::File& project) { restarts.push_back (project); };
            const auto answer = [&w] (const juce::String& button)
            {
                auto* box = juce::Component::getCurrentlyModalComponent();
                auto* b = box != nullptr ? Window::find (*box, [&] (juce::Component& c) { auto* it = dynamic_cast<juce::Button*> (&c); return it != nullptr && it->getButtonText() == button; }) : nullptr;
                if (b != nullptr)
                    dynamic_cast<juce::Button*> (b)->triggerClick();
                w.wait (300);
                return b != nullptr;
            };

            w.click ("Settings");
            w.click ("Check for updates");
            w.wait (200);
            expect (juce::Component::getCurrentlyModalComponent() == nullptr && w.button ("Check for updates").isEnabled(), "it's the newest");

            found.version = "99.0.0";
            w.click ("Check for updates");
            w.wait (200);
            expect (answer ("What's new"));
            expect (w.pages.contains (updates::downloadPage));
            w.picture ("settings-update");
            w.click ("Update");
            w.wait (200);
            expect (answer ("Not now") && restarts.empty() && app.loadFileAsString() == "old app");

            w.click ("Update");
            w.wait (200);
            expect (answer ("Update now"));
            for (int i = 0; i < 50 && restarts.empty(); ++i)
                w.wait (100);
            expect (restarts.size() == 1 && restarts[0] == w.projectFile.getFile());
            expectEquals (app.loadFileAsString(), juce::String ("new app"));
            root.deleteRecursively();
        }

        if (group ("The mixer: a track's effects listed, dragged into order, and the next one shown when one goes"))
        {
            Window w { basic() };
            w.show ("Mixer");
            const auto order = [&]
            {
                juce::StringArray all;
                const auto p = w.saved();
                for (const auto& e : p.mixer.tracks[tracks::firstSynth].effects)
                    all.add (EffectInfo::get (e.type).name);
                return all.joinIntoString (", ");
            };
            // Anywhere on a strip chooses its track, and an empty one offers the effects
            auto* strip = w.titled ("Synth 1 channel").getParentComponent();
            w.drag (*strip, { 20.0f, 45.0f }, { 20.0f, 45.0f });
            w.wait();
            expect (w.has ("Effects to add"));
            w.addEffect ("Chorus");
            expect (! w.has ("Effects to add") && w.has ("Remove effect"));
            w.press ("Add mixer effect");
            expect (w.has ("Close effects to add"));
            w.press ("Close effects to add");
            expect (! w.has ("Effects to add"));
            w.addEffect ("Delay");
            w.addEffect ("Gate");
            expectEquals (order(), juce::String ("Chorus, Delay, Gate"));

            // Two places down in one drag, and back in one undo
            auto& row = w.titled ("Chorus 1");
            w.drag (row, { 70.0f, 10.0f }, { 70.0f, 10.0f + 2.0f * (float) (row.getHeight() + 4) });
            w.wait();
            expectEquals (order(), juce::String ("Delay, Gate, Chorus"));
            w.key ('z', ctrl);
            w.wait();
            expectEquals (order(), juce::String ("Chorus, Delay, Gate"));

            w.press ("Delay 2 on");
            expect (! w.saved().mixer.tracks[tracks::firstSynth].effects[1].on);
            w.drag (w.titled ("Delay 2"), { 70.0f, 10.0f }, { 70.0f, 10.0f });
            w.wait();
            w.picture ("mixer-chain");
            w.press ("Remove effect");
            expectEquals (order(), juce::String ("Chorus, Gate"));
            w.press ("Remove effect");
            expectEquals (order(), juce::String ("Chorus"), "the one after it was next");
            w.press ("Remove effect");
            expect (order().isEmpty() && w.has ("Effects to add"));
        }

        if (group ("The mixer: closing an effect keeps it, and only Remove takes it out"))
        {
            auto song = basic();
            song.mixer.tracks[tracks::firstSynth].effects = { EffectSettings (EffectType::chorus), EffectSettings (EffectType::delay) };
            Window w { song };
            w.show ("Mixer");
            w.press ("Synth 1 channel");
            const auto count = [&] { return (int) w.saved().mixer.tracks[tracks::firstSynth].effects.size(); };
            expect (w.has ("Remove effect") && w.has ("Close effect"));
            w.picture ("mixer-open");

            w.press ("Close effect");
            expect (! w.has ("Remove effect") && ! w.has ("Close effect") && ! w.has ("Effects to add"));
            expectEquals (count(), 2, "nothing removed");
            w.picture ("mixer-closed");

            // It stays closed for other tracks, with or without effects
            w.press ("Synth 2 channel");
            expect (! w.has ("Effects to add"));
            w.press ("Synth 1 channel");
            expect (! w.has ("Close effect"));

            // Dragging one leaves it closed
            auto& first = w.titled ("Chorus 1");
            w.drag (first, { 70.0f, 10.0f }, { 70.0f, 10.0f + (float) (first.getHeight() + 4) });
            w.wait();
            expect (! w.has ("Close effect"));
            {
                const auto p = w.saved();
                expect (p.mixer.tracks[tracks::firstSynth].effects[0].type == EffectType::delay, "dragged while closed");
            }
            w.key ('z', ctrl);

            // A click opens it again
            w.drag (w.titled ("Delay 2"), { 70.0f, 10.0f }, { 70.0f, 10.0f });
            w.wait();
            expect (w.has ("Close effect") && w.has ("Remove effect"));

            // From closed, the ones to add come and go too
            w.press ("Close effect");
            w.press ("Add mixer effect");
            expect (w.has ("Effects to add"));
            w.press ("Close effects to add");
            expect (! w.has ("Effects to add") && ! w.has ("Close effect"));
            w.press ("Synth 2 channel");
            w.press ("Add mixer effect");
            expect (w.has ("Effects to add"));
            w.press ("Close effects to add");
            expect (! w.has ("Effects to add"));

            // Adding one opens it, Remove takes out just that one, and undo brings it back
            w.press ("Synth 1 channel");
            w.addEffect ("Gate");
            expect (w.has ("Close effect"));
            expectEquals (count(), 3);
            w.press ("Remove effect");
            expectEquals (count(), 2);
            w.key ('z', ctrl);
            expectEquals (count(), 3);
        }

        if (group ("The mixer can be resized after its effect is gone"))
        {
            Window w { basic() };
            w.show ("Mixer");
            w.press ("Synth 1 channel");
            w.addEffect ("Chorus");
            w.press ("Drums 1 channel");
            auto& mixer = w.window ("Mixer");
            mixer.setSize (mixer.getWidth() - 60, mixer.getHeight() - 40);
            w.wait();
            expect (w.isOpen ("Mixer"));
        }

        if (group ("Every font and style fits on every screen"))
        {
            Window w { basic() };
            w.main->setSize (1416, 758);
            w.click ("Kick step 1");
            w.click ("Snare step 5");
            juce::StringArray tight;
            const auto measure = [&] (const juce::String& where)
            {
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && b->getWidth() > 0 && b->getButtonText().length() > 1 && b->getButtonText() != "..." && b->getProperties()["icon"].toString().isEmpty())
                    {
                        const auto font = juce::LookAndFeel::getDefaultLookAndFeel().getTextButtonFont (*b, b->getHeight());
                        const auto needs = juce::GlyphArrangement::getStringWidth (font, b->getButtonText()) * 0.7f;
                        if (needs > (float) b->getWidth() - 8.0f)
                            tight.addIfNotAlreadyThere (where + ": " + b->getButtonText() + " needs " + juce::String (needs, 0) + " of " + juce::String (b->getWidth() - 8));
                    }
                    for (auto* child : c.getChildren())
                        if (child->isVisible())
                            walk (*child);
                };
                walk (*w.main);
            };
            const auto screens = [&] (const juce::String& name)
            {
                w.show ("Editor");
                w.press ("Edit Drums 1");
                measure (name);
                w.picture ("look-" + name + "-drums");
                w.press ("Edit " + before (w, 1));
                w.press ("How it sounds");
                measure (name);
                w.picture ("look-" + name + "-synth");
                w.press ("What it plays");
                measure (name);
                w.picture ("look-" + name + "-roll");
                w.show ("Mixer");
                measure (name);
                w.picture ("look-" + name + "-mixer");
                w.press ("Close Mixer");
            };
            theme::Look look;
            for (int font = 0; font < theme::Look::numFonts; ++font)
            {
                w.click ("Settings");
                w.press (juce::String (theme::Look::fonts[(size_t) font]) + " font");
                w.click ("Settings");
                screens (theme::Look::fonts[(size_t) font]);
            }
            w.click ("Settings");
            w.press ("Machine font");
            for (int style = 1; style < theme::Look::numStyles; ++style)
            {
                w.press (juce::String (theme::Look::styles[(size_t) style]) + " style");
                w.click ("Settings");
                screens (theme::Look::styles[(size_t) style] + juce::String (" style"));
                w.click ("Settings");
            }
            w.press ("Main white");
            w.click ("Settings");
            screens ("Machine white");
            w.click ("Settings");
            w.press ("LCD style");
            w.press ("Main white");
            w.click ("Settings");
            screens ("White");
            std::function<void (juce::Component&)> readable = [&] (juce::Component& c)
            {
                if (auto* box = dynamic_cast<juce::ComboBox*> (&c))
                    for (auto* child : box->getChildren())
                        if (auto* label = dynamic_cast<juce::Label*> (child))
                            expect (theme::getContrast (label->findColour (juce::Label::textColourId), theme::back) > 4.0f, "the words in " + box->getTitle());
                for (auto* child : c.getChildren())
                    readable (*child);
            };
            readable (*w.main);
            expect (tight.isEmpty(), tight.joinIntoString ("\n"));
            theme::apply ({});
        }

        if (group ("The latency reading adds up, and explains itself"))
        {
            LatencyView view;
            view.setSize (560, LatencyView::idealHeight);
            int measured = 0, forgotten = 0;
            view.onMeasure = [&] { ++measured; };
            view.onForget = [&] { ++forgotten; };
            using Test = LatencyView::State::Test;
            Latency l { 48000.0, true, 480, 528, 960, 192, {} };
            expectEquals (l.getRoundTrip(), 1200);
            expectEquals (l.getTakeDelay(), 1968);       // the song waits for every effect, and your voice only for its own
            expectWithinAbsoluteError (l.toMs (l.getRoundTrip()), 25.0, 0.001);
            int faster = 0;
            view.onFaster = [&] { ++faster; };
            const auto save = [&] (const juce::String& title)
            {
                if (pictures == juce::File())
                    return;
                juce::Image image (juce::Image::RGB, view.getWidth(), view.getHeight(), true, juce::SoftwareImageType());
                {
                    juce::Graphics g (image);
                    g.fillAll (theme::back);
                    view.paintEntireComponent (g, false);
                }
                const auto file = pictures.getChildFile (title + ".png");
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat().writeImageToStream (image, out);
            };
            const auto button = [&] (const juce::String& title) { return dynamic_cast<juce::Button*> (Window::find (view, [&] (juce::Component& c) { return c.getTitle() == title; })); };

            view.setState ({ Test::none, l });
            save ("Latency1");
            expect (button ("Measure latency")->isEnabled() && button ("Forget the measured latency") == nullptr);
            button ("Measure latency")->onClick();
            view.setState ({ Test::listening, l, 0.4 });
            save ("Latency2");
            expect (! button ("Measure latency")->isEnabled());
            view.setState ({ Test::notHeard, l });
            save ("Latency3");
            l.measured = 1500;
            expectEquals (l.getRoundTrip(), 1692);
            view.setState ({ Test::none, l });
            save ("Latency4");
            l.mayHaveMoved = true;
            view.setState ({ Test::none, l });
            save ("Latency6");
            button ("Forget the measured latency")->onClick();
            expect (measured == 1 && forgotten == 1);
            view.setState ({ Test::none, l, 0.0, false });
            expect (! button ("Measure latency")->isEnabled());
            expect (button ("Make it faster") == nullptr);
            view.setState ({ Test::none, l, 0.0, true, true });
            save ("Latency7");
            button ("Make it faster")->onClick();
            expectEquals (faster, 1);
            view.setState ({ Test::none, l, 0.0, true, false, 5 });
            save ("Latency8");
            view.setState ({ Test::none, {} });
            save ("Latency5");
            expect (! button ("Measure latency")->isEnabled());
        }

        if (group ("Hearing yourself late offers a faster way, right where you record"))
        {
            AudioEditor view;
            view.setLookAndFeel (&juce::LookAndFeel::getDefaultLookAndFeel());
            view.setSize (640, 260);
            auto faster = 0;
            view.onFaster = [&] { ++faster; };
            view.showMic (true);
            const auto button = [&] { return dynamic_cast<juce::Button*> (Window::find (view, [&] (juce::Component& c) { return c.getTitle() == "Make the mic faster"; })); };
            AudioEditor::State s;
            s.mics = { "Microphone (Focusrite USB Audio)" };
            s.mic = s.mics[0];
            s.hasInput = s.hear = s.canGoFaster = true;
            s.delayMs = 64.0;
            view.setState (s);
            expect (button() != nullptr);
            if (auto* b = button())
            {
                b->onClick();
                expect (faster == 1 && b->getHeight() >= 26);
                for (auto* other : view.getChildren())
                    expect (other == b || ! other->isVisible() || ! other->getBounds().intersects (b->getBounds()), "over " + other->getTitle());
            }
            if (pictures != juce::File())
            {
                const auto file = pictures.getChildFile ("record-slow.png");
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), out);
            }
            view.setDelay (12.0);
            expect (button() == nullptr, "quick enough");
            view.setDelay (64.0);
            expect (button() != nullptr);
            s.recording = true;
            view.setState (s);
            expect (button() == nullptr, "not during a take");
            s.recording = s.canGoFaster = false;
            view.setState (s);
            expect (button() == nullptr, "nothing faster to use");
            view.setLookAndFeel (nullptr);
        }

        if (group ("Play always starts from where the playhead was put"))
        {
            Window w { Project() };
            auto& engine = w.main->getEngine();
            engine.prepare (48000.0);
            std::vector<float> l (4800), r (4800);
            float* outs[] { l.data(), r.data() };
            const auto run = [&] { for (int i = 0; i < 20; ++i) engine.render (nullptr, 0, outs, 2, 4800); w.wait(); return engine.transport.getBeat(); };
            const auto space = [&] { w.key (KeyPress::spaceKey); return engine.transport.isPlaying(); };

            w.show ("Playlist");
            const List list { w.titled ("Song") };
            w.click (list.line, list.at (0.1, 0));                            // something to play
            w.click (list.line, list.at (8.1, 0));
            w.click (list.line, list.ruler (4.02));
            const auto put = engine.transport.getBeat();
            expectWithinAbsoluteError (put, 16.0, 0.6);
            for (int i = 0; i < 2; ++i)
            {
                expect (space());
                expect (run() > put + 2.0);
                expect (! space());
                expectEquals (run(), put, "paused goes back");
            }

            // Clicking somewhere else while it plays moves the start, and Stop puts it back at the beginning
            space();
            run();
            w.click (list.line, list.ruler (2.02));
            expect (run() > 8.0);
            space();
            expectWithinAbsoluteError (run(), 8.0, 0.6);
            w.click ("Stop");
            space();
            space();
            expectEquals (run(), 0.0);
        }

        if (group ("Sound files: dropped on a track, missing ones, and export"))
        {
            juce::TemporaryFile sound { "Vocal.wav" }, exported { ".wav" };
            {
                std::unique_ptr<juce::OutputStream> out = sound.getFile().createOutputStream();
                auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
                juce::AudioBuffer<float> wave (1, 48000 * 5);
                for (int i = 0; i < wave.getNumSamples(); ++i)
                    wave.setSample (0, i, 0.5f * std::sin ((float) i * 0.05f) * std::abs (std::sin ((float) i * 0.0001f)));
                writer->writeFromAudioSampleBuffer (wave, 0, wave.getNumSamples());
            }

            auto start = Project();
            start.bpm = 120.0;
            Window w (start);
            w.main->addTrack (Pattern::Kind::audio);
            w.show ("Playlist");
            const List list { w.titled ("Song") };
            const auto at = list.at (2.1, 4).toInt();
            auto& target = dynamic_cast<juce::FileDragAndDropTarget&> (list.line);
            expect (target.isInterestedInFileDrag ({ sound.getFile().getFullPathName() }) && ! target.isInterestedInFileDrag ({ "C:/notes.txt" }));
            target.filesDropped ({ sound.getFile().getFullPathName() }, at.x, at.y);
            w.wait (600);
            const auto p = w.saved();
            const auto vocal = sound.getFile().getFileNameWithoutExtension();
            expectWithinAbsoluteError (named (p, vocal).audio.seconds, 5.0, 0.001);
            expectEquals (clips (p), vocal + " 4:32+40");
            w.show ("Playlist");
            w.drag (list.line, list.at (2.5, 4), list.at (2.5, 4), left, 2);
            w.drag (list.line, list.at (2.5, 4), list.at (2.5, 4), left, 2);
            expect (w.isOnTop ("Editor") && w.has ("Volume") && ! w.has ("Microphone"));
            w.picture ("audio");

            // A second one over the first goes on a track of its own
            target.filesDropped ({ sound.getFile().getFullPathName() }, at.x, at.y);
            w.wait (600);
            expect (clips (w.saved()).contains (" 5:32+40"), clips (w.saved()));
            w.key ('z', ctrl);

            w.drag (list.line, list.at (2.5, 4), list.at (2.5, 4), left, 2);
            dynamic_cast<juce::Slider&> (w.titled ("Volume")).setValue (-6.0, juce::sendNotificationSync);
            w.wait();
            dynamic_cast<juce::Slider&> (w.titled ("Pitch")).setValue (3.0, juce::sendNotificationSync);
            w.wait();
            dynamic_cast<juce::Slider&> (w.titled ("Fade in")).setValue (250.0, juce::sendNotificationSync);
            w.wait();
            dynamic_cast<juce::Slider&> (w.titled ("Boost")).setValue (6.0, juce::sendNotificationSync);
            w.wait();
            w.click ("Reverse");
            w.wait (600);
            {
                const auto a = named (w.saved(), vocal).audio;
                expect (a.pitch == 3.0 && a.fadeIn == 0.25 && std::abs (a.shape[SoundShape::boost] - 6.0f) < 0.01f && a.backwards);
            }
            for (const auto on : { true, false, true })
            {
                w.click ("Tape");
                w.wait (200);
                expect (named (w.saved(), vocal).audio.tape == on);
            }
            w.picture ("audio-shaped");
            w.press ("How it sounds");
            expect (w.has ("Microphone") && ! w.has ("Volume"));
            w.picture ("audio-mic");
            w.press ("What it plays");
            for (int i = 0; i < 4; ++i)
                w.key ('z', ctrl);
            expectEquals (named (w.saved(), vocal).audio.gainDb, -6.0);

            // Through a synth's channel, then back to its own
            auto& out = dynamic_cast<juce::ComboBox&> (w.titled ("Mixer channel for this sound"));
            expect (out.getNumItems() > 1);
            out.setSelectedId (2);
            w.wait();
            expect (tracks::canTakeAudio (named (w.saved(), vocal).audio.channel));
            w.picture ("audio2");
            dynamic_cast<juce::ComboBox&> (w.titled ("Mixer channel for this sound")).setSelectedId (1);
            w.wait();
            expectEquals (named (w.saved(), vocal).audio.channel, -1);
            w.show ("Mixer");
            w.titled ("Audio 1 volume");

            w.main->exportTo (exported.getFile());
            for (int i = 0; i < 100 && ! exported.getFile().existsAsFile(); ++i)
                w.wait (100);
            w.wait (200);
            juce::String error;
            const auto song = loadSample (exported.getFile().getFullPathName(), error);
            expect (song != nullptr, error);
            if (song != nullptr)
            {
                expect (song->audio.getMagnitude (0, 0, 4 * 48000 - 100) < 0.0001f, "silent until the clip");
                expect (song->audio.getMagnitude (0, 5 * 48000, 48000) > 0.1f);
            }
        }

        if (group ("Every screen draws at every size"))
        {
            Project p;
            auto& s = p.song;
            p.bpm = 140.0;
            constexpr std::array<const char*, numPads> beat { "x.....x...x.....", "....x.......x...", "............x...", "x.x.x.x.x.xxx.x.", "..............x.", ".......x........" };
            const std::array<const char*, 4> titles { "Drums", "Bass", "Chords", "Lead" };
            for (size_t i = 0; i < 4; ++i)
                s.tracks[i].name = titles[i];
            const auto tracksNow = std::vector<Track> (s.tracks);
            for (const auto& t : tracksNow)
                s.add (t);
            for (int pad = 0; pad < numPads; ++pad)
                for (int step = 0; step < stepsPerBar; ++step)
                    s.patterns[0].setHit (pad, step, beat[(size_t) pad][step] == 'x' ? 1 : 0);
            const std::array<std::array<int, 3>, 4> triads { { { 60, 63, 67 }, { 56, 60, 63 }, { 63, 67, 70 }, { 58, 62, 65 } } };
            for (int bar = 0; bar < 4; ++bar)
            {
                for (const auto pitch : triads[(size_t) bar])
                    s.patterns[2].notes.push_back ({ pitch, bar * 16, 14, 75 });
                for (int i = 0; i < 4; ++i)
                    s.patterns[1].notes.push_back ({ triads[(size_t) bar][0] - 24, bar * 16 + i * 4, i == 3 ? 2 : 3, 60 + i * 12 });
                s.patterns[3].notes.push_back ({ 72 + bar, bar * 16 + 4, 6, 90 });
                s.patterns[3].notes.push_back ({ 67, bar * 16 + 12, 3, 60 });
            }
            const auto place = [&] (size_t pattern, int lane, int bar, int bars)
            {
                s.place (s.patterns[pattern].id, tracksNow[(size_t) lane].id, bar * 16, bars * 16);
            };
            place (0, 0, 4, 24);
            place (1, 1, 4, 16);
            place (2, 2, 0, 28);
            place (3, 3, 12, 8);
            place (3, 3, 24, 4);
            s.sections = { { "Intro", 0 }, { "Verse", 4 }, { "Hook", 12 }, { "Verse", 20 } };
            s.patterns[0].rows[3].setSteps (24);
            s.patterns[0].setHit (3, 5, 4);
            s.tidy();
            s.clips.back().muted = true;
            p.mixer.tracks[tracks::firstSynth + 2].mute = true;

            Window w (p);
            for (const auto& [width, height] : { std::pair (1536, 790), { 1408, 750 }, { 1920, 1010 } })
            {
                const auto size = "-" + juce::String (width);
                w.main->setSize (width, height);
                w.show ("Playlist");
                const List list { w.titled ("Song") };
                w.click (list.line, list.at (13, 0));
                w.show ("Playlist");
                w.click (list.line, list.section (12.5));
                w.picture ("playlist" + size);
                w.show ("Editor");
                w.press ("Edit Drums");
                w.press ("What it plays");
                w.picture ("drums" + size);
                w.click ("Snare");
                w.picture ("drums-sounds" + size);
                w.press ("Edit Bass");
                for (const auto* title : { "Oscillator 1 previous waves", "Oscillator 2 next waves" })
                    expect (w.titled (title).getWidth() >= 22, title);
                w.picture ("synth" + size);
                w.press ("What it plays");
                w.picture ("roll" + size);
                w.show ("Mixer");
                w.picture ("mixer" + size);
                w.show ("Editor");
                w.press ("How it sounds");
                w.press ("Fill Editor");
                w.picture ("synth-big" + size);
                w.press ("Fill Editor");
                for (const auto* title : { "Editor", "Mixer" })
                    w.press ("Close " + juce::String (title));
            }
            expectEquals (clips (w.saved()), clips (p));
        }
    }
};

static UiTests uiTests;

// --turn "project": how long each movement of a knob takes to work out and draw, on a copy of a real project
static int timeKnobs (const juce::File& file)
{
    Project project;
    if (const auto result = Project::load (file, project); result.failed())
        return std::cout << result.getErrorMessage() << std::endl, 1;
    Window w { project };
    w.main->setSize (1536, 800);
    auto* redraws = new Redraws (*w.main);                 // the window deletes it
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    const auto time = [&] (const juce::String& name, juce::Component& c)
    {
        const auto at = c.getLocalBounds().toFloat().getCentre().translated (0.0f, -8.0f);
        const auto start = juce::Time::getCurrentTime();
        const auto event = [&] (float y) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.translated (0.0f, y), juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, start, at, start, 1, true); };
        std::vector<double> works, draws;
        auto area = 0.0;
        juce::ModifierKeys::currentModifiers = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        c.mouseDown (event (0.0f));
        for (int i = 1; i <= 80; ++i)
        {
            redraws->dirty.clear();
            const auto a = now();
            c.mouseDrag (event ((i % 40 < 20 ? 1.0f : -1.0f) * 1.7f * (float) (i % 20)));
            const auto b = now();
            area += redraws->getArea() / 80.0;
            redraws->draw();
            works.push_back (b - a);
            draws.push_back (now() - b);
        }
        juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
        c.mouseUp (event (0.0f));
        std::sort (works.begin(), works.end());
        std::sort (draws.begin(), draws.end());
        std::cout << name << ": " << juce::String (works[40] + draws[40], 1) << " ms (" << juce::String (works[40], 2) << " to work out, " << juce::String (draws[40], 1) << " to draw), worst " << juce::String (works.back() + draws.back(), 1)
                  << ", redraws " << juce::String (area * 100.0, 1) << "%" << std::endl;

        // What takes the longest to draw there
        c.repaint();
        const auto region = redraws->dirty.getBounds();
        std::vector<std::pair<double, juce::String>> costs;
        std::function<void (juce::Component&)> each = [&] (juce::Component& in)
        {
            const auto place = in.getLocalArea (w.main.get(), region).getIntersection (in.getLocalBounds());
            if (! in.isVisible() || place.isEmpty())
                return;
            juce::Graphics g (redraws->image);
            g.addTransform (juce::AffineTransform::scale (1.25f));
            g.reduceClipRegion (place);
            const auto from = now();
            for (int i = 0; i < 10; ++i)
            {
                in.paint (g);
                in.paintOverChildren (g);
            }
            costs.push_back ({ (now() - from) / 10.0, juce::String (typeid (in).name()).fromLastOccurrenceOf ("::", false, false) + " " + in.getTitle() });
            for (auto* child : in.getChildren())
                each (*child);
        };
        each (*w.main);
        std::sort (costs.begin(), costs.end(), [] (const auto& x, const auto& y) { return x.first > y.first; });
        for (size_t i = 0; i < juce::jmin (costs.size(), (size_t) 6); ++i)
            std::cout << "      " << juce::String (costs[i].first, 2) << " ms " << costs[i].second << std::endl;
        redraws->dirty.clear();
    };
    w.show ("Editor");
    const auto synth = std::find_if (project.song.tracks.begin(), project.song.tracks.end(), [] (const Track& t) { return t.kind == Pattern::Kind::notes; });
    w.press ("Edit " + synth->name);
    w.press ("How it sounds");
    redraws->draw();
    const auto knob = [&] (const juce::String& ending) -> juce::Component&
    {
        return *Window::find (*w.main, [&] (juce::Component& c) { return dynamic_cast<SynthKnob*> (&c) != nullptr && c.getTitle().endsWithIgnoreCase (ending); });
    };
    for (const auto* name : { "position", "warp", "cutoff", "attack", "volume" })
        time (name, knob (name));
    w.show ("Mixer");
    redraws->draw();
    time ("mixer volume", w.titled ("Master volume"));
    return 0;
}

struct Runner final : juce::UnitTestRunner
{
    void logMessage (const juce::String& text) override    { std::cout << text << std::endl; }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    theme::keepGraphicsLoaded();
    theme::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    if (argc > 2 && juce::String (argv[1]) == "--pictures")
        pictures = juce::File (argv[2]);
    if (argc > 2 && juce::String (argv[1]) == "--turn")
        return timeKnobs (juce::File (juce::String (argv[2])));
    for (int i = 1; i + 1 < argc; ++i)
        if (juce::String (argv[i]) == "--part")
        {
            const juce::String part (argv[i + 1]);
            uiTests.numParts = juce::jmax (1, part.fromFirstOccurrenceOf ("/", false, false).getIntValue());
            uiTests.part = part.getIntValue() - 1;
        }
        else if (juce::String (argv[i]) == "--only")
            uiTests.only.addTokens (argv[i + 1], ",", "");

    int failures = 0;
    {
        Runner runner;
        runner.setAssertOnFailure (false);
        runner.runTests ({ &uiTests });
        for (int i = 0; i < runner.getNumResults(); ++i)
            failures += runner.getResult (i)->failures;
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    for (const auto& line : Window::sizes)
    {
        std::cout << line << std::endl;
        if (line.startsWith ("SMALL") && ! line.contains (" step "))          // easy to hit, all of them
            ++failures;
    }
    std::cout << (failures == 0 ? "All tests passed" : "FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
