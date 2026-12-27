#include "PianoRoll.h"

namespace deadbeat
{

namespace
{
    const juce::Colour rootRow { 0xff2b080c }, keyRow { 0xff160d0f }, barLine { 0xff7a1f27 }, beatLine { 0xff3d2326 }, stepLine { 0xff201315 };

    // In semitones. When staying in key, a chord is every other note of the key instead, so it always fits
    struct Chord { const char* name; std::vector<int> steps; };
    const std::array<Chord, 5> chords { { { "One note", { 0 } }, { "Minor chord", { 0, 3, 7 } }, { "Major chord", { 0, 4, 7 } },
                                          { "Minor 7th", { 0, 3, 7, 10 } }, { "Major 7th", { 0, 4, 7, 11 } } } };

    bool isBlackKey (int pitch)    { return ((0b010101001010 >> (pitch % 12)) & 1) != 0; }
}

//==============================================================================
class PianoRollView::Grid final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    explicit Grid (PianoRollView& v) : view (v)
    {
        setTitle ("Notes");
        scroll.setAutoHide (false);
        scroll.addListener (this);
        addChildComponent (scroll);
    }

    void refresh()
    {
        const auto steps = view.pattern.getSteps();
        firstStep = juce::jlimit (0, juce::jmax (0, steps - getStepsShown()), firstStep);
        const auto needsScroll = steps > getStepsShown();
        if (needsScroll != scroll.isVisible())
        {
            scroll.setVisible (needsScroll);
            resized();
        }
        scroll.setRangeLimits (0.0, steps, juce::dontSendNotification);
        scroll.setCurrentRange (firstStep, getStepsShown(), juce::dontSendNotification);
        repaint();
    }

    void setPlayhead (double step, bool nowPlaying)
    {
        const auto toggled = std::exchange (playing, nowPlaying) != nowPlaying;
        const auto oldArea = getHeadArea();
        const auto liveBefore = std::floor (head);
        head = step;
        if (oldArea != getHeadArea())
        {
            repaint (oldArea);
            repaint (getHeadArea());
        }
        if (toggled || (playing && liveBefore != std::floor (head)))
            repaint (noteArea.getSmallestIntegerContainer());   // notes light up as they play
    }

    void resized() override
    {
        auto area = getLocalBounds().toFloat();
        if (scroll.isVisible())
            scroll.setBounds (area.removeFromBottom (14.0f).withTrimmedLeft (keysWidth).toNearestInt());
        ruler = area.removeFromTop (20.0f).withTrimmedLeft (keysWidth);
        const auto laneHeight = juce::jlimit (46.0f, 140.0f, area.getHeight() * 0.2f);
        auto lane = area.removeFromBottom (laneHeight);
        laneLabel = lane.removeFromLeft (keysWidth);
        volumeArea = lane.withTrimmedTop (4.0f);
        keys = area.removeFromLeft (keysWidth);
        noteArea = area;
        view.setRows (juce::jlimit (12, 40, (int) (noteArea.getHeight() / 14.0f)));
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = view.pattern;
        const auto rowHeight = noteArea.getHeight() / (float) view.rows;

        // Bar numbers
        g.setColour (theme::bone);
        g.setFont (theme::typed (15.0f));
        for (int step = firstStep / stepsPerBar * stepsPerBar; step < firstStep + getStepsShown(); step += stepsPerBar)
            if (step >= firstStep)
                g.drawText (juce::String (step / stepsPerBar + 1), ruler.withX (toX (step)).withWidth (40.0f), juce::Justification::centredLeft);

        for (int row = 0; row < view.rows; ++row)
        {
            const auto pitch = view.lowest + view.rows - 1 - row;
            const auto y = noteArea.getY() + (float) row * rowHeight;
            const juce::Rectangle<float> key (keys.getX(), y, keys.getWidth(), rowHeight), strip (noteArea.getX(), y, noteArea.getWidth(), rowHeight);

            g.setColour (theme::bone);
            g.fillRect (key);
            const auto onC = pitch % 12 == 0;
            g.setColour (onC || pitch % 12 == 5 ? theme::ink : theme::faded.withAlpha (0.5f));
            g.fillRect (key.withTop (key.getBottom() - 1.0f));
            if (isBlackKey (pitch))
            {
                g.setColour (theme::ink);
                g.fillRect (key.withWidth (key.getWidth() * 0.6f));
            }
            if (pitch == heldKey)
            {
                g.setColour (theme::red);
                g.fillRect (key.withWidth (key.getWidth() * (isBlackKey (pitch) ? 0.6f : 1.0f)));
            }
            if (onC)
            {
                g.setColour (theme::ink);
                g.setFont (theme::typed (13.5f));
                g.drawText (pitchName (pitch), key.withTrimmedRight (5.0f), juce::Justification::centredRight);
            }

            g.setColour ((pitch - view.song.keyRoot + 120) % 12 == 0 ? rootRow : view.song.isInKey (pitch) ? keyRow : theme::ink);
            g.fillRect (strip);
            g.setColour (stepLine);
            g.fillRect (strip.withTop (strip.getBottom() - 1.0f));
        }

        g.setColour (theme::ink);
        g.fillRect (volumeArea);
        for (int step = firstStep; step <= firstStep + getStepsShown(); ++step)
        {
            const auto isBar = step % stepsPerBar == 0;
            g.setColour (isBar ? barLine : step % 4 == 0 ? beatLine : stepLine);
            g.fillRect (toX (step), noteArea.getY(), isBar ? 2.0f : 1.0f, noteArea.getHeight());
        }

        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (noteArea.getSmallestIntegerContainer());

            if (view.showOthers)
                for (const auto& n : view.others)
                {
                    const auto area = getArea (n).reduced (0.5f, 1.0f);
                    g.setColour (juce::Colour (0xff3a2b2d));
                    g.fillRect (area);
                    g.setColour (juce::Colour (0xff8b7577));
                    g.drawRect (area, 1.0f);
                }

            for (const auto& n : p.notes)
            {
                const auto area = getArea (n);
                const auto chosen = view.selected.contains (n.id);
                const auto live = playing && head >= n.start && head < n.start + n.length;
                g.setColour (theme::ink);
                g.fillRect (area);
                const auto inside = area.reduced (1.0f);
                g.setColour (getColour (n, chosen, live));
                g.fillRect (inside);
                g.setColour (chosen ? theme::faded : juce::Colour (0xff7d0b13));
                g.fillRect (inside.withLeft (inside.getRight() - juce::jmin (5.0f, inside.getWidth() * 0.3f)));
                if (area.getWidth() > 34.0f && rowHeight > 12.0f)
                {
                    g.setColour (theme::ink);
                    g.setFont (theme::heading (juce::jmin (16.0f, rowHeight * 0.9f)));
                    g.drawText (pitchName (n.pitch), inside.withTrimmedLeft (4.0f), juce::Justification::centredLeft);
                }
            }

            if (! box.isEmpty())
            {
                g.setColour (theme::bone.withAlpha (0.15f));
                g.fillRect (box);
                g.setColour (theme::bone);
                g.drawRect (box, 1.5f);
            }
        }

