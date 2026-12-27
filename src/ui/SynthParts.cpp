#include "SynthParts.h"

namespace deadbeat
{

namespace
{
    constexpr float turnStart = -2.35619f, turn = 4.71239f;      // a knob goes three quarters of the way round

    void drawFrame (juce::Graphics& g, juce::Rectangle<int> area)
    {
        g.setColour (theme::edge);
        g.drawRect (area.toFloat(), 1.5f);
    }

    void drawGrip (juce::Graphics& g, juce::Point<float> at)
    {
        const auto box = juce::Rectangle<float> (10.0f, 10.0f).withCentre (at);
        g.setColour (theme::redText);
        g.fillRect (box);
        g.setColour (theme::bone);
        g.drawRect (box, 1.5f);
    }

    void drawHead (juce::Graphics& g, float x, int height)
    {
        g.setColour (juce::Colours::white);
        g.fillRect (x - 1.0f, 0.0f, 2.0f, (float) height);
    }

    bool hasMoved (float a, float b)    { return std::abs (a - b) > 0.002f; }
}

void SynthFace::read (const SynthScope& scope)
{
    sounding = scope.sounding;
    for (size_t i = 0; i < live.size(); ++i)
        live[i] = sounding ? scope.values[i].load() : patch.values[i];
    for (size_t i = 0; i < envs.size(); ++i)
        envs[i] = scope.envs[i];
    for (size_t i = 0; i < lfos.size(); ++i)
        lfos[i] = scope.lfos[i];
}

void SynthFace::link (int target)
{
    const auto from = std::exchange (armed, -1);
    if (SynthPatch::canLink (from, target))
        onEdit ([=] (SynthPatch& p) { p.link (from, target, param::isPitch (target) ? 0.1f : 0.3f); });
    if (onArm)
        onArm();
}

//==============================================================================
SynthKnob::SynthKnob (SynthFace& f, int p)
    : Slider (RotaryVerticalDrag, NoTextBox), face (f), index (p)
{
    setMouseDragSensitivity (170);
    setWantsKeyboardFocus (false);
    onValueChange = [this]
    {
        if (! linking)
            face.set (index, (float) getValue());
    };
    setParam (p);
}

void SynthKnob::setParam (int p)
{
    index = p;
    const auto steps = param::isPitch (p) ? 48 : p < param::sub && p % param::perOsc == param::unison ? 15
                     : p >= param::lfos && p < param::macros && (p - param::lfos) % param::perLfo == param::rate ? 8 : 0;
    setRange (0.0, 1.0, steps > 0 ? 1.0 / steps : 0.0);
    setDoubleClickReturnValue (true, ParamInfo::get (p).initial, juce::ModifierKeys::noModifiers);
    refresh();
}

void SynthKnob::refresh()
{
    setValue (face.patch.values[(size_t) index], juce::dontSendNotification);
    setTitle (paramLabel (face.patch, index));
    setTooltip (getTitle());
    repaint();
}

void SynthKnob::animate()
{
    const auto now = face.sounding && face.patch.isLinked (index) ? face.live[(size_t) index] : -1.0f;
    if (hasMoved (now, shown))
    {
        shown = now;
        repaint();
    }
}

juce::String SynthKnob::getTextFromValue (double v)    { return paramText (face.patch, index, (float) v); }

void SynthKnob::paint (juce::Graphics& g)
{
    if (face.armed >= 0 && SynthPatch::canLink (face.armed, index))
        g.fillAll (theme::blood);

    auto area = getLocalBounds();
    const auto value = area.removeFromBottom (13), name = area.removeFromBottom (15);
    const auto centre = juce::Point<float> ((float) area.getCentreX(), (float) area.getY() + 23.0f);
    const auto position = (float) getValue();
    const auto ring = [&] (float radius, float from, float to, juce::Colour colour, float thickness)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, turnStart + turn * juce::jmin (from, to), turnStart + turn * juce::jmax (from, to), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (thickness));
    };

    ring (14.0f, 0.0f, 1.0f, juce::Colour (0xff48282c), 3.5f);
    ring (14.0f, param::isPitch (index) ? 0.5f : 0.0f, position, theme::bone, 3.5f);

    if (face.patch.isLinked (index))
    {
        auto low = 0.0f, high = 0.0f;
        for (const auto& l : face.patch.links)
            if (l.target == index)
            {
                const auto reach = param::isPitch (index) ? linkSemitones (l.amount) / 48.0f : l.amount;
                const auto both = param::isPitch (index) && source::isLfo (l.source);
                low += both ? -std::abs (reach) : juce::jmin (0.0f, reach);
                high += both ? std::abs (reach) : juce::jmax (0.0f, reach);
            }
        // Never so small that a link can't be seen
        ring (20.0f, juce::jlimit (0.0f, 1.0f, position + low - 0.01f), juce::jlimit (0.0f, 1.0f, position + high + 0.01f), theme::redText, 3.0f);
        if (shown >= 0.0f)
        {
            const auto dot = centre.getPointOnCircumference (20.0f, turnStart + turn * shown);
            g.setColour (theme::redText);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (dot));
        }
    }

    const auto angle = turnStart + turn * position;
    g.setColour (theme::bone);
    g.drawLine ({ centre.getPointOnCircumference (3.0f, angle), centre.getPointOnCircumference (10.5f, angle) }, 3.0f);
    g.setFont (theme::heading (15.0f));
    g.drawFittedText (paramName (face.patch, index), name, juce::Justification::centred, 1, 0.7f);
    g.setFont (theme::typed (12.5f));
    g.drawText (getTextFromValue (getValue()), value, juce::Justification::centred, false);
}

