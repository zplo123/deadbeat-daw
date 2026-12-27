#include "ShaperView.h"
#include "PatternArt.h"

namespace deadbeat
{

namespace
{
    using Point = ShaperWave::Point;
    using Unit = EffectParam::Unit;

    // Curves can be copied from one shaper to another
    std::optional<ShaperWave> copied;

    const EffectParam smoothParam { "smooth", "Smooth", 0, 100, 0, 30, Unit::percent };
    const EffectParam mixParam { "mix", "Mix", 0, 100, 100, 50, Unit::percent };
    const EffectParam followParam { "follow", "Follow loudness", -100, 100, 0, 0, Unit::percent };
    const EffectParam attackParam { "attack", "Attack", 0.1f, 500, 5, 30, Unit::ms };
    const EffectParam releaseParam { "release", "Release", 1, 2000, 150, 200, Unit::ms };
    const EffectParam thresholdParam { "threshold", "From", -60, 0, -36, -30, Unit::dB };
    const EffectParam lowParam { "low", "Low band up to", ShaperUnit::noLow, 2000, ShaperUnit::noLow, 200, Unit::hz };
    const EffectParam highParam { "high", "High band from", 400, ShaperUnit::noHigh, ShaperUnit::noHigh, 3000, Unit::hz };

    constexpr std::array<const char*, 3> restartNames { "Follows the song", "Each loud hit", "Each kick" };
}

//==============================================================================
ShaperCurve::ShaperCurve()
{
    setTitle ("Shaper curve");
    setTooltip ("Click to add a point, drag one to move it, drag a line to bend it, double-click a point to remove it. Hold Shift to swap snapping");
    wave.sort();
}

void ShaperCurve::show (const ShaperWave& w, ShaperKind k, int l, int b, double turn, double back)
{
    if (k != kind || l != lane || b != band || w.points.size() != wave.points.size())
        if (doing != Doing::moving && doing != Doing::bending)
            chosen.clear();
    wave = w;
    kind = k;
    lane = l;
    band = b;
    beats = turn;
    reach = back;
    chosen.resize (wave.points.size(), false);
    if (over >= (int) wave.points.size() || grabbed >= (int) wave.points.size())
        over = grabbed = -1;
    repaint();
}

void ShaperCurve::show (const ShaperScope* scope)
{
    const auto was = place;
    if (scope == nullptr)
        place = -1.0f;
    else
    {
        const auto& unit = scope->units[(size_t) kind];
        place = unit.place.load (std::memory_order_relaxed);
        height = unit.heights[(size_t) (band * 2 + lane)].load (std::memory_order_relaxed);
        for (size_t i = 0; i < in.size(); ++i)
        {
            in[i] = unit.in[i].load (std::memory_order_relaxed);
            out[i] = unit.out[i].load (std::memory_order_relaxed);
        }
    }
    if (was != place)
        repaint();
}

juce::Point<float> ShaperCurve::toScreen (float x, float y) const
{
    const auto plot = getPlot();
    return { plot.getX() + x * plot.getWidth(), plot.getBottom() - y * plot.getHeight() };
}

Point ShaperCurve::fromScreen (juce::Point<float> at) const
{
    const auto plot = getPlot();
    return { juce::jlimit (0.0f, 1.0f, (at.x - plot.getX()) / plot.getWidth()), juce::jlimit (0.0f, 1.0f, (plot.getBottom() - at.y) / plot.getHeight()) };
}

float ShaperCurve::getSnapped (float x, bool turned) const
{
    return snap != turned ? std::round (x * (float) grid) / (float) grid : x;
}

int ShaperCurve::findPoint (juce::Point<float> at) const
{
    auto found = -1;
    auto nearest = 11.0f;
    for (size_t i = 0; i < wave.points.size(); ++i)
        if (const auto distance = toScreen (wave.points[i].x, wave.points[i].y).getDistanceFrom (at); distance < nearest)
        {
            nearest = distance;
            found = (int) i;
        }
    return found;
}

int ShaperCurve::findLine (juce::Point<float> at) const
{
    const auto spot = fromScreen (at);
    for (size_t i = 0; i + 1 < wave.points.size(); ++i)
    {
        const auto &a = wave.points[i], &b = wave.points[i + 1];
        if (spot.x < a.x || spot.x > b.x)
            continue;
        if (b.x - a.x < 1.0e-4f)                          // straight up or down
        {
            const auto top = toScreen (a.x, juce::jmax (a.y, b.y)), bottom = toScreen (a.x, juce::jmin (a.y, b.y));
            if (std::abs (at.x - top.x) < 8.0f && at.y > top.y && at.y < bottom.y)
                return (int) i;
            continue;
        }
        const auto y = ShaperWave::between (a, b, (spot.x - a.x) / (b.x - a.x));
        if (std::abs (toScreen (spot.x, (float) y).y - at.y) < 10.0f)
            return (int) i;
    }
    return -1;
}

void ShaperCurve::paint (juce::Graphics& g)
{
    const auto plot = getPlot();
    g.fillAll (theme::ink);

    // Beats, with the grid between them
    for (int i = 0; i <= grid; ++i)
    {
        const auto beat = beats * i / grid;
        const auto strong = std::abs (beat - std::round (beat)) < 1.0e-6 || i == 0 || i == grid;
        g.setColour (theme::rule.withMultipliedAlpha (strong ? 1.6f : 0.8f));
        g.fillRect (toScreen ((float) i / (float) grid, 0.0f).x, plot.getY(), strong ? 1.5f : 1.0f, plot.getHeight());
    }
    const auto& what = ShaperInfo::get (kind).lanes[(size_t) lane];
    g.setFont (theme::typed (11.5f));
    for (const auto y : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        const auto line = toScreen (0.0f, y).y;
        g.setColour (theme::rule);
        g.fillRect (plot.getX(), line, plot.getWidth(), 1.0f);
        g.setColour (theme::faded.withAlpha (0.8f));
        g.drawText (what.format (y), juce::Rectangle<float> (plot.getX() + 4.0f, y > 0.9f ? line + 2.0f : line - 15.0f, 90.0f, 13.0f), juce::Justification::centredLeft);
    }

    // What comes in, and over it what goes out
    if (place >= 0.0f)
        for (const auto* row : { &in, &out })
        {
            juce::Path shape;
            const auto middle = plot.getCentreY(), tall = plot.getHeight() * 0.5f;
            const auto x = [&] (size_t i) { return plot.getX() + plot.getWidth() * ((float) i + 0.5f) / (float) row->size(); };
            const auto level = [&] (size_t i) { return tall * juce::jmin (1.0f, (*row)[i]); };
            shape.startNewSubPath (plot.getX(), middle);
            for (size_t i = 0; i < row->size(); ++i)
                shape.lineTo (x (i), middle - level (i));
            for (size_t i = row->size(); i-- > 0;)
                shape.lineTo (x (i), middle + level (i));
            shape.closeSubPath();
            g.setColour (row == &in ? theme::faded.withAlpha (0.22f) : theme::blood.withAlpha (0.65f));
            g.fillPath (shape);
        }

    // Along this line it keeps going back to the moment the turn began
    if (kind == ShaperKind::time && reach > 0.0)
    {
        const auto end = juce::jmin (1.0, reach);
        const auto a = toScreen (0.0f, 1.0f), b = toScreen ((float) end, (float) (1.0 - end / reach));
        const float dashes[] { 5.0f, 5.0f };
        g.setColour (theme::faded.withAlpha (0.6f));
        g.drawDashedLine ({ a, b }, dashes, 2, 1.0f);
    }

    juce::Path line;
    for (size_t i = 0; i < wave.points.size(); ++i)
    {
        const auto& a = wave.points[i];
        i == 0 ? line.startNewSubPath (toScreen (a.x, a.y)) : line.lineTo (toScreen (a.x, a.y));
        if (i + 1 == wave.points.size())
            break;
        const auto& b = wave.points[i + 1];
        if (a.bend != 0.0f || a.soft || b.soft)
        {
            const auto parts = juce::jlimit (4, 60, (int) ((b.x - a.x) * plot.getWidth() / 4.0f));
            for (int n = 1; n < parts; ++n)
            {
                const auto along = (float) n / (float) parts;
                line.lineTo (toScreen (a.x + along * (b.x - a.x), (float) ShaperWave::between (a, b, along)));
            }
        }
    }
    auto under = line;
    under.lineTo (plot.getBottomRight());
    under.lineTo (plot.getBottomLeft());
    under.closeSubPath();
    g.setColour (theme::red.withAlpha (0.10f));
    g.fillPath (under);
    g.setColour (theme::redText);
    g.strokePath (line, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved));