        // Volumes, with the selected ones in front
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (volumeArea.getSmallestIntegerContainer());
            for (const auto pass : { false, true })
                for (const auto& n : p.notes)
                    if (view.selected.contains (n.id) == pass)
                    {
                        const auto height = volumeArea.getHeight() * (float) n.volume * 0.01f;
                        const juce::Rectangle<float> stem (toX (n.start) + 1.0f, volumeArea.getBottom() - height, 4.0f, height);
                        g.setColour (getColour (n, pass, false));
                        g.fillRect (stem);
                        g.fillRect (stem.withWidth (12.0f).withHeight (5.0f));
                    }
        }

        g.setColour (theme::bone);
        g.setFont (theme::heading (16.0f));
        g.drawText ("Volume", laneLabel.reduced (6.0f), juce::Justification::topLeft);
        g.setColour (theme::edge);
        g.drawRect (noteArea.getUnion (keys), 1.5f);
        g.drawRect (volumeArea.getUnion (laneLabel.withTrimmedTop (4.0f)), 1.5f);

        if (p.notes.empty())
        {
            g.setColour (theme::bone);
            g.setFont (theme::heading (22.0f));
            g.drawText ("Click to add a note, or press Chords, Bassline or Melody", noteArea, juce::Justification::centred);
        }

        if (head >= 0.0)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (getHeadArea().withTrimmedTop ((int) ruler.getBottom() - getHeadArea().getY()));
        }
    }

    //==============================================================================
    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto* note = noteArea.contains (e.position) ? noteAt (e.position) : nullptr;
        setMouseCursor (note != nullptr ? (isOnEdge (*note, e.position) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                        : volumeArea.contains (e.position) ? juce::MouseCursor::UpDownResizeCursor
                                                           : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = Drag::none;

        if (keys.contains (e.position))
            return holdKey (e);

        if (ruler.contains (e.position))
        {
            drag = Drag::seek;
            return view.onSeek (std::floor (juce::jlimit (0.0, view.pattern.getSteps() - 1.0, toStep (e.position.x))));
        }

        if (volumeArea.contains (e.position))
        {
            drag = Drag::volume;
            return setVolume (e.position);
        }

        if (! noteArea.contains (e.position))
            return;

        const auto* note = noteAt (e.position);
        const auto id = note != nullptr ? note->id : 0;

        if (e.mods.isPopupMenu())
        {
            drag = Drag::erase;
            return erase (e.position);
        }

        if (e.mods.isCommandDown())
        {
            if (note == nullptr)
            {
                drag = Drag::box;
                return;
            }
            if (! view.selected.erase (id))
                view.selected.insert (id);
            return view.refresh();
        }

        if (note != nullptr)
        {
            drag = isOnEdge (*note, e.position) ? Drag::stretch : Drag::move;
            grabbed = *note;
            view.newLength = note->length;
            if (! view.selected.contains (id))
                view.selected = { id };
            view.onAudition ({ note->pitch }, note->volume);
            view.refresh();
        }
        else
        {
            drag = Drag::move;
            add (e.position);
        }
        original = view.pattern.notes;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        switch (drag)
        {
            case Drag::key:      return holdKey (e);
            case Drag::seek:     return view.onSeek (std::floor (juce::jlimit (0.0, view.pattern.getSteps() - 1.0, toStep (e.position.x))));
            case Drag::volume:   return setVolume (e.position);
            case Drag::erase:    return erase (e.position);
            case Drag::move:     return moveNotes (e);
            case Drag::stretch:  return stretchNotes (e);
            case Drag::none:     return;
            case Drag::box:      break;
        }

        box = juce::Rectangle<float> (e.mouseDownPosition, e.position).getIntersection (noteArea);
        view.selected.clear();
        for (const auto& n : view.pattern.notes)
            if (getArea (n).intersects (box))
                view.selected.insert (n.id);
        view.refresh();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        drag = Drag::none;
        box = {};
        heldKey = -1;
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const auto sideways = e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
        turned += (std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? -wheel.deltaX : wheel.deltaY) * (sideways ? 16.0f : 8.0f);
        const auto whole = (int) turned;
        turned -= (float) whole;
        if (whole == 0)
            return;

        if (! sideways)
            return view.moveView (whole);
        firstStep -= whole;
        refresh();
    }

private:
    enum class Drag { none, key, seek, volume, erase, box, move, stretch };

    static constexpr float keysWidth = 64.0f;
    int getStepsShown() const                  { return juce::jmin (4 * stepsPerBar, view.pattern.getSteps()); }
    float toX (double step) const              { return noteArea.getX() + (float) ((step - firstStep) / getStepsShown()) * noteArea.getWidth(); }
    double toStep (float x) const              { return firstStep + (double) (x - noteArea.getX()) / noteArea.getWidth() * getStepsShown(); }
    int toPitch (float y) const                { return view.lowest + view.rows - 1 - juce::jlimit (0, view.rows - 1, (int) std::floor ((y - noteArea.getY()) / noteArea.getHeight() * (float) view.rows)); }

    juce::Rectangle<float> getArea (const Note& n) const
    {
        const auto height = noteArea.getHeight() / (float) view.rows;
        const auto y = noteArea.getY() + (float) (view.lowest + view.rows - 1 - n.pitch) * height;
        return juce::Rectangle<float>::leftTopRightBottom (toX (n.start), y, toX (n.start + n.length), y + height);
    }

    juce::Rectangle<int> getHeadArea() const
    {
        const auto x = (int) toX (head);
        return head < 0.0 || x < (int) noteArea.getX() || x > (int) noteArea.getRight()
                   ? juce::Rectangle<int>() : juce::Rectangle<int> (x, (int) ruler.getY(), 3, (int) (noteArea.getBottom() - ruler.getY()));
    }

    static juce::Colour getColour (const Note& n, bool chosen, bool live)
    {
        return live ? juce::Colours::white : chosen ? theme::bone : juce::Colour (0xff96222a).interpolatedWith (theme::redText, (float) n.volume * 0.01f);
    }

    const Note* noteAt (juce::Point<float> at) const
    {
        const auto& notes = view.pattern.notes;
        const auto found = std::find_if (notes.rbegin(), notes.rend(), [&] (const Note& n) { return getArea (n).contains (at); });
        return found == notes.rend() ? nullptr : &*found;
    }

    bool isOnEdge (const Note& n, juce::Point<float> at) const
    {
        const auto area = getArea (n);
        return area.getRight() - at.x < juce::jmin (8.0f, area.getWidth() * 0.35f);
    }

    void holdKey (const juce::MouseEvent& e)
    {
        drag = Drag::key;
        if (std::exchange (heldKey, toPitch (e.position.y)) != heldKey)
            view.onAudition ({ heldKey }, 80);
        repaint();
    }

    void erase (juce::Point<float> at)
    {
        if (const auto* note = noteAt (at))
            view.editNotes ([id = note->id] (Notes& notes) { std::erase_if (notes, [id] (const Note& n) { return n.id == id; }); });
    }

    void add (juce::Point<float> at)
    {
        const auto steps = view.pattern.getSteps();
        const auto start = juce::jlimit (0, steps - 1, (int) std::floor (toStep (at.x) / view.snap) * view.snap);
        const auto root = view.fit (toPitch (at.y));
        Notes made;
        std::vector<int> pitches;

        const auto& chord = chords[(size_t) view.stamp].steps;
        for (int i = 0; i < (int) chord.size(); ++i)
        {
            Note n;
            n.pitch = view.stayInKey ? view.climb (root, i * 2) : root + chord[(size_t) i];
            n.start = start;
            n.length = juce::jmin (view.newLength, steps - start);
            if (n.pitch > Note::maxPitch || std::find (pitches.begin(), pitches.end(), n.pitch) != pitches.end())
                continue;
            pitches.push_back (n.pitch);
            made.push_back (n);
        }

        grabbed = made.front();
        view.selected.clear();
        for (const auto& n : made)
            view.selected.insert (n.id);
        view.editNotes ([made] (Notes& notes) { notes.insert (notes.end(), made.begin(), made.end()); });
        view.onAudition (pitches, grabbed.volume);
    }

    // Works from how the notes were when the drag began, so nothing is lost by dragging too far and back
    template <typename Change>
    void changeOriginal (Change&& change)
    {
        auto next = original;
        for (auto& n : next)
            if (view.selected.contains (n.id))
                change (n);
        if (next != view.pattern.notes)
            view.editNotes ([next] (Notes& notes) { notes = next; });
    }

    int getStepsDragged (const juce::MouseEvent& e) const
    {
        return juce::roundToInt ((toStep (e.position.x) - toStep (e.mouseDownPosition.x)) / view.snap) * view.snap;
    }

    void moveNotes (const juce::MouseEvent& e)
    {
        auto steps = getStepsDragged (e), pitches = toPitch (e.position.y) - toPitch (e.mouseDownPosition.y);
        for (const auto& n : original)
            if (view.selected.contains (n.id))
            {
                steps = juce::jlimit (-n.start, juce::jmax (0, view.pattern.getSteps() - n.length - n.start), steps);
                pitches = juce::jlimit (-n.pitch, Note::maxPitch - n.pitch, pitches);
            }

        // In key, every note moves by as many notes of the key as the one being held, so chords stay chords
        auto climbed = pitches;
        if (view.stayInKey)
        {
            const auto target = view.fit (grabbed.pitch + pitches);
            climbed = 0;
            for (int p = juce::jmin (grabbed.pitch, target) + 1; p <= juce::jmax (grabbed.pitch, target); ++p)
                climbed += view.song.isInKey (p) ? 1 : 0;
            if (target < grabbed.pitch)
                climbed = view.song.isInKey (grabbed.pitch) ? -climbed : -climbed - 1;
        }

        const auto pitchOf = [&] (const Note& n) { return pitches == 0 ? n.pitch : view.climb (n.pitch, climbed); };
        const auto heard = pitchOf (grabbed);
        changeOriginal ([&] (Note& n) { n.start += steps; n.pitch = pitchOf (n); });

        if (std::exchange (lastHeard, heard) != heard && e.mouseWasDraggedSinceMouseDown())
            view.onAudition ({ heard }, grabbed.volume);
    }

    void stretchNotes (const juce::MouseEvent& e)
    {
        const auto steps = getStepsDragged (e);
        changeOriginal ([&] (Note& n)
        {
            n.length = juce::jlimit (juce::jmin (view.snap, n.length), view.pattern.getSteps() - n.start, n.length + steps);
            if (n.id == grabbed.id)
                view.newLength = n.length;
        });
    }

    // Changes the notes that start nearest the mouse: the selected ones if there are any, or else all of them
    void setVolume (juce::Point<float> at)
    {
        const auto& notes = view.pattern.notes;
        if (notes.empty())
            return;

        const auto step = toStep (at.x - 4.0f);
        const auto distance = [step] (const Note& n) { return std::abs (n.start - step); };
        const auto nearest = std::min_element (notes.begin(), notes.end(), [&] (const Note& a, const Note& b) { return distance (a) < distance (b); })->start;
        const auto anySelected = std::any_of (notes.begin(), notes.end(), [&] (const Note& n) { return n.start == nearest && view.selected.contains (n.id); });
        const auto volume = juce::jlimit (1, 100, juce::roundToInt ((volumeArea.getBottom() - at.y) / volumeArea.getHeight() * 100.0f));

        view.editNotes ([=, chosen = view.selected] (Notes& all)
        {
            for (auto& n : all)
                if (n.start == nearest && (! anySelected || chosen.contains (n.id)))
                    n.volume = volume;
        });
    }

    void scrollBarMoved (juce::ScrollBar*, double start) override
    {
        firstStep = juce::roundToInt (start);
        repaint();
    }

    PianoRollView& view;
    juce::ScrollBar scroll { false };
    juce::Rectangle<float> ruler, keys, noteArea, laneLabel, volumeArea, box;
    Notes original;
    Note grabbed;
    Drag drag = Drag::none;
    double head = -1.0;
    bool playing = false;
    float turned = 0.0f;
    int firstStep = 0, heldKey = -1, lastHeard = -1;
};

