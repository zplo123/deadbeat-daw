#include "EqView.h"

namespace deadbeat
{

EqPlot::EqPlot()
{
    setTitle ("Dynamic EQ curve");
    setOpaque (false);
}

bool EqPlot::isOn (const EffectValues& v, int b)
{
    if (b == low)    return v[dyn::lowCut] > dyn::lowCutOff;
    if (b == high)   return v[dyn::highCut] < dyn::highCutOff;
    if (b == whole)  return v[dyn::wide] > 0.5f;
    return v[(size_t) dyn::band (b, dyn::on)] > 0.5f;
}

void EqPlot::show (const EffectValues& v, int band)
{
    if (std::exchange (chosen, band) == band && values == v)
        return;
    values = v;
    repaint();
}

void EqPlot::show (const SoundScope* scope)
{
    if (scope == nullptr || getWidth() < 10)
        return;
    rate = scope->rate;
    auto next = moves;
    for (size_t b = 0; b < next.size(); ++b)
        next[b] = scope->moved[b].load (std::memory_order_relaxed);
    const auto moving = next != moves;
    moves = next;

    if (std::exchange (seen, scope->position.load()) == scope->position.load())
    {
        // Nothing is playing, so what's there sinks away
        auto left = false;
        for (auto* levels : { &before, &after })
            for (auto& l : *levels)
            {
                left = left || l > -99.0f;
                l = juce::jmax (-100.0f, l - 3.0f);
            }
        if (left || moving)
            repaint();
        return;
    }
    measure (scope->in, *scope, before);
    measure (scope->out, *scope, after);
    repaint();
}

void EqPlot::measure (const std::array<std::atomic<float>, SoundScope::size>& from, const SoundScope& scope, std::vector<float>& levels)
{
    work.assign ((size_t) size * 2, 0.0f);
    scope.read (from, work.data(), size);
    for (int i = 0; i < size; ++i)
        work[(size_t) i] *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
    fft.performFrequencyOnlyForwardTransform (work.data(), true);

    const auto columns = (size_t) (getWidth() / 3 + 1);
    levels.resize (columns, -100.0f);
    const auto toBin = [this] (double hz) { return hz * size / rate; };
    for (size_t c = 0; c < columns; ++c)
    {
        const auto from1 = toBin (toHz ((float) c * 3.0f - 1.5f)), to = toBin (toHz ((float) c * 3.0f + 1.5f));
        auto loudest = 0.0f;
        if (to - from1 < 1.0)
        {
            const auto at = juce::jlimit (0.0, size / 2.0 - 1.0, (from1 + to) * 0.5);
            const auto whole1 = (size_t) at;
            loudest = work[whole1] + (float) (at - (double) whole1) * (work[whole1 + 1] - work[whole1]);
        }
        else
            for (auto bin = (int) from1; bin <= juce::jmin ((int) to, size / 2); ++bin)
                loudest = juce::jmax (loudest, work[(size_t) bin]);

        // Turned up towards the highs, so an ordinary mix looks about level
        const auto db = juce::Decibels::gainToDecibels (loudest * 4.0f / (float) size, -100.0f) + 4.5f * (float) std::log2 (toHz ((float) c * 3.0f) / 1000.0);
        levels[c] = juce::jmax (db, levels[c] - 1.6f);
    }
}

juce::Path EqPlot::trace (const std::vector<float>& levels) const
{
    juce::Path p;
    p.startNewSubPath (0.0f, (float) getHeight());
    for (size_t c = 0; c < levels.size(); ++c)
        p.lineTo ((float) c * 3.0f, juce::jmap (juce::jlimit (-84.0f, 0.0f, levels[c]), -84.0f, 0.0f, (float) getHeight(), 0.0f));
    p.lineTo ((float) getWidth(), (float) getHeight());
    p.closeSubPath();
    return p;
}

juce::Point<float> EqPlot::getPoint (int b) const
{
    const auto isCut = b == low || b == high;
    const auto hz = b == low ? values[dyn::lowCut] : b == high ? values[dyn::highCut] : values[(size_t) dyn::band (b, dyn::freq)];
    const auto db = isCut ? 0.0f : values[(size_t) dyn::band (b, dyn::gain)];
    return { juce::jlimit (11.0f, juce::jmax (11.0f, (float) getWidth() - 11.0f), toX (hz)), toY (db) };
}

int EqPlot::findBand (juce::Point<float> at) const
{
    auto found = -1;
    auto best = 18.0f;
    for (int b = 0; b < whole; ++b)
        if (isOn (values, b))
            if (const auto far = getPoint (b).getDistanceFrom (at) - (b == chosen ? 6.0f : 0.0f); far < best)
            {
                best = far;
                found = b;
            }
    return found;
}

void EqPlot::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    theme::drawWell (g, area);