    if (pen == points)
        for (size_t i = 0; i < wave.points.size(); ++i)
        {
            const auto big = (int) i == over || (int) i == grabbed;
            const auto spot = juce::Rectangle<float> (big ? 12.0f : 9.0f, big ? 12.0f : 9.0f).withCentre (toScreen (wave.points[i].x, wave.points[i].y));
            g.setColour (chosen[i] ? theme::bone : theme::ink);
            wave.points[i].soft ? g.fillEllipse (spot) : g.fillRect (spot);
            g.setColour (theme::bone);
            wave.points[i].soft ? g.drawEllipse (spot, 1.8f) : g.drawRect (spot, 1.8f);
        }

    if (doing == Doing::picking)
    {
        g.setColour (theme::bone.withAlpha (0.12f));
        g.fillRect (picked);
        g.setColour (theme::bone);
        g.drawRect (picked, 1.0f);
    }

    if (place >= 0.0f)
    {
        const auto spot = toScreen (place, juce::jlimit (0.0f, 1.0f, height));
        g.setColour (theme::bone.withAlpha (0.8f));
        g.fillRect (spot.x - 0.75f, plot.getY(), 1.5f, plot.getHeight());
        g.setColour (theme::redText);
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (spot));
    }

    // The value of whatever is being pointed at
    if (const auto at = grabbed >= 0 ? grabbed : over; at >= 0 && pen == points)
    {
        const auto& p = wave.points[(size_t) at];
        const auto spot = toScreen (p.x, p.y);
        const auto label = juce::Rectangle<float> (112.0f, 18.0f).withCentre ({ spot.x, spot.y < plot.getY() + 34.0f ? spot.y + 22.0f : spot.y - 20.0f }).constrainedWithin (plot);
        g.setColour (theme::desk.withAlpha (0.85f));
        g.fillRect (label);
        g.setColour (theme::bone);
        g.setFont (theme::typed (13.0f));
        g.drawText (what.format (p.y), label, juce::Justification::centred);
    }
    g.setColour (theme::edge);
    g.drawRect (getLocalBounds(), 1);
}