//==============================================================================
class PianoRollView::RollSheet final : public juce::Component
{
public:
    explicit RollSheet (PianoRollView& v) : grid (v), view (v)
    {
        for (size_t i = 0; i < snaps.size(); ++i)
            setUpButton (*this, snaps[i], "Notes line up to this", [this, i] { view.snap = 1 << i; view.refresh(); });

        key.setTitle ("Key");
        key.setWantsKeyboardFocus (false);
        for (int minor = 1; minor >= 0; --minor)
            for (int root = 0; root < 12; ++root)
                key.addItem (pitchName (root).dropLastCharacters (1) + (minor ? " minor" : " major"), 1 + root + (minor ? 0 : 12));
        key.onChange = [this]
        {
            const auto choice = key.getSelectedId() - 1;
            view.onEdit ([choice] (Song& s) { s.keyRoot = choice % 12; s.keyMinor = choice < 12; });
        };
        addAndMakeVisible (key);

        setUpButton (*this, lock, "New and moved notes always land in the key", [this] { view.stayInKey = ! view.stayInKey; view.refresh(); });
        setUpButton (*this, others, "Show what your other synths play at the same time, in grey", [this] { view.showOthers = ! view.showOthers; view.refresh(); });
        setUpButton (*this, down, "Show lower notes (or turn the mouse wheel)", [this] { view.moveView (-12); });
        setUpButton (*this, up, "Show higher notes (or turn the mouse wheel)", [this] { view.moveView (12); });
        addAndMakeVisible (grid);
    }

