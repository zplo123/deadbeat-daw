#include "PlaylistView.h"

namespace deadbeat
{

namespace
{
    constexpr int headWidth = 212, sectionHeight = 24, rowHeight = 52, headerHeight = 74;
}

//==============================================================================
class PlaylistView::Timeline final : public juce::Component, public juce::FileDragAndDropTarget, private juce::ScrollBar::Listener
{
public:
    explicit Timeline (PlaylistView& v) : view (v)
    {
        setTitle ("Song");
        for (auto* bar : { &across, &down })
        {
            bar->setAutoHide (false);
            bar->addListener (this);
            addChildComponent (*bar);
        }
        setUpButton (*this, addTrack, "Add a drum machine, a synth or an audio track", [this] { view.onAddTrack (addTrack); });
        addTrack.setColour (juce::TextButton::buttonColourId, theme::blood);
    }

    void refresh()
    {
        firstRow = juce::jlimit (0, juce::jmax (0, getNumTracks() - getRowsShown()), firstRow);
        // Spare ones are hidden rather than deleted, as one may be in the middle of removing its track
        while ((int) heads.size() < getNumTracks())
            addChildComponent (*heads.emplace_back (std::make_unique<Head> (*this)));
        for (int i = 0; i < (int) heads.size(); ++i)
        {
            const auto row = i - firstRow;
            const auto y = rowTop (row);
            heads[(size_t) i]->setVisible (i < getNumTracks() && row >= 0 && y < (float) lanes.getBottom());
            if (i < getNumTracks())
                heads[(size_t) i]->show (view.song.tracks[(size_t) i]);
            heads[(size_t) i]->setBounds (0, (int) y, headWidth - 6, juce::jmin (rowHeight - 1, lanes.getBottom() - (int) y));
        }

        const auto bars = getBarsAvailable();
        firstStep = juce::jlimit (0, juce::jmax (0, bars - barsShown) * stepsPerBar, firstStep);
        across.setVisible (bars > barsShown || barsShown < 32);
        across.setRangeLimits (0.0, bars, juce::dontSendNotification);
        across.setCurrentRange ((double) firstStep / stepsPerBar, barsShown, juce::dontSendNotification);
        down.setVisible (getNumTracks() > getRowsShown());
        down.setRangeLimits (0.0, getNumTracks(), juce::dontSendNotification);
        down.setCurrentRange (firstRow, getRowsShown(), juce::dontSendNotification);
        repaint();
    }

    void setPlayhead (double step, bool playing)
    {
        const auto before = getHeadArea();
        view.head = step;

        // Turn the page when playback runs off it
        if (playing && drag == Drag::none && step >= 0.0 && (step < firstStep || step >= firstStep + barsShown * stepsPerBar))
        {
            firstStep = (int) step / (4 * stepsPerBar) * 4 * stepsPerBar;
            return refresh();
        }

        if (before != getHeadArea())
        {
            if (view.takeStep >= 0)
                repaint (getTakeArea().getSmallestIntegerContainer().expanded (4));
            repaint (before);
            repaint (getHeadArea());
            repaint (sections);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        down.setBounds (area.removeFromRight (12).withTrimmedTop (sectionHeight + 20).withTrimmedBottom (14));
        area.removeFromRight (2);
        across.setBounds (area.removeFromBottom (12).withTrimmedLeft (headWidth));
        area.removeFromBottom (2);
        addTrack.setBounds (area.withSize (headWidth - 10, sectionHeight + 16));
        sections = area.removeFromTop (sectionHeight).withTrimmedLeft (headWidth);
        ruler = area.removeFromTop (20).withTrimmedLeft (headWidth);
        lanes = area.withTrimmedLeft (headWidth);
        refresh();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::ink);
        g.fillRect (lanes);
        for (int i = 0; i < getNumTracks(); ++i)
            if (view.song.tracks[(size_t) i].id == view.chosenTrack)
            {
                g.setColour (theme::pane);
                g.fillRect (lanes.toFloat().getIntersection (getRowArea (i - firstRow)));
            }

        // The part that loops
        if (view.loopLength > 0)
        {
            g.setColour (theme::blood);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (toX (view.loopStart), (float) ruler.getY(), toX (view.loopStart + view.loopLength), (float) ruler.getBottom()).getIntersection (ruler.toFloat()));
        }

        for (int bar = firstStep / stepsPerBar; bar <= firstStep / stepsPerBar + barsShown; ++bar)
        {
            const auto x = toX (bar * stepsPerBar);
            if (x < (float) lanes.getX() - 1.0f)
                continue;
            g.setColour (bar % 4 == 0 ? juce::Colour (0xff4d2a2e) : juce::Colour (0xff201315));
            g.fillRect (x, (float) lanes.getY(), bar % 4 == 0 ? 1.5f : 1.0f, (float) lanes.getHeight());
            if (bar % (barsShown > 64 ? 8 : 4) == 0 || barsShown <= 16)
            {
                g.setColour (theme::bone);
                g.setFont (theme::typed (14.5f));
                if (x < (float) lanes.getRight() - 20.0f)
                    g.drawText (juce::String (bar + 1), ruler.withX ((int) x + 1).withWidth (44), juce::Justification::centredLeft);
            }
        }

        g.setColour (theme::rule);
        for (int row = 1; row <= getNumTracks() - firstRow && rowTop (row) <= (float) lanes.getBottom(); ++row)
            g.fillRect (0.0f, rowTop (row) - 1.0f, (float) lanes.getRight(), 1.0f);
        g.setColour (theme::edge);
        g.fillRect (0, lanes.getY() - 1, lanes.getRight(), 1);

        paintSections (g);

        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (lanes);
            const auto visible = g.getClipBounds().toFloat();
            paintEmptyTracks (g);
            for (const auto& clip : view.song.clips)
                if (const auto area = getArea (clip); area.intersects (visible))
                    if (const auto* pattern = view.song.find (clip.pattern))
                        paintClip (g, area, clip, *pattern);

            if (const auto* choice = view.picker.getPicked(); ghost.track != 0 && choice != nullptr)
            {
                const auto area = getArea (ghost);
                g.setColour (theme::bone.withAlpha (0.12f));
                g.fillRect (area);
                g.setColour (theme::bone.withAlpha (0.7f));
                g.drawRect (area, 1.5f);
                g.setFont (theme::heading (16.0f));
                g.drawText ("Paste " + choice->name, area.reduced (6.0f, 3.0f), juce::Justification::topLeft);
            }

            if (view.takeStep >= 0)
            {
                const auto area = getTakeArea();
                g.setColour (theme::red);
                g.fillRect (area);
                g.setColour (theme::ink);
                g.setFont (theme::heading (18.0f));
                g.drawText ("Recording", area.withTrimmedLeft (7.0f), juce::Justification::centredLeft);
            }