void ShaperCurve::mouseMove (const juce::MouseEvent& e)
{
    const auto now = pen == points ? findPoint (e.position) : -1;
    setMouseCursor (pen != points ? juce::MouseCursor::CrosshairCursor : now >= 0 ? juce::MouseCursor::DraggingHandCursor
                    : findLine (e.position) >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    if (std::exchange (over, now) != now)
        repaint();
}

void ShaperCurve::mouseDown (const juce::MouseEvent& e)
{
    doing = Doing::nothing;
    moved = false;
    from = e.position;
    before = wave;
    grabbed = findPoint (e.position);
    if (e.mods.isPopupMenu())
    {
        if (grabbed >= 0)
            showPointMenu (std::exchange (grabbed, -1));
        return;
    }
    if (pen != points)
    {
        grabbed = -1;
        doing = Doing::drawing;
        return draw (e.position);
    }
    if (grabbed >= 0)
    {
        if (e.mods.isShiftDown())                         // a corner to a curve, or back
        {
            wave.points[(size_t) grabbed].soft = ! wave.points[(size_t) grabbed].soft;
            before = wave;
            change();
        }
        if (! chosen[(size_t) grabbed])
        {
            if (! e.mods.isCommandDown())
                std::fill (chosen.begin(), chosen.end(), false);
            chosen[(size_t) grabbed] = true;
        }
        doing = Doing::moving;
    }
    else if (grabbed = findLine (e.position); grabbed >= 0)
        doing = Doing::bending;
    else
    {
        std::fill (chosen.begin(), chosen.end(), false);
        doing = Doing::picking;
        picked = {};
    }
    repaint();
}

void ShaperCurve::mouseDrag (const juce::MouseEvent& e)
{
    if (doing == Doing::nothing || (! moved && e.position.getDistanceFrom (from) < 3.0f))
        return;
    moved = true;
    if (doing == Doing::drawing)
        return draw (e.position);
    if (doing == Doing::picking)
    {
        picked = juce::Rectangle<float> (from, e.position).getIntersection (getLocalBounds().toFloat());
        for (size_t i = 0; i < wave.points.size(); ++i)
            chosen[i] = picked.contains (toScreen (wave.points[i].x, wave.points[i].y));
        return repaint();
    }

    const auto plot = getPlot();
    const auto count = before.points.size();
    if (doing == Doing::moving)
    {
        // All that are chosen move together, no further than the ones between them allow
        const auto& held = before.points[(size_t) grabbed];
        auto dx = getSnapped (juce::jlimit (0.0f, 1.0f, held.x + (e.position.x - from.x) / plot.getWidth()), e.mods.isShiftDown()) - held.x;
        const auto dy = (from.y - e.position.y) / plot.getHeight();
        for (size_t i = 0; i < count; ++i)
            if (chosen[i])
            {
                if (i == 0 || i + 1 == count)
                {
                    dx = 0.0f;                            // the ends stay at the ends
                    break;
                }
                if (! chosen[i - 1])
                    dx = juce::jmax (dx, before.points[i - 1].x - before.points[i].x);
                if (! chosen[i + 1])
                    dx = juce::jmin (dx, before.points[i + 1].x - before.points[i].x);
            }
        for (size_t i = 0; i < count; ++i)
            if (chosen[i])
            {
                wave.points[i].x = juce::jlimit (0.0f, 1.0f, before.points[i].x + dx);
                wave.points[i].y = juce::jlimit (0.0f, 1.0f, before.points[i].y + dy);
            }
        return change();
    }

    // A level line moves up and down. Any other bends to go through the mouse.
    auto &a = wave.points[(size_t) grabbed], &b = wave.points[(size_t) grabbed + 1];
    const auto &oldA = before.points[(size_t) grabbed], &oldB = before.points[(size_t) grabbed + 1];
    if (std::abs (oldA.y - oldB.y) < 0.01f)
    {
        const auto by = (from.y - e.position.y) / plot.getHeight();
        a.y = juce::jlimit (0.0f, 1.0f, oldA.y + by);
        b.y = juce::jlimit (0.0f, 1.0f, oldB.y + by);
    }
    else if (oldB.x - oldA.x > 1.0e-4f)
    {
        const auto spot = fromScreen (e.position);
        const auto along = juce::jlimit (0.05f, 0.95f, (fromScreen (from).x - oldA.x) / (oldB.x - oldA.x));
        const auto up = juce::jlimit (0.02f, 0.98f, (spot.y - oldA.y) / (oldB.y - oldA.y));
        const auto k = along * (1.0f - up) / (up * (1.0f - along));
        const auto bend = juce::jlimit (-0.96f, 0.96f, (k - 1.0f) / (k + 1.0f));
        a.bend = std::abs (bend) < 0.04f ? 0.0f : bend;
    }
    change();
}

void ShaperCurve::mouseUp (const juce::MouseEvent& e)
{
    const auto did = std::exchange (doing, Doing::nothing);
    const auto line = did == Doing::bending ? grabbed : -1;
    grabbed = -1;
    if (! moved && e.getNumberOfClicks() < 2 && (did == Doing::bending || did == Doing::picking) && wave.points.size() < ShaperWave::maxPoints)
    {
        auto spot = fromScreen (from);
        spot.x = getSnapped (spot.x, e.mods.isShiftDown());
        const auto next = std::find_if (wave.points.begin(), wave.points.end(), [&] (const Point& p) { return p.x > spot.x; });
        if (line >= 0)
        {
            spot.y = (float) wave.at (spot.x);            // on the line, so nothing changes until it's moved
            if (next != wave.points.begin() && std::abs (std::prev (next)->x - spot.x) < 1.0e-4f)
                return repaint();                         // there's one there already
        }
        if (next == wave.points.end())
            return repaint();
        const auto index = std::distance (wave.points.begin(), next);
        wave.points.insert (next, spot);
        chosen.assign (wave.points.size(), false);
        chosen[(size_t) index] = true;
        over = (int) index;
        change();
    }
    repaint();
}

void ShaperCurve::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (pen != points)
        return;
    if (const auto i = findPoint (e.position); i > 0 && i + 1 < (int) wave.points.size())
    {
        wave.points.erase (wave.points.begin() + i);
        chosen.assign (wave.points.size(), false);
        over = -1;
        change();
    }
}

bool ShaperCurve::removeChosen()
{
    std::vector<Point> kept;
    for (size_t i = 0; i < wave.points.size(); ++i)
        if (! chosen[i] || i == 0 || i + 1 == wave.points.size())
            kept.push_back (wave.points[i]);
    if (kept.size() == wave.points.size())
        return false;
    wave.points = std::move (kept);
    chosen.assign (wave.points.size(), false);
    over = -1;
    change();
    return true;
}

// Stamps the pen's shape into the part of the grid under the mouse, as high as the mouse is
void ShaperCurve::draw (juce::Point<float> at)
{
    const auto spot = fromScreen (at);
    const auto part = juce::jlimit (0, grid - 1, (int) (spot.x * (float) grid));
    const auto y = spot.y;
    std::vector<Point> shape;
    switch (pen)
    {
        case steps:   shape = { { 0.0f, y }, { 1.0f, y } }; break;
        case down:    shape = { { 0.0f, y }, { 1.0f, 0.0f } }; break;
        case up:      shape = { { 0.0f, 0.0f }, { 1.0f, y } }; break;
        default:      shape = { { 0.0f, 0.0f, 0.0f, true }, { 0.5f, y, 0.0f, true }, { 1.0f, 0.0f, 0.0f, true } }; break;
    }
    wave.stamp ((float) part / (float) grid, (float) (part + 1) / (float) grid, shape);
    chosen.assign (wave.points.size(), false);
    change();
}