    void refresh()
    {
        for (size_t i = 0; i < snaps.size(); ++i)
            snaps[i].setToggleState (view.snap == 1 << i, juce::dontSendNotification);
        key.setSelectedId (1 + view.song.keyRoot + (view.song.keyMinor ? 0 : 12), juce::dontSendNotification);
        lock.setToggleState (view.stayInKey, juce::dontSendNotification);
        others.setToggleState (view.showOthers, juce::dontSendNotification);

        grid.refresh();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::bone);
        g.setFont (theme::heading (18.0f));
        g.drawText ("Snap", snapLabel, juce::Justification::centredLeft);
        g.drawText ("Key", keyLabel, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto tools = area.removeFromTop (30);
        const auto place = [&tools] (juce::Component& c, int width, int gap) { c.setBounds (tools.removeFromLeft (width)); tools.removeFromLeft (gap); };
        snapLabel = tools.removeFromLeft (40);
        for (auto& s : snaps)
            place (s, getButtonWidth (s.getButtonText()), 5);
        tools.removeFromLeft (9);
        keyLabel = tools.removeFromLeft (32);
        place (key, 104, 14);
        place (lock, getButtonWidth (lock.getButtonText()), 6);
        place (others, getButtonWidth (others.getButtonText()), 14);
        place (down, getButtonWidth (down.getButtonText()), 5);
        place (up, getButtonWidth (up.getButtonText()), 0);
        area.removeFromTop (6);
        grid.setBounds (area);
    }