    g.setFont (theme::typed (12.0f));
    for (const auto& [hz, name] : { std::pair (50.0, "50"), { 100.0, "100" }, { 200.0, "200" }, { 500.0, "500" }, { 1000.0, "1k" }, { 2000.0, "2k" }, { 5000.0, "5k" }, { 10000.0, "10k" } })
    {
        const auto x = toX (hz);
        g.setColour (theme::dim);
        g.fillRect (x, 0.0f, 1.0f, area.getHeight());
        g.setColour (theme::mid);
        g.drawText (name, (int) x + 3, getHeight() - 16, 40, 14, juce::Justification::centredLeft);
    }
    for (const auto db : { -18, -12, -6, 0, 6, 12, 18 })
    {
        g.setColour (db == 0 ? theme::low : theme::dim);
        g.fillRect (0.0f, toY (db), area.getWidth(), 1.0f);
        if (db % 12 == 0 && db != 0)
        {
            g.setColour (theme::mid);
            g.drawText ((db > 0 ? "+" : "") + juce::String (db), getWidth() - 36, (int) toY (db) - 15, 32, 14, juce::Justification::centredRight);
        }
    }

    // The sound: a line for what goes in, and filled for what comes out
    g.setColour (theme::ink.withAlpha (0.16f));
    g.fillPath (trace (after));
    g.setColour (theme::ink.withAlpha (0.38f));
    g.strokePath (trace (before), juce::PathStrokeType (1.0f));

    const auto draw = [&] (auto&& at)
    {
        juce::Path p;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            const auto y = juce::jlimit (-4.0f, area.getHeight() + 4.0f, toY (at (toHz ((float) x))));
            x == 0 ? p.startNewSubPath (0.0f, y) : p.lineTo ((float) x, y);
        }
        return p;
    };
    const auto fillUnder = [&] (juce::Path p, juce::Colour c)
    {
        p.lineTo (area.getRight(), toY (0.0));
        p.lineTo (0.0f, toY (0.0));
        p.closeSubPath();
        g.setColour (c);
        g.fillPath (p);
    };
    if (chosen < dyn::numBands && isOn (values, chosen))
        fillUnder (draw ([&] (double hz) { return dyn::getBand (values, chosen, hz, rate, moves[(size_t) chosen]); }), theme::accent.withAlpha (0.35f));

    // Where it's set, and where the sound has moved it to
    const auto moved = std::any_of (moves.begin(), moves.end(), [] (float m) { return std::abs (m) > 0.05f; });
    if (moved)
    {
        g.setColour (theme::mid);
        g.strokePath (draw ([&] (double hz) { return dyn::getCurve (values, hz, rate); }), juce::PathStrokeType (1.2f));
    }
    g.setColour (theme::accent.interpolatedWith (theme::ink, 0.25f));
    g.strokePath (draw ([&] (double hz) { return dyn::getCurve (values, hz, rate, moves); }), juce::PathStrokeType (2.6f, juce::PathStrokeType::curved));

    for (int b = 0; b < whole; ++b)
    {
        if (! isOn (values, b))
            continue;
        const auto at = getPoint (b);
        if (b < dyn::numBands && std::abs (moves[(size_t) b]) > 0.05f)
        {
            const auto y = toY (values[(size_t) dyn::band (b, dyn::gain)] + moves[(size_t) b]);
            g.setColour (theme::ink);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (at.x - 1.5f, juce::jmin (y, at.y), at.x + 1.5f, juce::jmax (y, at.y)));
        }
        const auto spot = juce::Rectangle<float> (22.0f, 22.0f).withCentre (at);
        g.setColour (b == chosen ? theme::accent : theme::screen);
        g.fillEllipse (spot);
        g.setColour (b == chosen || b == over ? theme::ink : theme::mid);
        g.drawEllipse (spot.reduced (0.75f), 1.5f);
        g.setColour (b == chosen ? theme::onAccent : theme::ink);
        g.setFont (theme::heading (14.0f));
        g.drawText (b == low ? "L" : b == high ? "H" : juce::String (b + 1), spot, juce::Justification::centred);
    }

    if (hover.has_value() && over < 0 && grabbed < 0)
    {
        const EffectParam hz { "", "", 20, 20000, 20, 632, EffectParam::Unit::hz };
        const auto text = hz.format ((float) toHz (hover->x));
        g.setColour (theme::low);
        g.fillRect (hover->x, 0.0f, 1.0f, area.getHeight());
        g.setColour (theme::ink);
        g.setFont (theme::typed (13.0f));
        g.drawText (text, juce::Rectangle<float> (70.0f, 16.0f).withPosition (juce::jmin (hover->x + 6.0f, area.getRight() - 74.0f), 4.0f), juce::Justification::centredLeft);
    }
    theme::frameWell (g, area);
}