void SynthKnob::mouseDown (const juce::MouseEvent& e)
{
    linking = face.armed >= 0 || e.mods.isPopupMenu();
    if (face.armed >= 0)
        return face.link (index);
    if (linking)
    {
        juce::PopupMenu menu;
        menu.addItem ("Automate this in the song", [this] { face.onAutomate (index); });
        menu.addItem ("Back to " + paramText (face.patch, index, ParamInfo::get (index).initial), [this] { face.set (index, ParamInfo::get (index).initial); });
        if (const auto macro = index - param::macros; macro >= 0 && macro < param::numMacros)
            menu.addItem ("Rename", [this, macro]
            {
                askForText (*getParentComponent(), getBounds().removeFromBottom (28).expanded (10, 0), face.patch.macros[(size_t) macro],
                            [this, macro] (const juce::String& name) { face.onEdit ([=] (SynthPatch& p) { p.macros[(size_t) macro] = name.substring (0, 24); }); });
            });
        if (face.patch.isLinked (index))
            menu.addItem ("Remove its links", [this] { face.onEdit ([i = index] (SynthPatch& p) { std::erase_if (p.links, [=] (const Link& l) { return l.target == i; }); }); });
        return menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }
    Slider::mouseDown (e);
}

void SynthKnob::mouseDrag (const juce::MouseEvent& e)    { if (! linking) Slider::mouseDrag (e); }

void SynthKnob::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (linking, false))
        Slider::mouseUp (e);
}