    Grid grid;

private:
    PianoRollView& view;
    std::array<juce::TextButton, 3> snaps { juce::TextButton ("Step"), juce::TextButton ("Half beat"), juce::TextButton ("Beat") };
    juce::ComboBox key;
    juce::TextButton lock { "Stay in key" }, others { "Show other parts" }, down { "Octave down" }, up { "Octave up" };
    juce::Rectangle<int> snapLabel, keyLabel;
};

//==============================================================================
class PianoRollView::NoteSheet final : public juce::Component
{
public:
    explicit NoteSheet (PianoRollView& v) : view (v)
    {
        volume.setTitle ("Note volume");
        volume.setRange (1.0, 100.0, 1.0);
        volume.setWantsKeyboardFocus (false);
        volume.setColour (juce::Slider::thumbColourId, theme::bone);
        volume.setColour (juce::Slider::trackColourId, theme::red);
        volume.setColour (juce::Slider::backgroundColourId, theme::edge);
        volume.onValueChange = [this] { view.changeSelected ([v = (int) volume.getValue()] (Note& n) { n.volume = v; }); };
        addAndMakeVisible (volume);

        const auto action = [this] (size_t i, const char* name, const char* tip, std::function<void()> go)
        {
            actions[i].setButtonText (name);
            setUpButton (*this, actions[i], tip, std::move (go));
        };
        const auto change = [this] (std::function<void (Note&, int snap, int steps)> how)
        {
            return [this, how] { view.changeSelected ([&] (Note& n) { how (n, view.snap, view.pattern.getSteps()); }); };
        };
        action (0, "Earlier", "Left arrow", change ([] (Note& n, int snap, int) { n.start = juce::jmax (0, n.start - snap); }));
        action (1, "Later", "Right arrow", change ([] (Note& n, int snap, int steps) { n.start = juce::jmin (steps - n.length, n.start + snap); }));
        action (2, "Shorter", "", change ([] (Note& n, int snap, int) { n.length = juce::jmax (1, n.length - snap); }));
        action (3, "Longer", "", change ([] (Note& n, int snap, int steps) { n.length = juce::jmin (steps - n.start, n.length + snap); }));
        action (4, "Octave up", "Ctrl+Up", change ([] (Note& n, int, int) { if (n.pitch + 12 <= Note::maxPitch) n.pitch += 12; }));
        action (5, "Octave down", "Ctrl+Down", change ([] (Note& n, int, int) { if (n.pitch >= 12) n.pitch -= 12; }));
        action (6, "Duplicate", "Copies it to just after itself (Ctrl+D)", [this] { view.duplicateSelected(); });
        action (7, "Delete", "Or right-click a note", [this] { view.deleteSelected(); });
        actions[6].setTitle ("Duplicate notes");
        actions[7].setTitle ("Delete notes");

        for (size_t i = 0; i < stamps.size(); ++i)
        {
            stamps[i].setButtonText (chords[i].name);
            setUpButton (*this, stamps[i], "What one click adds", [this, i] { view.stamp = (int) i; view.refresh(); });
        }

        setUpButton (*this, writers[0], "Writes a chord progression in your key. Press again for another. Right-click to choose dark, sad or hopeful", [this] { view.write (Note::By::chords); });
        setUpButton (*this, writers[1], "Writes a bassline that follows the chords your synths play here. Press again for another. Right-click for calm or busy", [this] { view.write (Note::By::bass); });
        setUpButton (*this, writers[2], "Writes a melody that fits the chords your synths play here. Press again for another. Right-click for calm or busy", [this] { view.write (Note::By::melody); });
        writers[0].choices = { "Any feel", "Dark", "Sad", "Hopeful" };
        writers[1].choices = writers[2].choices = { "Any pace", "Calm", "In between", "Busy" };
        writers[0].getChoice = [this] { return (int) view.feel; };
        writers[0].onChoice = [this] (int c) { view.feel = (Writer::Feel) c; view.write (Note::By::chords); };
        for (size_t i = 1; i < 3; ++i)
        {
            writers[i].getChoice = [this, i] { return (int) view.paces[i - 1]; };
            writers[i].onChoice = [this, i] (int c) { view.paces[i - 1] = (Writer::Pace) c; view.write (i == 1 ? Note::By::bass : Note::By::melody); };
        }
        for (auto& w : writers)
        {
            w.setTitle ("Write " + w.getButtonText().toLowerCase());
            w.setColour (juce::TextButton::buttonColourId, theme::blood);
        }
    }