void EqPlot::change (std::vector<std::pair<int, float>> list)
{
    for (auto& [p, v] : list)
    {
        const auto& info = EffectInfo::get (EffectType::dynamicEq).params[(size_t) p];
        v = juce::jlimit (info.low, info.high, v);
    }
    onChange (std::move (list));
}

void EqPlot::mouseDown (const juce::MouseEvent& e)
{
    grabbed = findBand (e.position);
    if (grabbed < 0)
        return;
    offset = getPoint (grabbed) - e.position;
    onChoose (grabbed);
}

void EqPlot::mouseDrag (const juce::MouseEvent& e)
{
    if (grabbed < 0 || ! e.mouseWasDraggedSinceMouseDown())
        return;
    const auto at = e.position + offset;
    const auto hz = (float) toHz (at.x), db = (0.5f - at.y / (float) getHeight()) * 2.0f * range;
    if (grabbed == low)
        change ({ { dyn::lowCut, juce::jmax (dyn::lowCutOff + 1.0f, hz) } });           // dragging can't switch it off by accident
    else if (grabbed == high)
        change ({ { dyn::highCut, juce::jmin (dyn::highCutOff - 1.0f, hz) } });
    else
        change ({ { dyn::band (grabbed, dyn::freq), hz }, { dyn::band (grabbed, dyn::gain), std::abs (db) < 0.3f ? 0.0f : db } });
}

void EqPlot::mouseMove (const juce::MouseEvent& e)
{
    hover = e.position;
    over = findBand (e.position);
    setMouseCursor (over >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void EqPlot::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const auto b = findBand (e.position); b >= 0)
    {
        grabbed = -1;
        if (b == low)   return change ({ { dyn::lowCut, dyn::lowCutOff } });
        if (b == high)  return change ({ { dyn::highCut, dyn::highCutOff } });
        return change ({ { dyn::band (b, dyn::on), 0.0f } });
    }
    for (int b = 0; b < dyn::numBands; ++b)
        if (! isOn (values, b))
        {
            const auto hz = (float) toHz (e.position.x);
            change ({ { dyn::band (b, dyn::on), 1.0f }, { dyn::band (b, dyn::shape), (float) dyn::bell }, { dyn::band (b, dyn::freq), hz }, { dyn::band (b, dyn::width), 1.0f },
                      { dyn::band (b, dyn::gain), (0.5f - e.position.y / (float) getHeight()) * 2.0f * range }, { dyn::band (b, dyn::moves), 0.0f } });
            return onChoose (b);
        }
}

void EqPlot::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto under = findBand (e.position), b = under >= 0 ? under : chosen;
    if (b == low || b == high)
    {
        const auto p = b == low ? dyn::lowSlope : dyn::highSlope;
        return change ({ { p, std::round (values[(size_t) p]) + (wheel.deltaY > 0.0f ? 1.0f : -1.0f) } });
    }
    if (b < dyn::numBands && isOn (values, b))
        change ({ { dyn::band (b, dyn::width), values[(size_t) dyn::band (b, dyn::width)] * std::exp2 (wheel.deltaY * 1.5f) } });
}