//==============================================================================
WavePicture::WavePicture (SynthFace& f, int i) : face (f), osc (i)
{
    setTitle ("Osc " + juce::String (osc + 1) + " waves");
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void WavePicture::refresh()
{
    if (const std::pair from { face.patch.table[(size_t) osc], face.patch.ownTable[(size_t) osc] }; waves == nullptr || wavesFrom != from)
    {
        wavesFrom = from;
        waves = findTable (face.patch, osc);
        stack = {};
    }
    shown = { face.patch.values[(size_t) param::osc (osc, param::pos)], face.patch.values[(size_t) param::osc (osc, param::warp)] };
    repaint();
}

void WavePicture::animate()
{
    const auto place = face.live[(size_t) param::osc (osc, param::pos)], warp = face.live[(size_t) param::osc (osc, param::warp)];
    if (hasMoved (place, shown.first) || hasMoved (warp, shown.second))
    {
        shown = { place, warp };
        repaint();
    }
}

juce::Path WavePicture::getWave (float place, float warp) const
{
    // Stacked back to front, up and to the right
    const auto w = (float) getWidth(), h = (float) getHeight();
    const auto left = w * (0.03f + 0.22f * place), middle = h * (0.78f - 0.53f * place), tall = h * 0.17f, wide = w * 0.72f;
    const auto at = place * (float) (waves->getNumFrames() - 1);
    const auto first = juce::jmin (waves->getNumFrames() - 2, (int) at);
    const auto *a = waves->frame (first, 2), *b = waves->frame (first + 1, 2);
    const auto points = juce::jlimit (40, 220, getWidth() / 2);

    juce::Path path;
    for (int i = 0; i <= points; ++i)
    {
        const auto x = (float) i / (float) points;
        const auto time = warpedTime (face.patch.warp[(size_t) osc], 0.008f + 0.984f * x, warp);     // without the jump back to the start
        const auto sample = juce::jlimit (0, Wavetable::size - 1, (int) (time * (float) Wavetable::size));
        const juce::Point<float> p (left + x * wide, middle - tall * (a[sample] + (b[sample] - a[sample]) * (at - (float) first)));
        i == 0 ? path.startNewSubPath (p) : path.lineTo (p);
    }
    return path;
}

void WavePicture::paint (juce::Graphics& g)
{
    const auto warp = face.patch.values[(size_t) param::osc (osc, param::warp)];
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto wanted = std::tuple (face.patch.warp[(size_t) osc], face.patch.warp[(size_t) osc] == Warp::none ? 0.0f : warp, getWidth(), getHeight(), scale);
    if (drawn != wanted || stack.isNull())
    {
        drawn = wanted;
        stack = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)), juce::jmax (1, juce::roundToInt ((float) getHeight() * scale)), true);
        juce::Graphics s (stack);
        s.addTransform (juce::AffineTransform::scale (scale));
        s.fillAll (theme::ink);
        s.setColour (juce::Colour (0xff8f2a33));
        for (int i = 12; i >= 0; --i)
            s.strokePath (getWave ((float) i / 12.0f, warp), juce::PathStrokeType (1.2f));
    }
    g.drawImage (stack, getLocalBounds().toFloat());
    g.setColour (juce::Colours::white);
    g.strokePath (getWave (shown.first, shown.second), juce::PathStrokeType (2.5f, juce::PathStrokeType::curved));
    drawFrame (g, getLocalBounds());
}

void WavePicture::mouseDown (const juce::MouseEvent&)    { grabbed = face.patch.values[(size_t) param::osc (osc, param::pos)]; }

void WavePicture::mouseDrag (const juce::MouseEvent& e)
{
    face.set (param::osc (osc, param::pos), juce::jlimit (0.0f, 1.0f, grabbed - (float) e.getDistanceFromDragStartY() / 170.0f));
}

//==============================================================================
FilterPicture::FilterPicture (SynthFace& f) : face (f)
{
    setTitle ("Filter curve");
    setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
}

void FilterPicture::setFilter (int i)
{
    index = i;
    shown = { face.live[(size_t) param::filter (index, param::cutoff)], face.live[(size_t) param::filter (index, param::reso)] };
    repaint();
}

void FilterPicture::animate()
{
    const auto old = shown;
    const std::pair now { face.live[(size_t) param::filter (index, param::cutoff)], face.live[(size_t) param::filter (index, param::reso)] };
    if (hasMoved (now.first, old.first) || hasMoved (now.second, old.second))
        setFilter (index);
}