    void refresh()
    {
        const auto& notes = view.pattern.notes;
        const auto count = std::count_if (notes.begin(), notes.end(), [this] (const Note& n) { return view.selected.contains (n.id); });
        const auto first = std::find_if (notes.begin(), notes.end(), [this] (const Note& n) { return view.selected.contains (n.id); });
        const auto any = first != notes.end();

        heading = count == 0 ? juce::String ("No note selected") : count == 1 ? "Selected: " + pitchName (first->pitch) : "Selected: " + juce::String (count) + " notes";
        starts = any ? "bar " + juce::String (first->start / stepsPerBar + 1) + ", step " + juce::String (first->start % stepsPerBar + 1) : "-";
        length = any ? juce::String (first->length) + (first->length == 1 ? " step" : " steps") : "-";
        loudness = any ? juce::String (first->volume) + "%" : "-";
        volume.setEnabled (any);
        volume.setValue (any ? first->volume : 80, juce::dontSendNotification);
        for (auto& a : actions)
            a.setEnabled (any);
        for (size_t i = 0; i < stamps.size(); ++i)
            stamps[i].setToggleState (view.stamp == (int) i, juce::dontSendNotification);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::bone);
        g.setFont (theme::heading (20.0f));
        g.drawText (heading, title, juce::Justification::centredLeft);
        g.setFont (theme::typed (15.0f));
        g.drawText (loudness, title, juce::Justification::centredRight);
        auto area = facts;
        const std::array<std::pair<const char*, juce::String>, 2> lines { { { "Starts", starts }, { "Length", length } } };
        for (const auto& [label, value] : lines)
        {
            const auto line = area.removeFromTop (facts.getHeight() / 2);
            g.setFont (theme::heading (18.0f));
            g.drawText (label, line, juce::Justification::centredLeft);
            g.setFont (theme::typed (15.0f));
            g.drawText (value, line.withTrimmedLeft (60), juce::Justification::centredRight);
            g.setColour (theme::edge);
            g.fillRect (line.withTop (line.getBottom() - 1).withHeight (1));
            g.setColour (theme::bone);
        }
        for (const auto& [text, where] : { std::pair ("One click adds", addTitle), { "Write for me", writeTitle } })
        {
            g.setColour (theme::bone);
            g.setFont (theme::heading (20.0f));
            g.drawText (text, where, juce::Justification::centredLeft);
            g.setColour (theme::red);
            g.fillRect (where.withTop (where.getBottom() - 2));
        }
        g.setColour (theme::faded);
        g.setFont (theme::typed (13.0f));
        g.drawFittedText (view.written, writeTitle.withTrimmedLeft (102), juce::Justification::centredRight, 1, 0.75f);
    }

    void resized() override
    {
        // Where the note is only shows if there's room, as the picture shows it too
        auto area = getLocalBounds();
        const auto roomy = area.getHeight() >= 410;
        const auto unit = juce::jlimit (25, 36, (area.getHeight() - (roomy ? 208 : 142)) / 8);
        title = area.removeFromTop (28);
        facts = area.removeFromTop (roomy ? 60 : 0);
        volume.setBounds (area.removeFromTop (28));
        area.removeFromTop (6);
        const auto place = [&] (juce::Component& a, juce::Component* b)
        {
            auto row = area.removeFromTop (unit).withTrimmedBottom (4);
            a.setBounds (b != nullptr ? row.removeFromLeft ((row.getWidth() - 6) / 2) : row);
            if (b != nullptr)
                b->setBounds (row.withTrimmedLeft (6));
        };
        for (size_t i = 0; i < actions.size(); i += 2)
            place (actions[i], &actions[i + 1]);
        area.removeFromTop (4);
        addTitle = area.removeFromTop (28);
        area.removeFromTop (6);
        place (stamps[0], nullptr);
        place (stamps[1], &stamps[2]);
        place (stamps[3], &stamps[4]);
        area.removeFromTop (4);
        writeTitle = area.removeFromTop (28);
        area.removeFromTop (6);
        auto row = area.removeFromTop (unit).withTrimmedBottom (4);
        for (int left = 3; auto& w : writers)
        {
            w.setBounds (row.removeFromLeft ((row.getWidth() - 5 * (left - 1)) / left));
            row.removeFromLeft (5);
            --left;
        }
    }