void ShaperCurve::showPointMenu (int i)
{
    const auto edit = [this, i] (std::function<void (Point&)> what)
    {
        return [this, i, what]
        {
            if (i < (int) wave.points.size())
            {
                what (wave.points[(size_t) i]);
                change();
            }
        };
    };
    const auto& p = wave.points[(size_t) i];
    const auto isEnd = i == 0 || i + 1 == (int) wave.points.size();
    juce::PopupMenu menu;
    menu.addItem ("Corner", true, ! p.soft, edit ([] (Point& q) { q.soft = false; }));
    menu.addItem ("Smooth", true, p.soft, edit ([] (Point& q) { q.soft = true; }));
    menu.addItem ("Straighten the line after it", p.bend != 0.0f, false, edit ([] (Point& q) { q.bend = 0.0f; }));
    menu.addSeparator();
    menu.addItem ("Remove", ! isEnd, false, [this, i]
    {
        chosen.assign (wave.points.size(), false);
        if (i < (int) chosen.size())
            chosen[(size_t) i] = true;
        removeChosen();
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// One shaper in the row. Click to show it, drag it along to change the order, right-click for more.
class ShaperView::Chip final : public juce::Button
{
public:
    Chip (ShaperView& v, ShaperKind k) : Button (ShaperInfo::get (k).name), kind (k), view (v)
    {
        setTitle (juce::String (ShaperInfo::get (k).name) + " shaper");
        setTooltip (juce::String (ShaperInfo::get (k).says) + ". Drag it along the row to change the order, or right-click for more");
        setWantsKeyboardFocus (false);
        onClick = [this] { view.choose (kind); };
    }

    void paintButton (juce::Graphics& g, bool mouseOver, bool) override
    {
        const auto* unit = view.settings.find (kind);
        const auto lit = view.chosen == kind, on = unit != nullptr && unit->on;
        const auto area = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (lit ? theme::blood : mouseOver ? theme::oxblood : theme::pane);
        g.fillRect (area);
        g.setColour (lit ? theme::redText : theme::edge);
        g.drawRect (area, 1.0f);
        g.setColour (on ? theme::bone : theme::faded);
        g.setFont (theme::heading (17.0f));
        g.drawText (on ? getName() : getName() + " (off)", getLocalBounds().reduced (6, 0), juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return view.showChipMenu (kind);
        Button::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || std::abs (e.getDistanceFromDragStartX()) < 10)
            return;
        dragging = true;
        toFront (false);
        setTopLeftPosition (juce::jmax (0, home + e.getDistanceFromDragStartX()), getY());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        if (! std::exchange (dragging, false))
            return Button::mouseUp (e);
        setState (buttonNormal);
        const auto middle = getBounds().getCentreX();
        auto index = 0;
        for (const auto& other : view.chips)
            if (other.get() != this && other->getBounds().getCentreX() < middle)
                ++index;
        const juce::Component::SafePointer<ShaperView> parent (&view);
        view.move (kind, index);
        if (parent != nullptr)
            parent->resized();
    }

    const ShaperKind kind;
    int home = 0;

private:
    ShaperView& view;
    bool dragging = false;
};

//==============================================================================
ShaperView::ShaperView()
{
    const auto toggle = [this] (juce::ToggleButton& b, const juce::String& name, const juce::String& help, std::function<void()> onClick)
    {
        b.setTitle (name);
        b.setTooltip (help);
        b.setWantsKeyboardFocus (false);
        b.setClickingTogglesState (false);
        b.onClick = std::move (onClick);
        addAndMakeVisible (b);
    };

    setUpButton (*this, back, "Back to the mixer. Esc does the same", [this] { onClose(); });
    setUpButton (*this, presets, "Ready-made shapers to start from, sorted by what they do", [this] { showPresetMenu(); });
    setUpButton (*this, previousPreset, "The preset before this one", [this] { stepPreset (-1); });
    setUpButton (*this, nextPreset, "The next preset, a quick way to try them all while the song plays", [this] { stepPreset (1); });
    previousPreset.setTitle ("Previous preset");
    nextPreset.setTitle ("Next preset");
    setUpButton (*this, adder, "Adds another shaper after the others", [this] { showAddMenu(); });
    toggle (power, "Shaper on", "Switches all of it off, to compare", [this] { onSwitch(); });
    toggle (unitPower, "This shaper on", "Switches just this shaper off, to compare", [this] { editUnit ([] (ShaperUnit& u) { u.on = ! u.on; }); });
    toggle (solo, "Solo this band", "Plays only this band of the sound", [this] { editUnit ([b = band] (ShaperUnit& u) { u.solo = u.solo == b ? -1 : b; }); });
    setUpButton (*this, remove, "Takes this shaper out", [this]
    {
        onEdit ([k = chosen] (ShaperSettings& s) { std::erase_if (s.units, [k] (const ShaperUnit& u) { return u.kind == k; }); });
    });

    mix = std::make_unique<ParamSlider> (mixParam, 100.0);
    mix->setTitle ("Shaper mix");
    mix->onValueChange = [this] { onMix ((float) mix->getValue()); };
    mix->onAutomate = [this] { onAutomateMix(); };
    addAndMakeVisible (*mix);

    curve.onChange = [this] (const ShaperWave& w) { editWave ([&] (ShaperWave& to) { to = w; }); };
    addAndMakeVisible (curve);

    for (size_t i = 0; i < lanes.size(); ++i)
        setUpButton (*this, lanes[i], "Shows this curve. Both work at once", [this, i] { lane = (int) i; refresh(); });
    for (size_t i = 0; i < bandTabs.size(); ++i)
        setUpButton (*this, bandTabs[i], "Shows the curves and knobs of this part of the sound", [this, i] { band = (int) i; refresh(); });
    const std::array<const char*, ShaperCurve::numPens> penHelp { "Edit the curve point by point", "Draws flat steps on the grid", "Draws ramps that fall, on the grid", "Draws ramps that rise, on the grid", "Draws round humps on the grid" };
    for (size_t i = 0; i < pens.size(); ++i)
        setUpButton (*this, pens[i], penHelp[i], [this, i] { curve.pen = (int) i; refresh(); });

    setUpButton (*this, shapes, "Ready-made curves for this shaper", [this] { showShapeMenu(); });
    setUpButton (*this, edit, "Turn the curve round, copy it, or make up a new one", [this] { showEditMenu(); });
    setUpButton (*this, gridButton, "How many parts the grid has", [this]
    {
        juce::PopupMenu menu;
        for (const auto parts : { 2, 4, 8, 16, 32, 64, 3, 6, 12, 24, 48 })
            menu.addItem (juce::String (parts) + (parts % 3 == 0 ? " (triplets)" : ""), true, curve.grid == parts, [this, parts] { curve.grid = parts; refresh(); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (gridButton));
    });
    setUpButton (*this, snapButton, "Points stick to the grid. Hold Shift to swap this while dragging", [this] { curve.snap = ! curve.snap; refresh(); });
    setUpButton (*this, length, "How long one turn of the curve takes", [this] { showLengthMenu(); });
    const auto stretchTurn = [this] (double by)
    {
        editUnit ([by] (ShaperUnit& u)
        {
            const auto& all = shaperLengths();
            for (size_t i = 0; i < all.size(); ++i)
                if (std::abs (all[i].beats - all[(size_t) u.length].beats * by) < 1.0e-6)
                {
                    u.length = (int) i;
                    return;
                }
        });
    };
    setUpButton (*this, half, "Half as long, so twice as fast", [stretchTurn] { stretchTurn (0.5); });
    setUpButton (*this, twice, "Twice as long, so half as fast", [stretchTurn] { stretchTurn (2.0); });
    setUpButton (*this, restart, "What starts the curve over: the song's beat, each loud hit in this sound, or each kick from your drums", [this] { showRestartMenu(); });
    setUpButton (*this, once, "Stops at the end of the curve until it starts over, in place of going round", [this] { editUnit ([] (ShaperUnit& u) { u.once = ! u.once; }); });
    smooth = std::make_unique<ParamSlider> (smoothParam, 0.0);
    smooth->setTooltip ("Rounds off sudden moves");
    smooth->onValueChange = [this] { editUnit ([v = (float) smooth->getValue()] (ShaperUnit& u) { u.smooth = v; }); };
    addAndMakeVisible (*smooth);
}

ShaperView::~ShaperView() = default;

void ShaperView::editUnit (std::function<void (ShaperUnit&)> change)
{
    onEdit ([k = chosen, &change] (ShaperSettings& s) { if (auto* u = s.find (k)) change (*u); });
}

void ShaperView::editWave (std::function<void (ShaperWave&)> change)
{
    editUnit ([&, b = (size_t) band, l = (size_t) lane] (ShaperUnit& u) { change (u.bands[b].waves[l]); });
}

void ShaperView::show (const EffectSettings& e, const juce::String& where)
{
    if (std::exchange (effect, e.id) != e.id)
    {
        lane = 0;
        band = ShaperUnit::middle;
        chosen = e.rack.get().units.empty() ? ShaperKind::volume : e.rack.get().units.front().kind;
    }
    settings = e.rack.get();
    title = "Shaper on " + where;
    power.setToggleState (e.on, juce::dontSendNotification);
    mix->setValue (e.values[0], juce::dontSendNotification);
    refresh();
}

void ShaperView::choose (ShaperKind k)
{
    if (std::exchange (chosen, k) != k)
        lane = 0;
    refresh();
}

void ShaperView::add (ShaperKind k)
{
    onEdit ([k] (ShaperSettings& s) { if (s.find (k) == nullptr) s.units.emplace_back (k); });
    choose (k);
}

void ShaperView::move (ShaperKind k, int newIndex)
{
    chosen = k;
    onEdit ([k, newIndex] (ShaperSettings& s)
    {
        const auto* found = s.find (k);
        if (found == nullptr)
            return;
        const auto unit = *found;
        std::erase_if (s.units, [k] (const ShaperUnit& u) { return u.kind == k; });
        s.units.insert (s.units.begin() + juce::jlimit (0, (int) s.units.size(), newIndex), unit);
    });
}

void ShaperView::refresh()
{
    if (getUnit() == nullptr && ! settings.units.empty())
    {
        chosen = settings.units.front().kind;
        lane = 0;
    }
    const auto* unit = getUnit();

    // The row
    if (! std::equal (chips.begin(), chips.end(), settings.units.begin(), settings.units.end(), [] (const auto& c, const ShaperUnit& u) { return c->kind == u.kind; }))
    {
        std::vector<std::unique_ptr<Chip>> next;
        for (const auto& u : settings.units)
        {
            const auto old = std::find_if (chips.begin(), chips.end(), [&] (const auto& c) { return c != nullptr && c->kind == u.kind; });
            next.push_back (old != chips.end() ? std::move (*old) : std::make_unique<Chip> (*this, u.kind));
            addAndMakeVisible (*next.back());
        }
        chips = std::move (next);
        built.clear();
    }
    for (auto& c : chips)
        c->repaint();
    adder.setEnabled (settings.units.size() < (size_t) numShaperKinds);

    const auto any = unit != nullptr;
    for (auto* c : std::initializer_list<juce::Component*> { &unitPower, &remove, &curve, &shapes, &edit, &gridButton, &snapButton, &length, &half, &twice, &restart, &once, smooth.get() })
        c->setVisible (any);
    for (auto& p : pens)
        p.setVisible (any);
    if (! any)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &solo, &lanes[0], &lanes[1], &bandTabs[0], &bandTabs[1], &bandTabs[2] })
            c->setVisible (false);
        knobs.clear();
        built.clear();
        resized();
        return repaint();
    }

    const auto& info = ShaperInfo::get (chosen);
    if (! unit->has (band))
        band = ShaperUnit::middle;
    lane = juce::jmin (lane, (int) info.lanes.size() - 1);
    const auto split = unit->hasLow() || unit->hasHigh();
    for (size_t i = 0; i < bandTabs.size(); ++i)
    {
        bandTabs[i].setVisible (split && unit->has ((int) i));
        bandTabs[i].setToggleState (band == (int) i, juce::dontSendNotification);
    }
    solo.setVisible (split);
    solo.setToggleState (unit->solo == band, juce::dontSendNotification);
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        lanes[i].setVisible (info.lanes.size() > 1);
        if (i < info.lanes.size())
            lanes[i].setButtonText (info.lanes[i].name);
        lanes[i].setToggleState (lane == (int) i, juce::dontSendNotification);
    }
    for (size_t i = 0; i < pens.size(); ++i)
        pens[i].setToggleState (curve.pen == (int) i, juce::dontSendNotification);

    unitPower.setToggleState (unit->on, juce::dontSendNotification);
    gridButton.setButtonText ("Grid " + juce::String (curve.grid));
    snapButton.setToggleState (curve.snap, juce::dontSendNotification);
    length.setButtonText (shaperLengths()[(size_t) unit->length].name);
    restart.setButtonText (restartNames[(size_t) unit->restart]);
    once.setToggleState (unit->once, juce::dontSendNotification);
    smooth->setValue (unit->smooth, juce::dontSendNotification);

    const auto& b = unit->bands[(size_t) band];
    const auto beats = unit->getBeats();
    const std::array<double, 6> reaches { 1.0, 4.0 / beats, 8.0 / beats, 16.0 / beats, 0.0, 0.0 };
    curve.show (b.waves[(size_t) lane], chosen, lane, band, beats, chosen == ShaperKind::time ? reaches[(size_t) juce::jlimit (0, 5, juce::roundToInt (b.knobs[0]))] : 0.0);

    if (const auto wanted = juce::String (effect) + "/" + info.key + "/" + juce::String (band); std::exchange (built, wanted) != wanted)
        buildKnobs();
    for (auto& k : knobs)
        k.slider->setValue (k.read (*unit), juce::dontSendNotification);
    resized();
    repaint();
}