            if (view.song.tracks.empty())
            {
                g.setColour (theme::bone);
                g.setFont (theme::heading (22.0f));
                g.drawText ("Press + Add track to start", lanes, juce::Justification::centred);
            }
        }

        if (drag == Drag::box)
        {
            g.setColour (juce::Colours::white.withAlpha (0.1f));
            g.fillRect (box);
            g.setColour (juce::Colours::white);
            g.drawRect (box, 1.0f);
        }

        g.setColour (juce::Colours::white);
        g.fillRect (getHeadArea());
    }

    //==============================================================================
    // Where the picked pattern would go
    void setGhost (const Clip& next)
    {
        if (next.track == ghost.track && next.start == ghost.start && next.length == ghost.length)
            return;
        for (const auto& c : { ghost, next })
            if (c.track != 0)
                repaint (getArea (c).getSmallestIntegerContainer().expanded (2));
        ghost = next;
    }

    void mouseExit (const juce::MouseEvent&) override    { setGhost ({}); }

    void mouseMove (const juce::MouseEvent& e) override
    {
        Clip next;
        const auto* choice = view.picker.getPicked();
        const auto* track = choice != nullptr && lanes.contains (e.getPosition()) && clipAt (e.position) == nullptr ? trackAt (e.position.y) : nullptr;
        if (track != nullptr && track->kind == choice->pattern.kind)
        {
            next.start = snapAt (e.position.x);
            next.length = view.song.getRoomFrom (track->id, next.start, choice->length);
            next.track = next.length > 0 ? track->id : 0;
        }
        setGhost (next);

        const auto* clip = lanes.contains (e.getPosition()) ? clipAt (e.position) : nullptr;
        const auto* sound = clip != nullptr ? view.song.find (clip->pattern) : nullptr;
        const auto onMenu = sound != nullptr && sound->kind == Pattern::Kind::audio && getMenuArea (getArea (*clip)).contains (e.position);
        setMouseCursor (clip == nullptr || onMenu ? juce::MouseCursor::NormalCursor : edgeAt (*clip, e.position) != 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                                                                         : juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = Drag::none;
        copying = moved = onlyOne = false;
        const auto at = e.getPosition();

        if (sections.contains (at))
        {
            sectionHeld = sectionAt (e.position.x);
            if (e.mods.isPopupMenu())
                return showSectionMenu (e.position.x);
            if (sectionHeld >= 0)
                view.onSeek (view.song.sections[(size_t) sectionHeld].bar * stepsPerBar);
            return;
        }

        if (ruler.contains (at))
        {
            drag = Drag::seek;
            return seek (e.position.x);
        }

        if (! lanes.contains (at))
            return;

        if (e.mods.isPopupMenu())
        {
            drag = Drag::erase;
            return erase (e.position);
        }

        // Ctrl picks several, one by one or with a box round them
        if (e.mods.isCommandDown())
        {
            if (const auto* clip = clipAt (e.position))
            {
                const auto id = clip->id;
                if (view.marked.erase (id) == 0)
                    view.marked.insert (id);
                return view.refresh();
            }
            drag = Drag::box;
            view.marked.clear();
            return view.refresh();
        }

        if (const auto* clip = clipAt (e.position))
        {
            if (const auto* sound = view.song.find (clip->pattern); sound != nullptr && sound->kind == Pattern::Kind::audio && ! e.mods.isShiftDown() && getMenuArea (getArea (*clip)).contains (e.position))
            {
                const auto id = clip->id;
                if (! view.marked.contains (id))
                    view.marked = { id };
                view.selected = id;
                view.onChooseClip (id);
                view.refresh();
                return view.showSoundMenu (id);
            }

            original = *clip;
            copying = e.mods.isShiftDown();
            const auto edge = copying ? 0 : edgeAt (*clip, e.position);
            drag = edge < 0 ? Drag::start : edge > 0 ? Drag::end : Drag::move;
            onlyOne = view.marked.contains (original.id) && view.marked.size() > 1;     // the rest let go if this turns out to be just a click
            if (! onlyOne)
                view.marked = { original.id };
            view.selected = original.id;
            view.refresh();
            view.onChooseClip (original.id);
            atStart = view.song;
            return;
        }

        // A copy of what's picked, or an empty one to fill in. It stops where the next one starts.
        const auto* track = trackAt (e.position.y);
        if (track == nullptr)
            return;
        const auto* choice = view.picker.getPicked();
        if (choice != nullptr && choice->pattern.kind != track->kind)
            return view.explain (choice->name + (choice->pattern.kind == Pattern::Kind::drums ? " only goes on a drum track" : choice->pattern.kind == Pattern::Kind::notes ? " only goes on a synth track" : " only goes on an audio track"));
        setGhost ({});
        Clip made;
        view.onEdit ([&made, id = track->id, start = snapAt (e.position.x), paste = choice != nullptr ? std::optional (*choice) : std::nullopt] (Project& p)
        {
            if (const auto* clip = paste ? p.song.paste (paste->pattern, id, start, paste->length) : p.song.addClip (id, start, 4 * stepsPerBar))
                made = *clip;
        });
        if (made.pattern == 0)                              // no room, or it's an audio track with nothing picked
            return;
        drag = Drag::move;
        original = made;
        view.selected = made.id;
        view.marked = { made.id };
        view.onChooseClip (made.id);
        view.refresh();
        atStart = view.song;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag == Drag::seek)
            return seek (e.position.x);
        if (drag == Drag::erase)
            return erase (e.position);
        if (drag == Drag::box)
        {
            box = juce::Rectangle<float> (e.mouseDownPosition, e.position).expanded (1.0f).getIntersection (lanes.toFloat());
            view.marked.clear();
            for (const auto& c : view.song.clips)
                if (getArea (c).intersects (box))
                    view.marked.insert (c.id);
            return view.refresh();
        }
        if (drag != Drag::move && drag != Drag::start && drag != Drag::end)
            return;

        const auto free = e.mods.isAltDown() || view.snap == 0;                // Alt lets go of the grid, as in FL Studio
        const auto by = toStep (e.position.x) - toStep (e.mouseDownPosition.x);
        drag == Drag::move ? moveAll (e, juce::roundToInt (by / (free ? 1 : view.snap)) * (free ? 1 : view.snap)) : dragEdges (by, free);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto was = std::exchange (drag, Drag::none);
        if (was == Drag::box)
        {
            box = {};
            repaint();
        }
        else if (was == Drag::move && onlyOne && ! moved && ! e.mods.isShiftDown())
        {
            view.marked = { original.id };
            view.refresh();
        }
    }

    // Everything highlighted goes together, always worked out from where it was when the mouse went down
    void moveAll (const juce::MouseEvent& e, int steps)
    {
        auto from = atStart;
        if (steps != 0 || moved || trackAt (e.position.y) == nullptr || trackAt (e.position.y)->id != original.track)
        {
            if (! moved && copying)
            {
                // The copies are what move
                std::set<std::uint32_t> made;
                auto held = original.id;
                for (auto [clip, pattern] : atStart.copy (view.marked))
                {
                    const auto id = clip.id;
                    clip.id = Note::newId();
                    clip.pattern = pattern.id = Note::newId();
                    for (auto& n : pattern.notes)
                        n.id = Note::newId();
                    held = id == original.id ? clip.id : held;
                    made.insert (clip.id);
                    from.patterns.push_back (pattern);
                    from.clips.push_back (clip);
                }
                atStart = from;
                view.marked = made;
                view.selected = original.id = held;
            }
            moved = true;
        }
        if (! moved)
            return;

        constexpr int end = Song::maxBars * stepsPerBar;
        const auto rowOf = [&from] (std::uint32_t track) { return (int) (from.findTrack (track) - from.tracks.data()); };
        const auto* under = trackAt (e.position.y);
        auto rows = under != nullptr ? rowOf (under->id) - rowOf (original.track) : 0;
        for (const auto& c : from.clips)
            if (view.marked.contains (c.id))
            {
                steps = juce::jlimit (-c.start, end - c.getEnd(), steps);
                // Only a track of the same kind can play it
                const auto row = rowOf (c.track), to = row + rows;
                if (! juce::isPositiveAndBelow (to, (int) from.tracks.size()) || from.tracks[(size_t) to].kind != from.tracks[(size_t) row].kind)
                    rows = 0;
            }
        for (auto& c : from.clips)
            if (view.marked.contains (c.id))
            {
                c.start += steps;
                c.track = from.tracks[(size_t) (rowOf (c.track) + rows)].id;
            }
        // They stay highlighted, even if the main window goes on to another clip because this one has left its track
        const auto keep = view.marked;
        view.onEdit ([&from] (Project& p) { p.song = from; });
        view.marked = keep;
        view.selected = original.id;
        if (const auto* now = from.findClip (original.id); now->track != view.chosenTrack || copying)
            view.onChooseClip (original.id);
        view.refresh();
    }

    void dragEdges (double by, bool isFree)
    {
        const auto atEnd = drag == Drag::end;
        const auto edge = atEnd ? original.getEnd() - original.trimEnd : original.start + original.trimStart;
        const auto grid = (double) view.getUnit();
        const auto shift = isFree ? by : std::round ((edge + by) / grid) * grid - edge;
        if (std::abs (by) < (isFree ? 0.02 : 0.5 * juce::jmin (grid, 1.0)) && ! moved)
            return;
        moved = true;

        auto next = atStart;
        for (const auto& c : atStart.clips)
        {
            const auto* pattern = atStart.find (c.pattern);
            if (! view.marked.contains (c.id) || pattern == nullptr)
                continue;
            auto start = c.start + c.trimStart, end = c.getEnd() - c.trimEnd;
            const auto least = juce::jmin (isFree ? 0.25 : grid, end - start);
            atEnd ? end = juce::jlimit (start + least, (double) (Song::maxBars * stepsPerBar), end + shift) : start = juce::jlimit (0.0, end - least, start + shift);

            const auto isSound = pattern->kind == Pattern::Kind::audio;
            const auto first = juce::roundToInt (start), last = juce::jmax (first + 1, juce::roundToInt (end));
            if (! isSound)
                next.resize (c.id, first, last, view.edges == repeat);
            else if (view.edges == PlaylistView::stretch)
                next.stretchSound (c.id, atEnd ? c.start : juce::jmin (first, c.getEnd() - 1), atEnd ? juce::jmax (c.start + 1, last) : c.getEnd(), view.project.bpm);
            else if (view.edges == repeat && atEnd && end > c.getEnd())
                next.repeatSound (c.id, last);
            else
                next.resizeSound (c.id, start, end, view.project.bpm);
        }
        view.onEdit ([&next] (Project& p) { p.song = next; });
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (sections.contains (e.getPosition()))
        {
            const auto bar = barAt (e.position.x), index = sectionAt (e.position.x);
            if (index >= 0 && view.song.sections[(size_t) index].bar == bar)
                nameSection (index);
            else
                addSection (bar);
        }
        else if (const auto* clip = lanes.contains (e.getPosition()) && ! e.mods.isPopupMenu() && ! e.mods.isCommandDown() && ! e.mods.isShiftDown() ? clipAt (e.position) : nullptr)
        {
            const auto* pattern = view.song.find (clip->pattern);
            if (pattern == nullptr || pattern->kind != Pattern::Kind::audio || ! getMenuArea (getArea (*clip)).contains (e.position))
                view.onOpenClip (clip->id);
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const auto sideways = std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
        turned += (sideways ? -wheel.deltaX : wheel.deltaY) * 4.0f;
        const auto whole = (int) turned;
        turned -= (float) whole;
        if (whole == 0)
            return;

        if (e.mods.isCommandDown())    // zoom around the mouse
        {
            const auto under = toStep (e.position.x);
            barsShown = juce::jlimit (8, 128, whole > 0 ? barsShown / 2 : barsShown * 2);
            const auto along = (e.position.x - (float) lanes.getX()) / (float) lanes.getWidth();
            firstStep = juce::jmax (0, juce::roundToInt ((under - along * (float) (barsShown * stepsPerBar)) / stepsPerBar) * stepsPerBar);
        }
        else if (sideways || e.mods.isShiftDown())
            firstStep -= whole * 2 * stepsPerBar;
        else
            firstRow -= whole;
        refresh();
    }

    void reveal (std::uint32_t id)
    {
        const auto* track = view.song.findTrack (id);
        if (track == nullptr)
            return;
        const auto row = (int) (track - view.song.tracks.data());
        firstRow = juce::jlimit (row - getRowsShown() + 1, row, firstRow);
        refresh();
    }

    // Sound files from Explorer
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return std::any_of (files.begin(), files.end(), [] (const juce::String& f) { return juce::File (f).hasFileExtension ("wav;aif;aiff;mp3;flac;ogg"); });
    }

    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        const auto at = juce::Point<int> (x, y).toFloat();
        const auto* track = trackAt (at.y);
        view.onDropFiles (files, juce::jmax (0, (int) std::floor (toStep (juce::jmax ((float) lanes.getX(), at.x)) / view.getUnit()) * view.getUnit()), track != nullptr ? track->id : 0);
    }