private:
    // A press writes, and a right-click chooses what kind first
    struct WriteButton final : public juce::TextButton
    {
        using TextButton::TextButton;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu())
                return TextButton::mouseDown (e);
            juce::PopupMenu menu;
            for (int i = 0; i < choices.size(); ++i)
                menu.addItem (choices[i], true, getChoice() == i, [self = SafePointer<WriteButton> (this), i] { if (self != nullptr) self->onChoice (i); });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*this));
        }

        juce::StringArray choices;
        std::function<int()> getChoice;
        std::function<void (int)> onChoice;
    };

    PianoRollView& view;
    std::array<WriteButton, 3> writers { WriteButton ("Chords"), WriteButton ("Bassline"), WriteButton ("Melody") };
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::array<juce::TextButton, 8> actions;
    std::array<juce::TextButton, 5> stamps;
    juce::String heading, starts, length, loudness;
    juce::Rectangle<int> title, facts, addTitle, writeTitle;
};

//==============================================================================
PianoRollView::PianoRollView() : roll (std::make_unique<RollSheet> (*this)), form (std::make_unique<NoteSheet> (*this))
{
    addAndMakeVisible (*roll);
    addAndMakeVisible (*form);
}

PianoRollView::~PianoRollView() = default;

// Every note other synths play while this pattern first goes round, placed as if they were in it
static std::vector<Note> findOthers (const Song& song, const Pattern& pattern)
{
    std::vector<Note> found;
    const auto here = std::find_if (song.clips.begin(), song.clips.end(), [&] (const Clip& c) { return c.pattern == pattern.id; });
    if (here == song.clips.end())
        return found;
    const auto zero = here->start - here->offset, steps = pattern.getSteps();
    for (const auto& c : song.clips)
    {
        const auto* p = song.find (c.pattern);
        if (p == nullptr || p->kind != Pattern::Kind::notes || c.track == here->track || c.muted || c.start >= zero + steps || c.getEnd() <= zero)
            continue;
        for (int turn = c.start - c.offset; turn < juce::jmin (c.getEnd(), zero + steps); turn += p->getSteps())
            for (auto n : p->notes)
            {
                const auto start = turn + n.start, end = juce::jmin (start + n.length, c.getEnd());
                if (start < c.start || start >= c.getEnd() || start < zero || start >= zero + steps)
                    continue;
                n.start = start - zero;
                n.length = juce::jmin (end - zero, steps) - n.start;
                found.push_back (n);
            }
    }
    return found;
}

void PianoRollView::setSong (const Song& newSong, std::uint32_t id)
{
    song = newSong;
    const auto changed = id != pattern.id;
    if (const auto* p = song.find (id))
        pattern = *p;
    others = findOthers (song, pattern);

    if (changed)
    {
        selected.clear();
        written.clear();
        showNotes();
    }
    std::erase_if (selected, [this] (std::uint32_t note) { return std::none_of (pattern.notes.begin(), pattern.notes.end(), [=] (const Note& n) { return n.id == note; }); });
    refresh();
}

void PianoRollView::showNotes()
{
    // An empty melody starts around the middle of the keyboard
    if (pattern.notes.empty())
        lowest = 60 - rows / 2;
    else
    {
        const auto [low, high] = std::minmax_element (pattern.notes.begin(), pattern.notes.end(), [] (const Note& a, const Note& b) { return a.pitch < b.pitch; });
        lowest = juce::jlimit (0, Note::maxPitch + 1 - rows, (low->pitch + high->pitch + 1 - rows) / 2);
    }
}

void PianoRollView::refresh()
{
    roll->refresh();
    form->refresh();
}

void PianoRollView::setPlayhead (double step, bool playing)    { roll->grid.setPlayhead (step, playing); }

void PianoRollView::moveView (int semitones)
{
    lowest = juce::jlimit (0, Note::maxPitch + 1 - rows, lowest + semitones);
    roll->grid.repaint();
}

// Keeps the same notes in the middle
void PianoRollView::setRows (int count)
{
    lowest = juce::jlimit (0, Note::maxPitch + 1 - count, lowest + (rows - count) / 2);
    rows = count;
}

int PianoRollView::fit (int pitch) const    { return stayInKey && ! song.isInKey (pitch) ? juce::jmax (0, pitch - 1) : pitch; }

int PianoRollView::climb (int pitch, int notes) const
{
    const auto way = notes < 0 ? -1 : 1;
    for (int left = std::abs (notes); left > 0;)
    {
        auto next = pitch + way;
        while (stayInKey && next >= 0 && next <= Note::maxPitch && ! song.isInKey (next))
            next += way;
        if (next < 0 || next > Note::maxPitch)
            break;
        pitch = next;
        --left;
    }
    return pitch;
}

void PianoRollView::editNotes (std::function<void (Notes&)> change)
{
    onEdit ([id = pattern.id, change = std::move (change)] (Song& s)
    {
        if (auto* p = s.find (id))
            change (p->notes);
    });
}