ParamSlider& ShaperView::addKnob (const EffectParam& p, float value, const juce::String& help, std::function<void (ShaperUnit&, float)> set)
{
    auto slider = std::make_unique<ParamSlider> (p, value);
    if (help.isNotEmpty())
        slider->setTooltip (help);
    slider->onValueChange = [this, s = slider.get(), set] { editUnit ([&] (ShaperUnit& u) { set (u, (float) s->getValue()); }); };
    addAndMakeVisible (*slider);
    knobs.push_back ({ std::move (slider), {} });
    return *knobs.back().slider;
}

void ShaperView::buildKnobs()
{
    knobs.clear();
    const auto& info = ShaperInfo::get (chosen);
    const auto& unit = *getUnit();
    const auto b = (size_t) band;

    // Moves a whole curve up or down
    for (size_t l = 0; l < info.lanes.size(); ++l)
    {
        const EffectParam whole { "height", info.lanes[l].name, 0.0f, 1.0f, info.lanes[l].rest, 0.5f, Unit::plain };
        auto& slider = addKnob (whole, 0.0f, "Moves the whole curve up or down", [this, b, l] (ShaperUnit& u, float v)
        {
            u.bands[b].waves[l] = held;
            u.bands[b].waves[l].shift (v - heldAt);
        });
        slider.say = info.lanes[l].format;
        slider.setTitle (juce::String (info.lanes[l].name) + " height");
        slider.setDoubleClickReturnValue (false, 0.0);
        const auto hold = [this, b, l]
        {
            if (const auto* u = getUnit())
            {
                held = u->bands[b].waves[l];
                heldAt = held.getMiddle();
            }
        };
        slider.onDragStart = hold;
        const auto set = slider.onValueChange;
        slider.onValueChange = [hold, set, s = &slider]
        {
            if (! s->isMouseButtonDown())
                hold();
            set();
        };
        knobs.back().read = [b, l] (const ShaperUnit& u) { return u.bands[b].waves[l].getMiddle(); };
    }
    for (size_t k = 0; k < info.knobs.size(); ++k)
    {
        addKnob (info.knobs[k], unit.bands[b].knobs[k], {}, [b, k] (ShaperUnit& u, float v) { u.bands[b].knobs[k] = v; });
        knobs.back().read = [b, k] (const ShaperUnit& u) { return u.bands[b].knobs[k]; };
    }
    addKnob (mixParam, unit.bands[b].mix, "How much of this shaper you hear, against the sound going into it", [b] (ShaperUnit& u, float v) { u.bands[b].mix = v; });
    knobs.back().read = [b] (const ShaperUnit& u) { return u.bands[b].mix; };

    if (chosen != ShaperKind::time)
    {
        addKnob (followParam, 0.0f, "Louder sound pushes the curve up, or down when this is below zero", [b] (ShaperUnit& u, float v) { u.bands[b].follow = v; });
        knobs.back().read = [b] (const ShaperUnit& u) { return u.bands[b].follow; };
        addKnob (thresholdParam, 0.0f, "How loud it has to be before it pushes the curve", [b] (ShaperUnit& u, float v) { u.bands[b].threshold = v; });
        knobs.back().read = [b] (const ShaperUnit& u) { return u.bands[b].threshold; };
        addKnob (attackParam, 0.0f, "How quickly loud sound pushes the curve", [b] (ShaperUnit& u, float v) { u.bands[b].attack = v; });
        knobs.back().read = [b] (const ShaperUnit& u) { return u.bands[b].attack; };
        addKnob (releaseParam, 0.0f, "How slowly the curve comes back", [b] (ShaperUnit& u, float v) { u.bands[b].release = v; });
        knobs.back().read = [b] (const ShaperUnit& u) { return u.bands[b].release; };
    }

    for (const auto low : { true, false })
    {
        auto& slider = addKnob (low ? lowParam : highParam, 0.0f, low ? "Splits off the lows, which get curves and knobs of their own. All the way down is off" : "Splits off the highs, which get curves and knobs of their own. All the way up is off", {});
        slider.onValueChange = [this, low, s = &slider] { setSplit (low, (float) s->getValue()); };
        slider.say = [low, p = low ? lowParam : highParam] (float v) { return (low ? v <= ShaperUnit::noLow + 0.5f : v >= ShaperUnit::noHigh - 50.0f) ? juce::String ("Off") : p.format (v); };
        knobs.back().read = [low] (const ShaperUnit& u) { return low ? u.lowSplit : u.highSplit; };
    }
}