void FilterPicture::paint (juce::Graphics& g)
{
    const auto w = (float) getWidth(), h = (float) getHeight();
    g.fillAll (theme::ink);
    g.setColour (theme::rule);
    for (const auto hz : { 100.0f, 1000.0f, 10000.0f })
        g.fillRect (w * std::log (hz / 20.0f) / std::log (1000.0f), 0.0f, 1.0f, h);
    g.fillRect (0.0f, h * 0.36f, w, 1.0f);

    juce::Path line;
    for (float x = 0.0f; x <= w; x += 2.0f)
    {
        const auto db = filterDb (face.patch.filter[(size_t) index], shown.first, shown.second, toHz (x / w));
        const auto y = juce::jlimit (3.0f, h + 3.0f, h * (0.36f - db / 72.0f));
        x == 0.0f ? line.startNewSubPath (x, y) : line.lineTo (x, y);
    }
    auto fill = line;
    fill.lineTo (w, h + 3.0f);
    fill.lineTo (0.0f, h + 3.0f);
    g.setColour (theme::oxblood);
    g.fillPath (fill);
    g.setColour (theme::redText);
    g.strokePath (line, juce::PathStrokeType (2.5f));
    drawFrame (g, getLocalBounds());
}

void FilterPicture::mouseDown (const juce::MouseEvent& e)
{
    const auto x = juce::jlimit (0.0f, 1.0f, e.position.x / (float) getWidth()), y = juce::jlimit (0.0f, 1.0f, 1.0f - e.position.y / (float) getHeight());
    face.onEdit ([=, i = index] (SynthPatch& p)
    {
        p.values[(size_t) param::filter (i, param::cutoff)] = x;
        p.values[(size_t) param::filter (i, param::reso)] = y;
    });
}

//==============================================================================
EnvelopePicture::EnvelopePicture (SynthFace& f) : face (f)
{
    setTitle ("Envelope shape");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void EnvelopePicture::setEnvelope (int i)    { index = i; repaint(); }

void EnvelopePicture::animate()
{
    const auto now = face.sounding ? face.envs[(size_t) index] : -1.0f;
    if (hasMoved (now, shown))
    {
        shown = now;
        repaint();
    }
}

EnvelopePicture::Shape EnvelopePicture::getShape() const
{
    const auto* v = face.patch.values.data() + param::env (index, 0);
    const auto unit = ((float) getWidth() - 16.0f) / 3.6f;       // each part takes up to one of these, and the hold is what's left over
    Shape s {};
    s.top = 10.0f;
    s.bottom = (float) getHeight() - 9.0f;
    s.attack = 8.0f + v[param::attack] * unit;
    s.decay = s.attack + 3.0f + v[param::decay] * unit;
    s.hold = s.decay + 0.5f * unit;
    s.release = s.hold + 3.0f + v[param::release] * unit;
    s.sustain = s.bottom + (s.top - s.bottom) * v[param::sustain];
    return s;
}

void EnvelopePicture::paint (juce::Graphics& g)
{
    const auto s = getShape();
    juce::Path line;
    line.startNewSubPath (8.0f, s.bottom);
    line.lineTo (s.attack, s.top);
    for (int i = 1; i <= 16; ++i)
        line.lineTo (s.attack + (s.decay - s.attack) * (float) i / 16.0f, s.sustain + (s.top - s.sustain) * envelopeFall ((float) i / 16.0f));
    line.lineTo (s.hold, s.sustain);
    for (int i = 1; i <= 16; ++i)
        line.lineTo (s.hold + (s.release - s.hold) * (float) i / 16.0f, s.bottom + (s.sustain - s.bottom) * envelopeFall ((float) i / 16.0f));

    g.fillAll (theme::ink);
    g.setColour (theme::oxblood);
    g.fillPath (line);
    g.setColour (theme::bone);
    g.strokePath (line, juce::PathStrokeType (2.5f));
    drawGrip (g, { s.attack, s.top });
    drawGrip (g, { s.decay, s.sustain });
    drawGrip (g, { s.release, s.bottom });

    if (shown >= 0.0f && shown < 4.0f)
    {
        const float edges[] { 8.0f, s.attack, s.decay, s.hold, s.release };
        const auto stage = (int) shown;
        const auto along = stage == 2 ? 0.5f : shown - (float) stage;
        drawHead (g, edges[stage] + (edges[stage + 1] - edges[stage]) * along, getHeight());
    }
    drawFrame (g, getLocalBounds());
}

void EnvelopePicture::mouseDown (const juce::MouseEvent& e)
{
    const auto s = getShape();
    const float grips[] { s.attack, s.decay, s.release };
    grabbed = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs (grips[i] - e.position.x) < std::abs (grips[grabbed] - e.position.x))
            grabbed = i;
    mouseDrag (e);
}