void PianoRollView::write (Note::By by)
{
    // What it has to fit: everything else that plays here, but only the chords if some were written. What any of the buttons wrote in this
    // clip before is on its way out.
    auto around = others;
    std::copy_if (pattern.notes.begin(), pattern.notes.end(), std::back_inserter (around), [] (const Note& n) { return n.by == Note::By::you; });
    if (std::any_of (around.begin(), around.end(), [] (const Note& n) { return n.by == Note::By::chords; }))
        std::erase_if (around, [] (const Note& n) { return n.by != Note::By::chords; });

    const auto steps = pattern.getSteps();
    Writer writer (song, random);
    const auto there = by == Note::By::chords ? Writer::Chords() : writer.findChords (around, steps);

    // Never the same twice in a row
    Writer::Chords progression;
    Notes made;
    const auto isSame = [&]
    {
        std::vector<std::array<int, 3>> now, next;
        for (const auto& n : pattern.notes)
            if (n.by == by)
                now.push_back ({ n.start, n.pitch, n.length });
        for (const auto& n : made)
            next.push_back ({ n.start, n.pitch, n.length });
        std::sort (now.begin(), now.end());
        std::sort (next.begin(), next.end());
        return now == next;
    };
    for (int tries = 0; tries < 10 && (tries == 0 || isSame()); ++tries)
    {
        progression = there.empty() ? writer.makeProgression (steps, feel) : there;
        made = by == Note::By::chords ? writer.writeChords (progression, steps)
             : by == Note::By::bass   ? writer.writeBass (progression, steps, paces[0])
                                      : writer.writeMelody (progression, steps, paces[1]);
    }
    for (auto& n : made)
        n.by = by;

    selected.clear();
    onWrite ([id = pattern.id, made] (Song& s)
    {
        if (auto* p = s.find (id))
        {
            std::erase_if (p->notes, [] (const Note& n) { return n.by != Note::By::you; });
            p->notes.insert (p->notes.end(), made.begin(), made.end());
        }
    }, by == Note::By::chords);
    written = writer.describe (progression);
    showNotes();
    refresh();
}

void PianoRollView::changeSelected (std::function<void (Note&)> change)
{
    editNotes ([&] (Notes& notes)
    {
        for (auto& n : notes)
            if (selected.contains (n.id))
                change (n);
    });
}

void PianoRollView::duplicateSelected()
{
    Notes copies;
    auto from = pattern.getSteps(), to = 0;
    for (const auto& n : pattern.notes)
        if (selected.contains (n.id))
        {
            copies.push_back (n);
            from = juce::jmin (from, n.start);
            to = juce::jmax (to, n.start + n.length);
        }

    // Moved along by their whole length, so a riff repeats in time
    std::erase_if (copies, [&] (Note& n)
    {
        n.id = Note::newId();
        n.start += to - from;
        return n.start + n.length > pattern.getSteps();
    });
    if (copies.empty())
        return;

    selected.clear();
    for (const auto& n : copies)
        selected.insert (n.id);
    editNotes ([copies] (Notes& notes) { notes.insert (notes.end(), copies.begin(), copies.end()); });
}

void PianoRollView::deleteSelected()
{
    editNotes ([chosen = selected] (Notes& notes) { std::erase_if (notes, [&] (const Note& n) { return chosen.contains (n.id); }); });
}

bool PianoRollView::handleKey (const juce::KeyPress& key)
{
    using juce::KeyPress;
    constexpr auto ctrl = juce::ModifierKeys::commandModifier;
    const auto steps = pattern.getSteps();

    if (key == KeyPress ('a', ctrl, 0))
    {
        for (const auto& n : pattern.notes)
            selected.insert (n.id);
        refresh();
        return true;
    }

    if (selected.empty())
        return false;

    const auto shift = [this] (int by) { changeSelected ([by] (Note& n) { n.pitch = juce::jlimit (0, Note::maxPitch, n.pitch + by); }); };

    if (key == KeyPress (KeyPress::deleteKey) || key == KeyPress (KeyPress::backspaceKey))    deleteSelected();
    else if (key == KeyPress ('d', ctrl, 0))                    duplicateSelected();
    else if (key == KeyPress (KeyPress::leftKey))               changeSelected ([this] (Note& n) { n.start = juce::jmax (0, n.start - snap); });
    else if (key == KeyPress (KeyPress::rightKey))              changeSelected ([this, steps] (Note& n) { n.start = juce::jmin (steps - n.length, n.start + snap); });
    else if (key == KeyPress (KeyPress::upKey))                 changeSelected ([this] (Note& n) { n.pitch = climb (n.pitch, 1); });
    else if (key == KeyPress (KeyPress::downKey))               changeSelected ([this] (Note& n) { n.pitch = climb (n.pitch, -1); });
    else if (key == KeyPress (KeyPress::upKey, ctrl, 0))        shift (12);
    else if (key == KeyPress (KeyPress::downKey, ctrl, 0))      shift (-12);
    else return false;

    return true;
}

void PianoRollView::resized()
{
    auto area = getLocalBounds().reduced (12, 6);
    form->setBounds (area.removeFromRight (236));
    area.removeFromRight (16);
    roll->setBounds (area);
}

} // namespace deadbeat