//==============================================================================
EqView::EqView()
{
    const auto& params = EffectInfo::get (EffectType::dynamicEq).params;
    addAndMakeVisible (plot);
    plot.onChange = [this] (std::vector<std::pair<int, float>> list) { onChange (std::move (list)); };
    plot.onChoose = [this] (int b) { choose (b); };

    power.setTitle ("Dynamic EQ on");
    power.setClickingTogglesState (false);
    power.setWantsKeyboardFocus (false);
    power.onClick = [this] { onSwitch(); };
    addAndMakeVisible (power);

    setUpButton (*this, linear, "Keeps everything perfectly in time, but later. Leave it off on a track you're recording", [this] { flip (dyn::linear); });
    setUpButton (*this, match, {}, [this] { flip (dyn::match); });
    setUpButton (*this, changes, {}, [this] { onChange ({ { dyn::listen, juce::roundToInt (values[dyn::listen]) == dyn::listenToChange ? 0.0f : (float) dyn::listenToChange } }); });
    const auto pick = [this] (juce::TextButton& button, std::function<int()> param)
    {
        setUpButton (*this, button, {}, [this, &button, param]
        {
            juce::PopupMenu menu;
            const auto p = param();
            const auto& choices = EffectInfo::get (EffectType::dynamicEq).params[(size_t) p].choices;
            for (int i = 0; i < choices.size(); ++i)
                menu.addItem (choices[i], true, juce::roundToInt (values[(size_t) p]) == i, [this, p, i] { onChange ({ { p, (float) i } }); });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button));
        });
    };
    pick (channels, [] { return (int) dyn::channels; });
    pick (shape, [this] { return chosen == EqPlot::low ? (int) dyn::lowSlope : chosen == EqPlot::high ? (int) dyn::highSlope : dyn::band (chosen, dyn::shape); });
    channels.setTitle ("Works on");
    shape.setTitle ("Band shape");

    for (int i = 0; i < (int) tabs.size(); ++i)
    {
        // Along the row in the order they are on the curve
        auto& tab = tabs[(size_t) i];
        tab.setButtonText (i == EqPlot::low ? "Low cut" : i == EqPlot::high ? "High cut" : i == EqPlot::whole ? "Whole" : juce::String (i + 1));
        setUpButton (*this, tab, {}, [this, i] { choose (i); });
        tab.setTitle (i < dyn::numBands ? "Band " + juce::String (i + 1) : tab.getButtonText());
        theme::setKind ({ &tab }, theme::Key::name);
    }
    setUpButton (*this, bandOn, {}, [this]
    {
        const auto isNow = EqPlot::isOn (values, chosen);
        if (chosen == EqPlot::low)
            return onChange ({ { dyn::lowCut, isNow ? dyn::lowCutOff : 40.0f } });
        if (chosen == EqPlot::high)
            return onChange ({ { dyn::highCut, isNow ? dyn::highCutOff : 14000.0f } });
        flip (chosen == EqPlot::whole ? (int) dyn::wide : dyn::band (chosen, dyn::on));
    });
    setUpButton (*this, solo, {}, [this] { onChange ({ { dyn::listen, juce::roundToInt (values[dyn::listen]) == chosen + 1 ? 0.0f : (float) (chosen + 1) } }); });
    setUpButton (*this, moves, {}, [this] { flip (dyn::band (chosen, dyn::moves)); });
    setUpButton (*this, when, {}, [this] { flip (dyn::band (chosen, dyn::when)); });
    when.setTitle ("Moves when");
    theme::setKind ({ &linear, &match, &changes, &bandOn, &solo, &moves }, theme::Key::toggle);
    theme::setKind ({ &channels, &shape, &when }, theme::Key::screen);

    for (const auto& [slider, p] : { std::pair (&output, (int) dyn::output), { &mix, (int) dyn::mix } })
    {
        *slider = std::make_unique<ParamSlider> (params[(size_t) p], params[(size_t) p].initial);
        (*slider)->onValueChange = [this, p, s = slider->get()] { onChange ({ { p, (float) s->getValue() } }); };
        (*slider)->onAutomate = [this, p] { onAutomate (p); };
        addAndMakeVisible (**slider);
    }
}

EqView::~EqView() = default;

void EqView::choose (int b)
{
    chosen = b;
    refresh();
}

void EqView::show (const EffectSettings& e)
{
    if (std::exchange (effect, e.id) != e.id)
        chosen = 1;
    values = e.values;
    power.setToggleState (e.on, juce::dontSendNotification);
    refresh();
}

void EqView::update (const SoundScope* scope)    { plot.show (scope); }

void EqView::refresh()
{
    const auto lit = [] (juce::Button& b, bool on) { b.setToggleState (on, juce::dontSendNotification); };
    lit (linear, isOn (dyn::linear));
    lit (match, isOn (dyn::match));
    lit (changes, juce::roundToInt (values[dyn::listen]) == dyn::listenToChange);
    channels.setButtonText (EffectInfo::get (EffectType::dynamicEq).params[dyn::channels].format (values[dyn::channels]));
    for (int i = 0; i < (int) tabs.size(); ++i)
    {
        lit (tabs[(size_t) i], i == chosen);
        tabs[(size_t) i].setAlpha (EqPlot::isOn (values, i) || i == chosen ? 1.0f : 0.5f);
    }

    const auto isBand = chosen < dyn::numBands, isCut = chosen == EqPlot::low || chosen == EqPlot::high;
    lit (bandOn, EqPlot::isOn (values, chosen));
    solo.setVisible (isBand);
    moves.setVisible (isBand);
    shape.setVisible (isBand || isCut);
    lit (solo, isBand && juce::roundToInt (values[dyn::listen]) == chosen + 1);
    const auto reacts = chosen == EqPlot::whole || (isBand && isOn (dyn::band (chosen, dyn::moves)));
    lit (moves, reacts);
    when.setVisible (isBand && reacts);
    if (isBand)
        when.setButtonText (isOn (dyn::band (chosen, dyn::when)) ? "Below" : "Above");
    if (shape.isVisible())
    {
        const auto p = (size_t) (chosen == EqPlot::low ? (int) dyn::lowSlope : chosen == EqPlot::high ? (int) dyn::highSlope : dyn::band (chosen, dyn::shape));
        shape.setButtonText (EffectInfo::get (EffectType::dynamicEq).params[p].format (values[p]) + (isCut ? "/oct" : ""));
    }

    if (const auto wanted = chosen * 2 + (reacts ? 1 : 0); std::exchange (built, wanted) != wanted)
        build();
    for (auto& k : knobs)
        k.slider->setValue (values[(size_t) k.param], juce::dontSendNotification);
    output->setValue (values[dyn::output], juce::dontSendNotification);
    mix->setValue (values[dyn::mix], juce::dontSendNotification);
    plot.show (values, chosen);
}