private:
    enum class Drag { none, seek, erase, move, start, end, box };

    // A track's name, mute and solo
    class Head final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Head (Timeline& t) : line (t)
        {
            setTooltip ("Click to open the synth or drum machine itself. Double-click a clip for its notes or beat. Right-click to rename, move or remove it");
            setUpButton (*this, mute, "Mute", [this] { toggle (true); });
            setUpButton (*this, solo, "Solo: hear only this", [this] { toggle (false); });
            setUpButton (*this, more, "Rename, move or remove this track", [this] { line.view.onTrackMenu (track.id, more); });
            mute.setColour (juce::TextButton::buttonOnColourId, theme::red);
        }

        void show (const Track& t)
        {
            track = t;
            setTitle (t.name + " track");
            const auto channel = tracks::getChannel (t);
            const auto& strip = line.view.project.mixer.tracks[(size_t) juce::jmax (0, channel)];
            mute.setTitle ("Mute " + t.name + " track");
            solo.setTitle ("Solo " + t.name + " track");
            more.setTitle ("More for " + t.name);
            mute.setToggleState (channel < 0 ? t.off : strip.mute, juce::dontSendNotification);
            solo.setToggleState (channel >= 0 && strip.solo, juce::dontSendNotification);
            solo.setVisible (channel >= 0);
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            const auto chosen = line.view.chosenTrack == track.id;
            g.fillAll (chosen ? theme::oxblood : isMouseOver() ? theme::deep : theme::pane);
            g.setColour (getTrackColour (tracks::getChannel (track)));
            g.fillRect (getLocalBounds().removeFromLeft (6));
            auto area = getLocalBounds().withTrimmedLeft (14).withRight (mute.getX() - 4).reduced (0, 6);
            constexpr std::array<const char*, 4> kinds { "Drum machine", "", "Audio", "Automation" };
            const auto kind = track.kind == Pattern::Kind::notes ? line.view.project.synths[(size_t) track.slot].name : juce::String (kinds[(size_t) track.kind]);
            g.setColour (theme::faded);
            g.setFont (theme::typed (11.5f));
            g.drawText (kind, area.removeFromBottom (15), juce::Justification::centredLeft);
            g.setColour (line.view.isHeard (track) ? theme::bone : theme::faded);
            g.setFont (theme::heading (19.0f));
            g.drawFittedText (track.name, area, juce::Justification::centredLeft, 1, 0.7f);
        }

        void resized() override
        {
            auto area = getLocalBounds().withHeight (rowHeight - 1).withTrimmedRight (4);
            const auto place = [&area] (juce::Component& c, int width) { c.setBounds (area.removeFromRight (width).withSizeKeepingCentre (width, 26)); area.removeFromRight (3); };
            place (more, 26);
            place (solo, 24);
            place (mute, 24);
        }

        void mouseEnter (const juce::MouseEvent&) override    { repaint(); }
        void mouseExit (const juce::MouseEvent&) override     { repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                line.view.onTrackMenu (track.id, more);
        }

        // On the way up, so the press doesn't bring the playlist back in front of what it opens
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu() && getLocalBounds().contains (e.getPosition()))
                line.view.onOpenTrack (track.id);
        }

        // A button to screen readers
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button, juce::AccessibilityActions()
                .addAction (juce::AccessibilityActionType::press, [this] { line.view.onOpenTrack (track.id); })
                .addAction (juce::AccessibilityActionType::showMenu, [this] { line.view.onTrackMenu (track.id, more); }));
        }

    private:
        void toggle (bool isMute)
        {
            line.view.onEdit ([isMute, id = track.id] (Project& p)
            {
                auto* t = p.song.findTrack (id);
                if (t == nullptr)
                    return;
                const auto channel = tracks::getChannel (*t);
                auto& on = channel < 0 ? t->off : isMute ? p.mixer.tracks[(size_t) channel].mute : p.mixer.tracks[(size_t) channel].solo;
                on = ! on;
            });
        }

        Timeline& line;
        Track track;
        juce::TextButton mute { "M" }, solo { "S" }, more { "..." };
    };

    int getBarsAvailable() const       { return juce::jmin ((int) Song::maxBars, juce::jmax (barsShown, view.song.getEnd (true) / stepsPerBar + 17)); }
    float toX (double step) const      { return (float) lanes.getX() + (float) ((step - firstStep) / (barsShown * stepsPerBar)) * (float) lanes.getWidth(); }
    double toStep (float x) const      { return firstStep + (double) (x - (float) lanes.getX()) / lanes.getWidth() * barsShown * stepsPerBar; }
    int getNumTracks() const           { return (int) view.song.tracks.size(); }
    int getRowsShown() const           { return juce::jmax (1, lanes.getHeight() / rowHeight); }
    int barAt (float x) const          { return juce::jlimit (0, Song::maxBars - 1, (int) std::floor (toStep (x) / stepsPerBar)); }
    float rowTop (int row) const       { return (float) (lanes.getY() + row * rowHeight); }
    juce::Rectangle<float> getRowArea (int row) const    { return { (float) lanes.getX(), rowTop (row), (float) lanes.getWidth(), (float) rowHeight - 1.0f }; }

    const Track* trackAt (float y) const                   // null below the last one
    {
        const auto row = firstRow + (int) std::floor ((y - (float) lanes.getY()) / (float) rowHeight);
        return juce::isPositiveAndBelow (row, getNumTracks()) ? &view.song.tracks[(size_t) row] : nullptr;
    }

    juce::Rectangle<float> getArea (const Clip& c) const
    {
        const auto* track = view.song.findTrack (c.track);
        const auto row = track != nullptr ? (int) (track - view.song.tracks.data()) - firstRow : -100;
        return juce::Rectangle<float>::leftTopRightBottom (toX (c.start + c.trimStart) + 1.0f, rowTop (row) + 2.0f, toX (c.getEnd() - c.trimEnd) - 1.0f, rowTop (row + 1) - 3.0f);
    }

    juce::Rectangle<float> getTakeArea() const
    {
        Clip c;
        c.track = view.takeTrack;
        c.start = view.takeStep;
        c.length = juce::jmax (2, (int) std::ceil (view.head) - view.takeStep);
        return getArea (c);
    }

    juce::Rectangle<int> getHeadArea() const
    {
        const auto x = (int) toX (view.head);
        return view.head < 0.0 || x < lanes.getX() || x > lanes.getRight() ? juce::Rectangle<int>()
                                                                          : juce::Rectangle<int> (x, ruler.getY(), 3, lanes.getBottom() - ruler.getY());
    }

    const Clip* clipAt (juce::Point<float> at) const
    {
        const auto& clips = view.song.clips;
        const auto found = std::find_if (clips.rbegin(), clips.rend(), [&] (const Clip& c) { return getArea (c).contains (at); });
        return found == clips.rend() ? nullptr : &*found;
    }

    // The arrow that opens a recording's menu, just inside the edge that's for dragging. Short ones have no room for it.
    static juce::Rectangle<float> getMenuArea (juce::Rectangle<float> clip)
    {
        return clip.getWidth() < 46.0f ? juce::Rectangle<float>() : juce::Rectangle<float> (clip.getX() + 9.0f, clip.getY() + 2.0f, 17.0f, 17.0f);
    }

    // -1 for its start, 1 for its end, or 0
    int edgeAt (const Clip& c, juce::Point<float> at) const
    {
        const auto area = getArea (c);
        const auto near = juce::jmin (9.0f, area.getWidth() * 0.3f);
        return area.getRight() - at.x < near ? 1 : at.x - area.getX() < near ? -1 : 0;
    }

    void erase (juce::Point<float> at)
    {
        if (const auto* clip = clipAt (at))
            view.onEdit ([id = clip->id] (Project& p) { std::erase_if (p.song.clips, [id] (const Clip& c) { return c.id == id; }); });
    }

    int snapAt (float x) const    { return juce::jmax (0, (int) std::floor (toStep (x) / view.getUnit()) * view.getUnit()); }
    void seek (float x)    { view.onSeek (juce::jmax (0.0, std::floor (toStep (x) / 4.0) * 4.0)); }

    void paintClip (juce::Graphics& g, juce::Rectangle<float> area, const Clip& clip, const Pattern& pattern) const
    {
        const auto colours = getColours (pattern);
        const auto* track = view.song.findTrack (clip.track);
        // A sound sent to another channel is heard whenever that one is
        const auto* through = track;
        if (pattern.kind == Pattern::Kind::audio && pattern.audio.channel >= 0 && track != nullptr && tracks::getChannel (*track) != pattern.audio.channel)
            for (const auto& t : view.song.tracks)
                if (through == track && tracks::getChannel (t) == pattern.audio.channel)
                    through = &t;
        const auto fade = through != nullptr && view.isHeard (*through) && ! clip.muted ? 1.0f : 0.4f;
        const auto chosen = view.marked.contains (clip.id);
        g.setColour ((chosen ? colours.fill.brighter (0.25f) : colours.fill).withMultipliedAlpha (fade));
        g.fillRect (area);
        g.setColour (chosen ? juce::Colours::white : colours.edge.withMultipliedAlpha (fade));
        g.drawRect (area, chosen ? 3.0f : 1.5f);

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.reduced (2.0f).getSmallestIntegerContainer());
        auto inside = area.reduced (0.0f, 3.0f);
        g.setColour (colours.ink.withMultipliedAlpha (fade));
        g.setFont (theme::heading (16.0f));
        auto name = (pattern.name.isNotEmpty() || track == nullptr ? pattern.name : track->name) + (through != track ? " > " + through->name : juce::String());
        if (pattern.kind == Pattern::Kind::audio && pattern.audio.stretch != 1.0)
            name << "  " << juce::roundToInt (pattern.audio.stretch * 100.0) << "%";
        auto top = inside.removeFromTop (17.0f).withTrimmedLeft (6.0f);
        if (const auto menu = pattern.kind == Pattern::Kind::audio ? getMenuArea (area) : juce::Rectangle<float>(); ! menu.isEmpty())
        {
            const auto arrow = menu.getCentre();
            juce::Path triangle;
            triangle.addTriangle (arrow.translated (-5.0f, -3.0f), arrow.translated (5.0f, -3.0f), arrow.translated (0.0f, 4.0f));
            g.fillPath (triangle);
            top.setLeft (menu.getRight() + 2.0f);
        }
        g.drawText (clip.muted ? name + " (muted)" : name, top, juce::Justification::centredLeft);
        // All of its steps, even where the first or last is partly cut off
        inside = juce::Rectangle<float>::leftTopRightBottom (toX (clip.start) + 1.0f, inside.getY(), toX (clip.getEnd()) - 1.0f, inside.getBottom());
        drawPattern (g, inside.withTrimmedTop (1.0f), pattern, clip.length, colours.ink.withMultipliedAlpha (fade), clip.offset, view.look);
    }

    // Says what an empty one is for
    void paintEmptyTracks (juce::Graphics& g) const
    {
        g.setColour (theme::faded);
        g.setFont (theme::heading (17.0f));
        for (int i = firstRow; i < getNumTracks(); ++i)
        {
            const auto& t = view.song.tracks[(size_t) i];
            if (t.id == view.takeTrack && view.takeStep >= 0)
                continue;
            if (std::none_of (view.song.clips.begin(), view.song.clips.end(), [&] (const Clip& c) { return c.track == t.id; }))
                g.drawText (t.kind == Pattern::Kind::audio ? "Drop a sound here, or press Record" : "Click here to start a clip",
                            getRowArea (i - firstRow).withTrimmedLeft (12.0f), juce::Justification::centredLeft);
        }
    }

    //==============================================================================
    int sectionAt (float x) const
    {
        const auto& all = view.song.sections;
        for (int i = (int) all.size(); --i >= 0;)
            if (all[(size_t) i].bar <= barAt (x))
                return i;
        return -1;
    }

    void paintSections (juce::Graphics& g) const
    {
        const auto& all = view.song.sections;
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (sections);
        g.setColour (theme::deep);
        g.fillRect (sections);
        g.setFont (theme::heading (18.0f));

        if (all.empty())
        {
            g.setColour (theme::faded);
            g.drawText ("Double-click here to name a part of the song, like the hook", sections.withTrimmedLeft (8), juce::Justification::centredLeft);
        }

        for (size_t i = 0; i < all.size(); ++i)
        {
            const auto from = toX (all[i].bar * stepsPerBar), to = i + 1 < all.size() ? toX (all[i + 1].bar * stepsPerBar) : (float) sections.getRight();
            const juce::Rectangle<float> area (from, (float) sections.getY(), to - from, (float) sectionHeight);
            const auto current = view.head >= all[i].bar * stepsPerBar && (i + 1 == all.size() || view.head < all[i + 1].bar * stepsPerBar);
            g.setColour (current ? theme::blood : theme::deep);
            g.fillRect (area);
            g.setColour (theme::redText);
            g.fillRect (area.withWidth (3.0f));
            g.setColour (theme::bone);
            g.drawText (all[i].name, area.withTrimmedLeft (9.0f), juce::Justification::centredLeft);
        }
    }

    void addSection (int bar)
    {
        askForText (*this, sections.withX ((int) toX (bar * stepsPerBar)).withWidth (150), "Hook", [this, bar] (const juce::String& name)
        {
            view.onEdit ([=] (Project& p)
            {
                auto& s = p.song;
                std::erase_if (s.sections, [=] (const Section& other) { return other.bar == bar; });
                s.sections.push_back ({ name, bar });
                std::sort (s.sections.begin(), s.sections.end(), [] (const Section& a, const Section& b) { return a.bar < b.bar; });
            });
        });
    }

    void nameSection (int index)
    {
        const auto section = view.song.sections[(size_t) index];
        askForText (*this, sections.withX ((int) toX (section.bar * stepsPerBar)).withWidth (150), section.name, [this, section] (const juce::String& name)
        {
            view.onEdit ([=] (Project& p)
            {
                for (auto& other : p.song.sections)
                    if (other.bar == section.bar)
                        other.name = name;
            });
        });
    }

    void showSectionMenu (float x)
    {
        const auto bar = barAt (x), index = sectionAt (x);
        juce::PopupMenu menu;
        menu.addItem ("New section at bar " + juce::String (bar + 1), [this, bar] { addSection (bar); });
        if (index >= 0)
        {
            const auto section = view.song.sections[(size_t) index];
            menu.addItem ("Rename " + section.name, [this, index] { if (index < (int) view.song.sections.size()) nameSection (index); });
            menu.addItem ("Remove " + section.name, [this, section]
            {
                view.onEdit ([section] (Project& p) { std::erase (p.song.sections, section); });
            });
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    void scrollBarMoved (juce::ScrollBar* bar, double start) override
    {
        if (bar == &across)
            firstStep = juce::roundToInt (start) * stepsPerBar;
        else
            firstRow = juce::roundToInt (start);
        refresh();
    }

    PlaylistView& view;
    juce::ScrollBar across { false }, down { true };
    std::vector<std::unique_ptr<Head>> heads;
    juce::Rectangle<int> sections, ruler, lanes;
    Clip original, ghost;                                  // the ghost has no track when there isn't one
    Drag drag = Drag::none;
    Song atStart;                                          // as it was when the mouse went down
    juce::Rectangle<float> box;
    bool copying = false, moved = false, onlyOne = false;
    juce::TextButton addTrack { "+ Add track" };
    int firstRow = 0, firstStep = 0, barsShown = 32, sectionHeld = -1;
    float turned = 0.0f;
};

//==============================================================================
PlaylistView::PlaylistView() : timeline (std::make_unique<Timeline> (*this))
{
    setTitle ("Playlist");
    for (size_t i = 0; i < snaps.size(); ++i)
        setUpButton (*this, snaps[i], i == 0 ? "The ends of recordings go anywhere, and everything else moves by steps. Holding Alt does the same" : "Clips line up to this. Hold Alt while dragging to ignore it", [this, i] { snap = lengths[i]; refresh(); });
    setUpButton (*this, duplicate, "Copies what's highlighted to just after itself (Ctrl+B). Shift+drag copies it anywhere, and Ctrl+C, X and V work too", [this] { duplicateSelected(); });
    setUpButton (*this, split, "Cuts what's highlighted where the playhead is", [this] { splitSelected(); });
    setUpButton (*this, mute, "Silences just these clips, or brings them back", [this] { muteSelected(); });
    mute.setTitle ("Mute clip");
    setUpButton (*this, remove, "Or right-click a clip", [this] { deleteSelected(); });
    setUpButton (*this, lock, "Keeps recordings in time when you change the tempo, without changing their pitch", [this]
    {
        editSounds ([bpm = project.bpm, on = ! lock.getToggleState()] (AudioFile& a) { a.tempo = ! on ? 0.0 : a.tempo > 0.0 ? a.tempo : bpm; });
    });
    setUpButton (*this, clean, "Takes hiss, hum and other steady noise out of recordings. The knob beside it is how much", [this]
    {
        editSounds ([on = ! clean.getToggleState()] (AudioFile& a) { a.clean = ! on ? 0.0 : a.clean > 0.0 ? a.clean : 0.7; });
    });
    amount.setTitle ("Amount of noise removal");
    amount.setTooltip ("How much noise to take out of what's highlighted. Drag up for more, down to keep more of the voice, or all the way down for none");
    amount.setRange (0.0, 1.0, 0.01);
    amount.setDoubleClickReturnValue (true, 0.7);
    amount.setMouseDragSensitivity (160);
    amount.setWantsKeyboardFocus (false);
    amount.onValueChange = [this] { editSounds ([to = amount.getValue()] (AudioFile& a) { a.clean = to; }); };
    addAndMakeVisible (amount);
    setUpButton (*this, join, "Turns the highlighted clips into one recording. To do a whole track, use the ... beside its name", [this] { onConsolidate (marked); });
    constexpr std::array<const char*, 3> says { "Dragging the end of a clip gives it more bars to fill in, and shows more of a recording",
                                               "Dragging the end of a clip repeats it", "Dragging the end of a recording speeds it up or slows it down, without changing its pitch. Click again or press Esc to stop stretching" };
    for (size_t i = 0; i < ends.size(); ++i)
    {
        setUpButton (*this, ends[i], says[i], [this, i] { useEdges (edges == (int) i ? (int) extend : (int) i); });
        ends[i].setTitle ("Drag ends to " + ends[i].getButtonText().toLowerCase());
    }
    snaps[0].setTitle ("No snap");
    snaps[1].setTitle ("Snap to steps");
    snaps[2].setTitle ("Snap to beats");
    snaps[3].setTitle ("Snap to bars");
    picker.onPick = [this] { picker.setProject (project, look); explain ({}); };
    picker.onRename = [this] (const Pattern& like, const juce::String& name)
    {
        onEdit ([like, name] (Project& p)
        {
            for (auto& pattern : p.song.patterns)
                if (pattern.sounds (like))
                    pattern.name = name;
        });
    };
    addAndMakeVisible (picker);
    remove.setTitle ("Delete clip");
    addAndMakeVisible (*timeline);
}

PlaylistView::~PlaylistView() = default;

void PlaylistView::setTake (int step, std::uint32_t onTrack)
{
    if (std::exchange (takeStep, step) != step || std::exchange (takeTrack, onTrack) != onTrack)
        timeline->repaint();
    takeTrack = onTrack;
}

void PlaylistView::setProject (const Project& newProject, std::uint32_t track, std::uint32_t clip)
{
    const auto had = song.findClip (selected) != nullptr && newProject.song.findClip (selected) != nullptr;
    project = newProject;
    chosenTrack = track;
    if (std::exchange (selected, clip) != clip)            // chosen somewhere else, unless it's only next in line after one that's gone
        marked = had && clip != 0 ? std::set<std::uint32_t> { clip } : std::set<std::uint32_t>();
    std::erase_if (marked, [this] (std::uint32_t id) { return song.findClip (id) == nullptr; });
    picker.setProject (project, look);
    refresh();
}

void PlaylistView::setLoop (int step, int length)
{
    if (std::exchange (loopStart, step) != step || std::exchange (loopLength, length) != length)
        timeline->repaint();
    loopLength = length;
}

void PlaylistView::refresh()
{
    for (size_t i = 0; i < snaps.size(); ++i)
        snaps[i].setToggleState (snap == lengths[i], juce::dontSendNotification);

    for (size_t i = 0; i < ends.size(); ++i)
        ends[i].setToggleState (edges == (int) i, juce::dontSendNotification);

    const auto* clip = marked.empty() ? nullptr : song.findClip (marked.contains (selected) ? selected : *marked.begin());
    const auto* pattern = clip != nullptr ? song.find (clip->pattern) : nullptr;
    const auto* track = clip != nullptr ? song.findTrack (clip->track) : nullptr;
    chosenText = pattern != nullptr && track != nullptr ? (pattern->name.isNotEmpty() ? pattern->name : track->name) + ", bar " + juce::String (clip->start / stepsPerBar + 1) : juce::String();
    if (marked.size() > 1)
        chosenText = juce::String (marked.size()) + " clips";
    for (auto* button : { &duplicate, &split, &mute, &remove, &join })
        button->setEnabled (pattern != nullptr);
    auto anySound = false, allLocked = true, allClean = true;
    auto most = 0.0;
    for (const auto id : marked)
        if (const auto* p = song.find (song.findClip (id)->pattern); p != nullptr && p->kind == Pattern::Kind::audio)
        {
            anySound = true;
            allLocked = allLocked && p->audio.tempo > 0.0;
            allClean = allClean && p->audio.clean > 0.0;
            most = juce::jmax (most, p->audio.clean);
        }
    lock.setEnabled (anySound);
    clean.setEnabled (anySound);
    amount.setEnabled (anySound);
    amount.setAlpha (anySound ? 1.0f : 0.4f);
    amount.setValue (most, juce::dontSendNotification);
    amount.getProperties().set ("letter", juce::String (juce::roundToInt (most * 100.0)));
    amount.repaint();
    lock.setToggleState (anySound && allLocked, juce::dontSendNotification);
    clean.setToggleState (anySound && allClean, juce::dontSendNotification);
    mute.setToggleState (clip != nullptr && clip->muted, juce::dontSendNotification);
    repaint();
    timeline->refresh();
}

void PlaylistView::forgetPick()
{
    picker.clear();
    clipboard.clear();
    marked.clear();
}

void PlaylistView::useEdges (int how)
{
    setEdges (how);
    onEdges (edges);
}

void PlaylistView::setEdges (int how)
{
    edges = juce::jlimit (0, 2, how);
    refresh();
}

// In place of what's selected, until something else is
void PlaylistView::explain (const juce::String& why)
{
    refresh();
    if (why.isNotEmpty())
        chosenText = why;
}

void PlaylistView::reveal (std::uint32_t id)    { timeline->reveal (id); }

// As the mixer decides it
bool PlaylistView::isHeard (const Track& t) const
{
    const auto channel = tracks::getChannel (t);
    if (channel < 0)
        return ! t.off;

    const auto& strips = project.mixer.tracks;
    const auto anySolo = std::any_of (strips.begin(), strips.end(), [] (const TrackSettings& s) { return s.solo; });
    auto solo = strips[(size_t) channel].solo;
    if (t.kind == Pattern::Kind::drums)
        for (int pad = 0; pad < numPads; ++pad)
            solo = solo || strips[(size_t) tracks::getPad (t.slot, pad)].solo;
    return ! strips[(size_t) channel].mute && (! anySolo || solo);
}

void PlaylistView::setPlayhead (double step, bool playing)    { timeline->setPlayhead (step, playing); }

void PlaylistView::duplicateSelected()
{
    const auto copied = song.copy (marked);
    auto end = 0;
    for (const auto& c : copied)
        end = juce::jmax (end, c.clip.getEnd());
    std::vector<std::uint32_t> made;
    onEdit ([&] (Project& p) { made = p.song.paste (copied, end); });
    showMade (made);
}

void PlaylistView::showMade (const std::vector<std::uint32_t>& clips)
{
    if (clips.empty())
        return;
    selected = clips.front();
    marked = { clips.begin(), clips.end() };
    onChooseClip (selected);
    refresh();
}

void PlaylistView::copyMarked()
{
    if (! marked.empty())
        clipboard = song.copy (marked);
}

// At the playhead, or the first place after it with room. Clips go back on their own tracks, or on the chosen one if it can play them.
void PlaylistView::paste()
{
    auto copied = clipboard;
    if (copied.empty())
        return;
    const auto* onto = song.findTrack (chosenTrack);
    const auto first = copied.front().clip.track;
    const auto together = std::all_of (copied.begin(), copied.end(), [=] (const Copied& c) { return c.clip.track == first; });
    for (auto& c : copied)
    {
        if (together && onto != nullptr && onto->kind == c.pattern.kind)
            c.clip.track = onto->id;
        if (song.findTrack (c.clip.track) == nullptr)
            if (const auto same = std::find_if (song.tracks.begin(), song.tracks.end(), [&] (const Track& t) { return t.kind == c.pattern.kind; }); same != song.tracks.end())
                c.clip.track = same->id;
    }
    std::erase_if (copied, [this] (const Copied& c) { return song.findTrack (c.clip.track) == nullptr; });
    const auto at = (int) (juce::jmax (0.0, head) / getUnit() + 1.0e-6) * getUnit();
    std::vector<std::uint32_t> made;
    onEdit ([&] (Project& p) { made = p.song.paste (copied, at); });
    showMade (made);
}

void PlaylistView::moveMarked (int steps)
{
    for (const auto id : marked)
        steps = juce::jmax (steps, -song.findClip (id)->start);
    onEdit ([=, ids = marked] (Project& p) { for (const auto id : ids) if (auto* c = p.song.findClip (id)) c->start += steps; });
}

void PlaylistView::editSounds (std::function<void (AudioFile&)> change)
{
    onEdit ([&, ids = marked] (Project& p)
    {
        for (const auto id : ids)
            if (const auto* c = p.song.findClip (id))
                if (auto* pattern = p.song.find (c->pattern); pattern != nullptr && pattern->kind == Pattern::Kind::audio)
                    change (pattern->audio);
    });
}

void PlaylistView::changeSounds (std::function<void (Song&, const Clip&)> change)
{
    onEdit ([&, ids = marked] (Project& p)
    {
        for (const auto id : ids)
            if (const auto* c = p.song.findClip (id))
                if (const auto* pattern = p.song.find (c->pattern); pattern != nullptr && pattern->kind == Pattern::Kind::audio)
                    change (p.song, Clip (*c));
    });
}

// As in FL Studio, from the corner of a recording. It works on every one that's highlighted.
void PlaylistView::showSoundMenu (std::uint32_t id)
{
    const auto* clip = song.findClip (id);
    const auto* pattern = clip != nullptr ? song.find (clip->pattern) : nullptr;
    if (pattern == nullptr)
        return;
    const auto& audio = pattern->audio;
    const auto times = [this] (double by)
    {
        return [this, by] { changeSounds ([by, bpm = project.bpm] (Song& s, const Clip& c) { s.setStretch (c.id, s.find (c.pattern)->audio.stretch * by, bpm); }); };
    };
    const auto toBars = [this]
    {
        changeSounds ([bpm = project.bpm] (Song& s, const Clip& c)
        {
            const auto heard = c.length - c.trimStart - c.trimEnd;
            const auto bars = juce::jmax (1.0, std::round (heard / stepsPerBar));
            s.setStretch (c.id, s.find (c.pattern)->audio.stretch * bars * stepsPerBar / heard, bpm);
        });
    };

    juce::PopupMenu menu, noise;
    menu.addSectionHeader ("Stretch: " + juce::String (juce::roundToInt (audio.stretch * 100.0)) + "%");
    menu.addItem ("Stretch by dragging its ends", true, edges == stretch, [this] { useEdges (edges == stretch ? extend : stretch); });
    menu.addItem ("Twice as long", times (2.0));
    menu.addItem ("Half as long", times (0.5));
    menu.addItem ("Fit to whole bars", toBars);
    menu.addItem ("Unstretch", audio.stretch != 1.0, false, [this] { changeSounds ([bpm = project.bpm] (Song& s, const Clip& c) { s.setStretch (c.id, 1.0, bpm); }); });
    menu.addSeparator();
    for (const auto percent : { 0, 25, 50, 70, 85, 100 })
        noise.addItem (percent == 0 ? juce::String ("Off") : juce::String (percent) + "%", true, juce::roundToInt (audio.clean * 100.0) == percent,
                       [this, percent] { editSounds ([=] (AudioFile& a) { a.clean = percent * 0.01; }); });
    menu.addSubMenu ("Remove noise", noise);
    menu.addItem ("Lock to tempo", true, audio.tempo > 0.0, [this, on = audio.tempo > 0.0] { editSounds ([on, bpm = project.bpm] (AudioFile& a) { a.tempo = on ? 0.0 : a.tempo > 0.0 ? a.tempo : bpm; }); });
    menu.addSeparator();
    menu.addItem ("Revert to original", [this] { changeSounds ([bpm = project.bpm] (Song& s, const Clip& c) { s.revertSound (c.id, bpm); }); });
    menu.addItem ("Open", [this, id] { onOpenClip (id); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void PlaylistView::splitSelected()    { onEdit ([ids = marked, at = juce::roundToInt (head)] (Project& p) { for (const auto id : ids) p.song.split (id, at); }); }
void PlaylistView::muteSelected()     { onEdit ([ids = marked, on = ! mute.getToggleState()] (Project& p) { for (const auto id : ids) if (auto* c = p.song.findClip (id)) c->muted = on; }); }

void PlaylistView::deleteSelected()
{
    onEdit ([ids = marked] (Project& p) { std::erase_if (p.song.clips, [&] (const Clip& c) { return ids.contains (c.id); }); });
}

bool PlaylistView::handleKey (const juce::KeyPress& key)
{
    using juce::KeyPress;
    constexpr auto ctrl = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
    if (key == KeyPress ('a', ctrl, 0))
    {
        for (const auto& c : song.clips)
            marked.insert (c.id);
        refresh();
        return true;
    }
    if (key == KeyPress ('v', ctrl, 0))
    {
        paste();
        return true;
    }
    if (edges == stretch && key == KeyPress (KeyPress::escapeKey))
    {
        useEdges (extend);
        return true;
    }
    if (marked.empty())
        return false;

    if (key == KeyPress (KeyPress::deleteKey) || key == KeyPress (KeyPress::backspaceKey))    deleteSelected();
    else if (key == KeyPress ('d', ctrl, 0) || key == KeyPress ('b', ctrl, 0))                duplicateSelected();
    else if (key == KeyPress ('c', ctrl, 0))                                                  copyMarked();
    else if (key == KeyPress ('x', ctrl, 0))                                                  { copyMarked(); deleteSelected(); }
    else if (key == KeyPress (KeyPress::leftKey, shift, 0))                                   moveMarked (-getUnit());
    else if (key == KeyPress (KeyPress::rightKey, shift, 0))                                  moveMarked (getUnit());
    else if (key == KeyPress (KeyPress::escapeKey))                                           { marked.clear(); refresh(); }
    else return false;

    return true;
}

void PlaylistView::paint (juce::Graphics& g)
{
    g.fillAll (theme::pane);
    g.setColour (theme::rule);
    g.drawRect (getLocalBounds());
    g.setColour (theme::bone);
    g.setFont (theme::heading (18.0f));
    g.drawText ("Snap", snapLabel, juce::Justification::centredLeft);
    g.drawText ("Drag ends to", endsLabel, juce::Justification::centredLeft);
    g.setFont (theme::typed (14.0f));
    g.drawText (chosenText, nameArea, juce::Justification::centredRight);
}

void PlaylistView::resized()
{
    auto area = getLocalBounds();
    auto under = area.removeFromTop (headerHeight).reduced (14, 6);
    auto top = under.removeFromTop (28);
    under.removeFromTop (6);
    const auto place = [] (juce::Rectangle<int>& row, juce::TextButton& b)
    {
        b.setBounds (row.removeFromLeft (getButtonWidth (b.getButtonText())));
        row.removeFromLeft (4);
    };
    snapLabel = top.removeFromLeft (40);
    for (auto& s : snaps)
        place (top, s);
    top.removeFromLeft (14);
    endsLabel = top.removeFromLeft (92);
    for (auto& e : ends)
        place (top, e);
    for (auto* b : { &duplicate, &split, &mute, &remove, &lock, &clean })
        place (under, *b);
    amount.setBounds (under.removeFromLeft (32).withSizeKeepingCentre (32, 32));
    under.removeFromLeft (4);
    place (under, join);
    nameArea = under.withTrimmedLeft (6);
    area.removeFromLeft (8);
    picker.setBounds (area.removeFromLeft (PatternPicker::width).withTrimmedBottom (6));
    area.removeFromLeft (8);
    timeline->setBounds (area.withTrimmedRight (6).withTrimmedBottom (6));
}

} // namespace deadbeat