// A new band starts as a copy of the one it came from, so nothing changes until you change it
void ShaperView::setSplit (bool low, float hz)
{
    editUnit ([low, hz] (ShaperUnit& u)
    {
        const auto was = low ? u.hasLow() : u.hasHigh();
        (low ? u.lowSplit : u.highSplit) = hz;
        if (low)
            u.lowSplit = juce::jmin (hz, u.highSplit / 1.2f);
        else
            u.highSplit = juce::jmax (hz, u.lowSplit * 1.2f);
        if (! was && (low ? u.hasLow() : u.hasHigh()))
            u.bands[low ? ShaperUnit::low : ShaperUnit::high] = u.bands[ShaperUnit::middle];
        if (u.solo >= 0 && ! u.has (u.solo))
            u.solo = -1;
    });
}

void ShaperView::update (const ShaperScope* scope)
{
    if (! isShowing() || getUnit() == nullptr)
        return;
    if ((wasShown = ! wasShown))                          // 30 times a second is plenty
        curve.show (scope);
}

bool ShaperView::handleKey (const juce::KeyPress& key)
{
    if (key == juce::KeyPress (juce::KeyPress::escapeKey))
        onClose();
    else if (key == juce::KeyPress (juce::KeyPress::deleteKey) || key == juce::KeyPress (juce::KeyPress::backspaceKey))
        curve.removeChosen();
    else
        return false;
    return true;
}