void EqView::build()
{
    knobs.clear();
    std::vector<std::pair<int, const char*>> wanted;
    if (chosen == EqPlot::low)
        wanted = { { dyn::lowCut, "Freq" } };
    else if (chosen == EqPlot::high)
        wanted = { { dyn::highCut, "Freq" } };
    else if (chosen == EqPlot::whole)
        wanted = { { dyn::wideThreshold, "Threshold" }, { dyn::wideRatio, "Ratio" }, { dyn::wideAttack, "Attack" }, { dyn::wideRelease, "Release" } };
    else
    {
        const auto at = [b = chosen] (int p) { return dyn::band (b, p); };
        wanted = { { at (dyn::freq), "Freq" }, { at (dyn::gain), "Gain" }, { at (dyn::width), "Width" } };
        if (isOn (at (dyn::moves)))
            wanted.insert (wanted.end(), { { at (dyn::threshold), "Threshold" }, { at (dyn::ratio), "Ratio" }, { at (dyn::attack), "Attack" }, { at (dyn::release), "Release" } });
    }
    for (const auto& [p, name] : wanted)
    {
        const auto& info = EffectInfo::get (EffectType::dynamicEq).params[(size_t) p];
        auto slider = std::make_unique<ParamSlider> (info, values[(size_t) p]);
        slider->name = name;
        slider->isKnob = true;
        slider->onValueChange = [this, param = p, s = slider.get()] { onChange ({ { param, (float) s->getValue() } }); };
        slider->onAutomate = [this, param = p] { onAutomate (param); };
        addAndMakeVisible (*slider);
        knobs.push_back ({ p, std::move (slider) });
    }
    resized();
}

void EqView::resized()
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
    placeButton (top, linear);
    placeButton (top, match);
    placeButton (top, changes);
    place (top, channels, 84);
    place (top, power, 28, true);
    place (top, *mix, 130, true);
    top.removeFromRight (8);
    place (top, *output, 130, true);
    area.removeFromTop (8);

    auto bottom = area.removeFromBottom (96);
    area.removeFromBottom (8);
    auto row = area.removeFromBottom (28);
    area.removeFromBottom (8);
    plot.setBounds (area);

    place (row, tabs[EqPlot::low], 74);
    for (int b = 0; b < dyn::numBands; ++b)
        place (row, tabs[(size_t) b], 40);
    place (row, tabs[EqPlot::high], 78);
    row.removeFromLeft (8);
    place (row, tabs[EqPlot::whole], 66);

    // What's switched on the left, and its knobs beside that. The ones for reacting to the sound come after their switch.
    auto side = bottom.removeFromLeft (196).withTrimmedTop (14);
    row = side.removeFromTop (30);
    place (row, bandOn, 54);
    place (row, solo, 62);
    side.removeFromTop (8);
    row = side.removeFromTop (30);
    place (row, shape, 122);
    const auto knobWidth = 84;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        if (i == 3 && knobs.size() > 4)
        {
            auto column = bottom.removeFromLeft (112).withTrimmedTop (14).withTrimmedLeft (8);
            moves.setBounds (column.removeFromTop (30));
            column.removeFromTop (8);
            when.setBounds (column.removeFromTop (30));
            bottom.removeFromLeft (8);
        }
        knobs[i].slider->setBounds (bottom.removeFromLeft (knobWidth).reduced (3, 0));
    }
    if (knobs.size() == 3)
        moves.setBounds (bottom.removeFromLeft (112).withTrimmedTop (14).withTrimmedLeft (8).removeFromTop (30));
}

} // namespace deadbeat