void EnvelopePicture::mouseDrag (const juce::MouseEvent& e)
{
    const auto s = getShape();
    const auto unit = ((float) getWidth() - 16.0f) / 3.6f;
    const auto along = [&] (float from) { return juce::jlimit (0.0f, 1.0f, (e.position.x - from) / unit); };
    face.onEdit ([&] (SynthPatch& p)
    {
        auto* v = p.values.data() + param::env (index, 0);
        if (grabbed == 0)
            v[param::attack] = along (8.0f);
        else if (grabbed == 1)
        {
            v[param::decay] = along (s.attack + 3.0f);
            v[param::sustain] = juce::jlimit (0.0f, 1.0f, (s.bottom - e.position.y) / (s.bottom - s.top));
        }
        else
            v[param::release] = along (s.hold + 3.0f);
    });
}

//==============================================================================
LfoPicture::LfoPicture (SynthFace& f) : face (f)
{
    setTitle ("LFO shape");
    setTooltip ("Click to add a point, drag to move it, right-click to remove it");
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
}

void LfoPicture::setLfo (int i)
{
    if (index != i)
        grabbed = -1;
    index = i;
    repaint();
}

void LfoPicture::animate()
{
    const auto now = face.sounding ? face.lfos[(size_t) index] : -1.0f;
    if (hasMoved (now, shown))
    {
        shown = now;
        repaint();
    }
}

juce::Point<float> LfoPicture::toScreen (LfoShape::Point p) const
{
    return { p.x * (float) getWidth(), (float) getHeight() - 8.0f - p.y * ((float) getHeight() - 16.0f) };
}

LfoShape::Point LfoPicture::fromScreen (juce::Point<float> p) const
{
    return { juce::jlimit (0.0f, 1.0f, p.x / (float) getWidth()), juce::jlimit (0.0f, 1.0f, ((float) getHeight() - 8.0f - p.y) / ((float) getHeight() - 16.0f)) };
}

void LfoPicture::paint (juce::Graphics& g)
{
    const auto& shape = face.patch.lfos[(size_t) index];
    const auto w = (float) getWidth(), h = (float) getHeight();
    g.fillAll (theme::ink);
    g.setColour (theme::rule);
    for (int i = 1; i < 4; ++i)
        g.fillRect (w * (float) i / 4.0f, 0.0f, 1.0f, h);
    g.fillRect (0.0f, h * 0.5f, w, 1.0f);

    juce::Path line;
    for (size_t i = 0; i + 1 < shape.points.size(); ++i)
    {
        const auto a = shape.points[i], b = shape.points[i + 1];
        if (i == 0)
            line.startNewSubPath (toScreen (a));
        for (int n = 1; n <= (shape.smooth ? 24 : 1); ++n)
        {
            const auto along = (float) n / (shape.smooth ? 24.0f : 1.0f);
            const auto eased = shape.smooth ? 0.5f - 0.5f * std::cos (along * juce::MathConstants<float>::pi) : along;
            line.lineTo (toScreen ({ a.x + (b.x - a.x) * along, a.y + (b.y - a.y) * eased }));
        }
    }
    auto fill = line;
    fill.lineTo (w, h);
    fill.lineTo (0.0f, h);
    g.setColour (theme::oxblood);
    g.fillPath (fill);
    g.setColour (theme::bone);
    g.strokePath (line, juce::PathStrokeType (2.5f));
    for (const auto& p : shape.points)
    {
        const auto at = toScreen (p);
        drawGrip (g, { juce::jlimit (6.0f, w - 6.0f, at.x), at.y });
    }
    if (shown >= 0.0f)
        drawHead (g, shown * w, getHeight());
    drawFrame (g, getLocalBounds());
}