//==============================================================================
void ShaperView::showAddMenu()
{
    juce::PopupMenu menu;
    for (int k = 0; k < numShaperKinds; ++k)
    {
        const auto kind = (ShaperKind) k;
        const auto& info = ShaperInfo::get (kind);
        if (settings.find (kind) == nullptr)
            menu.addItem (juce::String (info.name) + "  -  " + info.says, [this, kind] { add (kind); });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (adder));
}

void ShaperView::showPresetMenu()
{
    juce::PopupMenu menu;
    const auto now = findPreset();
    for (const auto& group : ShaperSettings::presets())
    {
        juce::PopupMenu list;
        auto inHere = false;
        for (const auto& p : group.presets)
        {
            inHere = inHere || now == p.name;
            list.addItem (juce::String (p.name) + "  -  " + p.says, true, now == p.name, [this, name = juce::String (p.name)] { usePreset (name); });
        }
        menu.addSubMenu (group.name, list, true, nullptr, inHere);
    }
    menu.addSeparator();
    menu.addItem ("Clear", ! settings.units.empty(), false, [this] { onEdit ([] (ShaperSettings& s) { s.units.clear(); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presets));
}

void ShaperView::usePreset (const juce::String& name)
{
    lastPreset = name;
    onEdit ([&] (ShaperSettings& s) { s = ShaperSettings::fromPreset (name); });
    choose (settings.units.empty() ? ShaperKind::volume : settings.units.front().kind);
}

juce::String ShaperView::findPreset() const
{
    for (const auto& group : ShaperSettings::presets())
        for (const auto& p : group.presets)
            if (ShaperSettings::fromPreset (p.name) == settings)
                return p.name;
    return {};
}

void ShaperView::stepPreset (int by)
{
    juce::StringArray all;
    for (const auto& group : ShaperSettings::presets())
        for (const auto& p : group.presets)
            all.add (p.name);
    // From the one it is, or the last one picked if it has been changed since
    auto name = findPreset();
    if (name.isEmpty())
        name = lastPreset;
    const auto at = all.indexOf (name);
    usePreset (all[at < 0 ? 0 : (at + by + all.size()) % all.size()]);
}

void ShaperView::showShapeMenu()
{
    juce::PopupMenu menu;
    for (const auto& shape : ShaperInfo::get (chosen).shapes)
        menu.addItem (shape.name, [this, wave = shape.wave] { editWave ([&] (ShaperWave& w) { w = wave; }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (shapes));
}

void ShaperView::showEditMenu()
{
    const auto* unit = getUnit();
    if (unit == nullptr)
        return;
    const auto change = [this] (std::function<void (ShaperWave&)> what) { return [this, what] { editWave (what); }; };
    const auto step = 1.0f / (float) curve.grid;
    juce::PopupMenu menu;
    menu.addItem ("Backwards", change ([] (ShaperWave& w) { w.flipAcross(); }));
    menu.addItem ("Upside down", change ([] (ShaperWave& w) { w.flipOver(); }));
    menu.addItem ("Twice as fast", unit->bands[(size_t) band].waves[(size_t) lane].points.size() * 2 <= ShaperWave::maxPoints, false, change ([] (ShaperWave& w) { w.faster(); }));
    menu.addItem ("Move left one part", change ([step] (ShaperWave& w) { w.turn (-step); }));
    menu.addItem ("Move right one part", change ([step] (ShaperWave& w) { w.turn (step); }));
    menu.addSeparator();
    menu.addItem ("Random", change ([parts = juce::jmin (16, curve.grid)] (ShaperWave& w)
    {
        auto& random = juce::Random::getSystemRandom();
        w.points = { { 0.0f, 0.0f }, { 1.0f, 0.0f } };
        for (int i = 0; i < parts; ++i)
        {
            const auto y = random.nextFloat();
            w.stamp ((float) i / (float) parts, (float) (i + 1) / (float) parts, random.nextInt (3) == 0 ? std::vector<Point> { { 0.0f, y }, { 1.0f, y * 0.3f } } : std::vector<Point> { { 0.0f, y }, { 1.0f, y } });
        }
    }));
    menu.addItem ("Flat", change ([rest = ShaperInfo::get (chosen).lanes[(size_t) lane].rest] (ShaperWave& w) { w.points = { { 0.0f, rest }, { 1.0f, rest } }; }));
    menu.addSeparator();
    menu.addItem ("Copy curve", [this] { if (const auto* u = getUnit()) copied = u->bands[(size_t) band].waves[(size_t) lane]; });
    menu.addItem ("Paste curve", copied.has_value(), false, change ([] (ShaperWave& w) { if (copied.has_value()) w = *copied; }));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (edit));
}

void ShaperView::showLengthMenu()
{
    const auto* unit = getUnit();
    if (unit == nullptr)
        return;
    juce::PopupMenu menu;
    const auto& all = shaperLengths();
    for (size_t i = 0; i < all.size(); ++i)
        menu.addItem (all[i].name, true, unit->length == (int) i, [this, i] { editUnit ([i] (ShaperUnit& u) { u.length = (int) i; }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (length));
}

void ShaperView::showRestartMenu()
{
    const auto* unit = getUnit();
    if (unit == nullptr)
        return;
    juce::PopupMenu menu;
    const std::array<const char*, 3> says { "Follows the song's beat", "Starts over on each loud hit in this sound", "Starts over on each kick from your drum machines" };
    for (size_t i = 0; i < says.size(); ++i)
        menu.addItem (says[i], true, unit->restart == (int) i, [this, i]
        {
            editUnit ([i] (ShaperUnit& u)
            {
                if ((u.restart == ShaperUnit::withSong) != (i == ShaperUnit::withSong))
                    u.once = i != ShaperUnit::withSong;            // going round between hits is rarely wanted
                u.restart = (int) i;
            });
        });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (restart));
}

void ShaperView::showChipMenu (ShaperKind kind)
{
    choose (kind);
    const auto* unit = getUnit();
    if (unit == nullptr)
        return;
    const auto index = (int) (unit - settings.units.data());
    juce::PopupMenu menu;
    menu.addItem (unit->on ? "Switch off" : "Switch on", [this] { unitPower.onClick(); });
    menu.addItem ("Move left", index > 0, false, [this, kind, index] { move (kind, index - 1); });
    menu.addItem ("Move right", index + 1 < (int) settings.units.size(), false, [this, kind, index] { move (kind, index + 1); });
    menu.addSeparator();
    menu.addItem ("Remove", [this] { remove.onClick(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
void ShaperView::paint (juce::Graphics& g)
{
    g.fillAll (theme::pane);
    g.setColour (theme::edge);
    g.drawRect (getLocalBounds(), 1);
    g.setColour (theme::bone);
    g.setFont (theme::heading (22.0f));
    g.drawText (title, headline, juce::Justification::centredLeft);
    if (getUnit() == nullptr)
    {
        g.setColour (theme::faded);
        g.setFont (theme::typed (16.0f));
        g.drawText ("Nothing here yet. Press + Add shaper, or start from one of the Presets.", plot, juce::Justification::centred);
    }
}

void ShaperView::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    if (area.isEmpty())
        return;
    const auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int width, bool fromRight = false)
    {
        c.setBounds (fromRight ? row.removeFromRight (width) : row.removeFromLeft (width));
        fromRight ? row.removeFromRight (6) : row.removeFromLeft (6);
    };
    const auto placeButton = [&] (juce::Rectangle<int>& row, juce::TextButton& b) { place (row, b, getButtonWidth (b.getButtonText())); };

    auto top = area.removeFromTop (28);
    placeButton (top, back);
    top.removeFromLeft (6);
    place (top, power, 56, true);
    place (top, *mix, 170, true);
    top.removeFromRight (8);
    place (top, nextPreset, 28, true);
    place (top, presets, getButtonWidth (presets.getButtonText()), true);
    place (top, previousPreset, 28, true);
    headline = top;
    area.removeFromTop (6);

    auto row = area.removeFromTop (30);
    place (row, adder, getButtonWidth (adder.getButtonText()), true);
    if (! chips.empty())
    {
        const auto each = juce::jmin (118, (row.getWidth() + 5) / (int) chips.size());
        for (auto& c : chips)
        {
            c->home = row.getX();
            c->setBounds (row.removeFromLeft (each).withTrimmedRight (5));
        }
    }
    area.removeFromTop (8);
    plot = area;
    if (getUnit() == nullptr)
        return;

    auto last = area.removeFromBottom (28);
    area.removeFromBottom (6);

    // The knobs, in two columns
    auto side = area.removeFromRight (juce::jlimit (340, 480, area.getWidth() * 36 / 100));
    area.removeFromRight (14);
    row = side.removeFromTop (28);
    place (row, remove, getButtonWidth (remove.getButtonText()), true);
    place (row, unitPower, 56, true);
    for (auto& tab : bandTabs)
        if (tab.isVisible())
            place (row, tab, 50);
    if (solo.isVisible())
        place (row, solo, 62);
    side.removeFromTop (6);
    const auto count = (int) knobs.size(), rows = (count + 1) / 2, column = (side.getWidth() - 20) / 2;
    const auto height = juce::jlimit (22, 42, side.getHeight() / juce::jmax (1, rows));
    for (int i = 0; i < count; ++i)
        knobs[(size_t) i].slider->setBounds (side.getX() + (i / rows) * (column + 20), side.getY() + (i % rows) * height, column, height - 5);

    // The curve, with its tools over it, and its timing under everything
    row = area.removeFromTop (28);
    for (auto& l : lanes)
        if (l.isVisible())
            placeButton (row, l);
    if (lanes[0].isVisible())
        row.removeFromLeft (8);
    for (auto& p : pens)
        placeButton (row, p);
    area.removeFromTop (6);
    curve.setBounds (area);

    placeButton (last, shapes);
    placeButton (last, edit);
    placeButton (last, gridButton);
    placeButton (last, snapButton);
    last.removeFromLeft (8);
    placeButton (last, half);
    place (last, length, 92);
    placeButton (last, twice);
    last.removeFromLeft (8);
    place (last, restart, 116);
    placeButton (last, once);
    smooth->setBounds (row.removeFromRight (juce::jmin (150, row.getWidth())));
    smooth->setVisible (smooth->getWidth() > 80);
}

} // namespace deadbeat