void LfoPicture::mouseDown (const juce::MouseEvent& e)
{
    const auto& points = face.patch.lfos[(size_t) index].points;
    grabbed = -1;
    auto nearest = 14.0f;
    for (size_t i = 0; i < points.size(); ++i)
        if (const auto far = toScreen (points[i]).getDistanceFrom (e.position); far < nearest)
        {
            nearest = far;
            grabbed = (int) i;
        }

    const auto edit = [this] (auto&& change) { face.onEdit ([&, i = (size_t) index] (SynthPatch& p) { change (p.lfos[i].points); }); };
    if (e.mods.isPopupMenu())
    {
        const auto doomed = std::exchange (grabbed, -1);
        if (doomed > 0 && doomed < (int) points.size() - 1)      // the ends always stay
            edit ([=] (auto& list) { list.erase (list.begin() + doomed); });
    }
    else if (grabbed < 0 && points.size() < LfoShape::maxPoints)
    {
        const auto made = fromScreen (e.position);
        auto place = 1;
        while (place < (int) points.size() - 1 && points[(size_t) place].x <= made.x)
            ++place;
        grabbed = place;
        edit ([=] (auto& list) { list.insert (list.begin() + place, made); });
    }
}

void LfoPicture::mouseDrag (const juce::MouseEvent& e)
{
    if (grabbed < 0)
        return;

    face.onEdit ([&] (SynthPatch& p)
    {
        auto& points = p.lfos[(size_t) index].points;
        const auto i = (size_t) grabbed;
        if (i >= points.size())
            return;
        auto to = fromScreen (e.position);
        to.x = i == 0 ? 0.0f : i == points.size() - 1 ? 1.0f : juce::jlimit (points[i - 1].x, points[i + 1].x, to.x);
        points[i] = to;
    });
}

//==============================================================================
LinkButton::LinkButton (SynthFace& f, int s, const juce::String& t) : face (f), source (s), text (t)
{
    setSource (s, t);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setRepaintsOnMouseActivity (true);
}

void LinkButton::setSource (int s, const juce::String& t)
{
    source = s;
    text = t;
    setTitle ("Link " + face.patch.sourceName (s));
    setTooltip ("Drag onto any knob to make " + face.patch.sourceName (s) + " move it, or click here and then the knob");
    repaint();
}

void LinkButton::paint (juce::Graphics& g)
{
    const auto lit = face.armed == source, over = isMouseOver();
    g.fillAll (lit ? theme::bone : over ? theme::oxblood : theme::ink);
    g.setColour (theme::redText);
    g.drawRect (getLocalBounds(), 2);
    g.setColour (lit ? theme::ink : theme::redText);
    g.setFont (theme::heading (16.0f));
    g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
}

void LinkButton::mouseDown (const juce::MouseEvent&)
{
    wasArmed = face.armed == source;
    dragging = false;
}

void LinkButton::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging && e.getDistanceFromDragStart() < 6)
        return;
    if (! std::exchange (dragging, true))
        face.arm (source);
    onDrag (localPointToGlobal (e.position).toInt());
}

void LinkButton::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (dragging, false))
        onDrop (localPointToGlobal (e.position).toInt());
    else
        face.arm (wasArmed ? -1 : source);
}

} // namespace deadbeat
