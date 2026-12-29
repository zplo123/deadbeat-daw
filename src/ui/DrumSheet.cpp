#include "DrumSheet.h"
#include "engine/Project.h"

namespace deadbeat
{

class DrumSheet::Step final : public juce::Button
{
public:
    Step (DrumSheet& s, int p, int i) : Button (juce::String (Project::padNames[(size_t) p]) + " step " + juce::String (i + 1)), pad (p), index (i), sheet (s)
    {
        setWantsKeyboardFocus (false);
        setTriggeredOnMouseDown (true);
        setClickingTogglesState (false);
        setToggleable (true);

        // The first step touched decides whether a drag draws or erases
        setTitle (getName());
        setTooltip ("Click for a hit, or drag to draw a few. Right-click for a roll of 2, 3 or 4 fast hits");
        onClick = [this]
        {
            sheet.brush = times == 0;
            sheet.onHit (pad, sheet.bar * sheet.rows[(size_t) pad].steps + index, sheet.brush ? 1 : 0);
        };
    }

    void show (int newTimes)
    {
        setToggleState (newTimes > 0, juce::dontSendNotification);
        if (std::exchange (times, newTimes) != newTimes)
            repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu())
            return Button::mouseDown (e);
        sheet.onHit (pad, sheet.bar * sheet.rows[(size_t) pad].steps + index, times == 0 || times == DrumRow::maxRoll ? (times == 0 ? 2 : 1) : times + 1);
    }

    void mouseUp (const juce::MouseEvent& e) override      { if (! e.mods.isPopupMenu()) Button::mouseUp (e); }
    void mouseDrag (const juce::MouseEvent& e) override    { if (! e.mods.isPopupMenu()) sheet.paintSteps (e); }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto on = times > 0, lit = sheet.playing[(size_t) pad] == index;
        const auto area = getLocalBounds();
        const auto perBeat = sheet.rows[(size_t) pad].steps / 4;
        if (theme::isMachine())
        {
            const auto light = (index / perBeat) % 2 == 1;
            auto colour = on ? theme::accent : light ? theme::ink.interpolatedWith (theme::back, 0.12f) : theme::mix (0.25f);
            if (over)
                colour = colour.interpolatedWith (juce::Colours::white, 0.15f);
            theme::drawRaised (g, area.toFloat(), colour);
            if (lit)
            {
                const auto ring = area.toFloat().withTrimmedBottom (3.0f).reduced (2.5f);
                g.setColour (on ? theme::onAccent : light ? theme::accent : theme::ink);
                g.drawRoundedRectangle (ring, theme::round (ring, 3.5f), 2.5f);
            }
            return paintRoll (g);
        }
        auto colour = on ? theme::accent : theme::mix ((index / perBeat) % 2 == 1 ? 0.31f : 0.17f);
        if (over)
            colour = colour.interpolatedWith (juce::Colours::white, 0.12f);
        theme::drawFace (g, area.toFloat(), colour);
        if (lit)
        {
            const auto ring = area.toFloat().withTrimmedBottom (3.0f).reduced (2.0f);
            g.setColour (on ? theme::onAccent : theme::ink);
            g.drawRoundedRectangle (ring, theme::round (ring, 4.0f), 2.0f);
        }

        paintRoll (g);
    }

    void paintRoll (juce::Graphics& g) const
    {
        if (times > 1)       // as that many bars
        {
            const auto inside = getLocalBounds().toFloat().reduced (4.0f, 5.0f);
            const auto each = inside.getWidth() / (float) times;
            g.setColour (theme::onAccent);
            for (int i = 0; i < times; ++i)
                g.fillRoundedRectangle (inside.getX() + ((float) i + 0.5f) * each - juce::jmin (2.0f, each * 0.3f), inside.getY(), juce::jmin (4.0f, each * 0.6f), inside.getHeight(), 1.5f);
        }
    }

    const int pad, index;

private:
    DrumSheet& sheet;
    int times = 0;
};

class DrumSheet::Name final : public juce::Button
{
public:
    Name (DrumSheet& s, int p) : Button (Project::padNames[(size_t) p]), pad (p), sheet (s)
    {
        setWantsKeyboardFocus (false);
        setTitle (getName());
        setTooltip ("Click to hear it and choose another sound for it");
        onClick = [this] { sheet.onChooseSound (pad); };
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto isSelected = sheet.selected == pad;
        auto area = getLocalBounds();
        const auto words = theme::drawKey (g, theme::Key::name, area.toFloat(), isSelected, over);
        theme::drawIcon (g, "down", area.removeFromRight (24).toFloat().withSizeKeepingCentre (10.0f, 10.0f), words);

        area = area.withTrimmedLeft (11).reduced (0, 2);
        g.setColour (words);
        g.setFont (theme::heading (18.0f));
        g.drawText (getButtonText(), area.getHeight() >= 36 ? area.removeFromTop (area.getHeight() * 55 / 100) : area.removeFromLeft (74), juce::Justification::centredLeft);
        g.setColour (isSelected ? words : theme::mid);
        g.setFont (theme::typed (12.5f));
        g.drawFittedText (sheet.samples[(size_t) pad], area, juce::Justification::centredLeft, 1, 0.8f);
    }

private:
    const int pad;
    DrumSheet& sheet;
};

// Which bar of a longer beat is on show
class DrumSheet::Bars final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Bars (DrumSheet& s) : sheet (s)
    {
        setTitle ("Bars of this beat");
        setTooltip ("Click a bar to work on it. Right-click one to copy it from the bar on show, or to clear it. The button with the number of bars makes the beat longer");
    }

    void paint (juce::Graphics& g) override
    {
        const auto each = (float) getWidth() / (float) sheet.numBars;
        g.setFont (theme::heading (each >= 40.0f ? 19.0f : 15.0f));
        for (int i = 0; i < sheet.numBars; ++i)
        {
            const auto area = juce::Rectangle<float> ((float) i * each, 0.0f, juce::jmax (1.0f, each - (each >= 40.0f ? 6.0f : 2.0f)), (float) getHeight());
            const auto hasHits = std::any_of (sheet.rows.begin(), sheet.rows.end(), [i] (const DrumRow& r) { for (int s = 0; s < r.steps; ++s) if (r.get (i * r.steps + s) > 0) return true; return false; });
            const auto words = theme::drawKey (g, i == sheet.bar ? theme::Key::name : theme::Key::toggle, area, i == sheet.bar, i == sheet.playingBar, ! hasHits, 4.0f);
            if (theme::isMachine() && each >= 40.0f)             // lit when there's something in it
                theme::drawLamp (g, { area.getX() + 11.0f, area.getCentreY() - 1.0f }, 6.0f, hasHits);
            if (each >= 22.0f || i % 4 == 0)
            {
                g.setColour (i == sheet.bar || hasHits ? words : theme::mid);
                g.drawText (juce::String (i + 1), area.withWidth (juce::jmax (22.0f, area.getWidth())), each >= 22.0f ? juce::Justification::centred : juce::Justification::centredLeft, false);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto to = juce::jlimit (0, sheet.numBars - 1, e.x * sheet.numBars / juce::jmax (1, getWidth()));
        if (! e.mods.isPopupMenu())
            return sheet.showBar (to);
        juce::PopupMenu menu;
        menu.addItem ("Copy bar " + juce::String (sheet.bar + 1) + " to bar " + juce::String (to + 1), to != sheet.bar, false, [this, from = sheet.bar, to] { sheet.onCopyBar (from, to); });
        menu.addItem ("Clear bar " + juce::String (to + 1), [this, to] { sheet.onCopyBar (-1, to); });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

private:
    DrumSheet& sheet;
};

// How late every second step is
class DrumSheet::Swing final : public KnobSlider
{
public:
    Swing() : KnobSlider (RotaryHorizontalVerticalDrag, NoTextBox)
    {
        setTitle ("Swing");
        setRange (0.0, 100.0, 1.0);
        setDoubleClickReturnValue (true, 0.0);
        setMouseDragSensitivity (220);
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
        textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        constexpr auto turn = juce::MathConstants<float>::pi * 0.78f;
        const auto knob = area.removeFromLeft (area.getHeight()).toFloat();
        theme::drawKnob (g, knob.getCentre(), knob.getHeight() * 0.5f - 1.0f, (float) valueToProportionOfLength (getValue()), 0.0f, -turn, turn);
        area.removeFromLeft (8);
        g.setColour (theme::ink);
        g.setFont (theme::heading (16.0f));
        g.drawText ("Swing", area.removeFromLeft (46), juce::Justification::centredLeft);
        g.setColour (isMouseOverOrDragging() ? theme::ink : theme::mid);
        g.setFont (theme::typed (13.5f));
        g.drawText (getTextFromValue (getValue()), area, juce::Justification::centredLeft);
    }
};

DrumSheet::DrumSheet()
{
    swing = std::make_unique<Swing>();
    swing->onValueChange = [this] { onSwing (juce::roundToInt (swing->getValue())); };
    addAndMakeVisible (*swing);
    addAndMakeVisible (beatsButton);
    setUpButton (*this, beatBefore, {}, [this] { onStepBeat (-1); });
    setUpButton (*this, beatAfter, {}, [this] { onStepBeat (1); });
    setUpButton (*this, randomButton, {}, [this] { onRandomize(); });
    theme::setKind ({ &beatsButton }, theme::Key::screen);
    beatBefore.setTitle ("Previous pattern");
    beatAfter.setTitle ("Next pattern");
    bars = std::make_unique<Bars> (*this);
    addChildComponent (*bars);
    setTitle ("Drum machine");
    playing.fill (-1);
    for (int pad = 0; pad < numPads; ++pad)
    {
        auto& grid = grids[(size_t) pad];
        setUpButton (*this, grid, "Straight steps or triplets, for this drum only", [this, pad] { showGridMenu (pad); });
        theme::setKind ({ &grid }, theme::Key::screen);
        grid.setTitle (juce::String (Project::padNames[(size_t) pad]) + " grid");
        addAndMakeVisible (*names.emplace_back (std::make_unique<Name> (*this, pad)));
        for (int i = 0; i < DrumRow::maxSteps; ++i)
            addChildComponent (*steps.emplace_back (std::make_unique<Step> (*this, pad, i)));
    }

    for (auto* button : { &kitButton, &beatsButton, &clearButton })
        button->setWantsKeyboardFocus (false);
    beatsButton.setTitle ("Drum patterns");
    kitButton.setTooltip ("Fill every drum with sounds from one genre. Pick it again for a new mix");
    clearButton.setTooltip ("Clear every step in this beat");
}

DrumSheet::~DrumSheet() = default;

void DrumSheet::select (int pad)
{
    if (std::exchange (selected, pad) != pad)
        for (auto& name : names)
            name->repaint();
}

void DrumSheet::setSamples (const std::array<juce::String, numPads>& all)
{
    if (std::exchange (samples, all) != all)
        for (auto& name : names)
            name->repaint();
}

void DrumSheet::setBeatName (const juce::String& name)
{
    beatsButton.setButtonText (name.isEmpty() ? "Patterns" : name);
}

void DrumSheet::paint (juce::Graphics& g)
{
    if (numBars == 1)
        return;
    g.setColour (theme::ink);
    g.setFont (theme::heading (19.0f));
    g.drawText ("Bars", barsLabel, juce::Justification::centredLeft);
}

void DrumSheet::setPattern (const Pattern& pattern, int swingNow)
{
    swing->setValue (swingNow, juce::dontSendNotification);
    const auto before = rows;
    rows = pattern.rows;
    auto moved = std::exchange (numBars, pattern.bars) != pattern.bars;
    if (std::exchange (shownPattern, pattern.id) != pattern.id)
        bar = 0;
    bar = juce::jlimit (0, numBars - 1, bar);
    bars->setVisible (numBars > 1);
    bars->repaint();
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto count = rows[i].steps;
        moved = moved || before[i].steps != count || grids[i].getButtonText().isEmpty();
        grids[i].setButtonText (count == 16 ? "1/16" : count == 12 ? "1/8 T" : "1/16 T");
        grids[i].setToggleState (count != 16, juce::dontSendNotification);
    }
    for (auto& step : steps)
    {
        step->setVisible (step->index < rows[(size_t) step->pad].steps);
        step->show (pattern.getHit (step->pad, bar * rows[(size_t) step->pad].steps + step->index));
    }
    if (moved)
    {
        resized();
        repaint();
    }
}

void DrumSheet::showBar (int next)
{
    bar = next;
    for (auto& step : steps)
        step->show (rows[(size_t) step->pad].get (bar * rows[(size_t) step->pad].steps + step->index));
    bars->repaint();
}

void DrumSheet::showGridMenu (int pad)
{
    juce::PopupMenu menu;
    constexpr std::array<const char*, 3> words { "Straight: 16 steps to a bar", "Triplet: 12 steps to a bar", "Fast triplet: 24 steps to a bar" };
    for (size_t i = 0; i < words.size(); ++i)
        menu.addItem (words[i], true, rows[(size_t) pad].steps == DrumRow::grids[i], [this, pad, steps = DrumRow::grids[i]] { onGrid (pad, steps); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (grids[(size_t) pad]));
}

void DrumSheet::setPlayhead (double step)
{
    const auto nowBar = step < 0.0 ? -1 : (int) (step / stepsPerBar + 1.0e-6);
    if (std::exchange (playingBar, nowBar) != nowBar)
        bars->repaint();
    if (nowBar != bar)
        step = -1.0;

    for (int pad = 0; pad < numPads; ++pad)
    {
        const auto count = rows[(size_t) pad].steps;
        auto now = step < 0.0 ? -1 : (int) std::floor (step * count / stepsPerBar + 1.0e-6) % count;
        if (count == 16 && now % 2 == 1 && step - std::floor (step + 1.0e-6) < swing->getValue() * 0.005 - 1.0e-6)
            --now;                                       // the step before is held for longer
        const auto before = std::exchange (playing[(size_t) pad], now);
        if (before != now)
            for (const auto i : { before, now })
                if (i >= 0)
                    steps[(size_t) (pad * DrumRow::maxSteps + i)]->repaint();
    }
}

void DrumSheet::paintSteps (const juce::MouseEvent& e)
{
    const auto position = e.getEventRelativeTo (this).getPosition();

    for (auto& step : steps)
        if (step->isVisible() && step->getBounds().contains (position) && step->getToggleState() != brush)
            onHit (step->pad, bar * rows[(size_t) step->pad].steps + step->index, brush ? 1 : 0);
}

void DrumSheet::resized()
{
    auto area = getLocalBounds().reduced (12, 10);
    auto top = area.removeFromTop (30);
    swing->setBounds (top.removeFromLeft (150));
    top = top.withSizeKeepingCentre (top.getWidth(), 28);
    const auto place = [&] (juce::Component& c, int width) { c.setBounds (top.removeFromLeft (width)); top.removeFromLeft (6); };
    place (beatBefore, 30);
    place (beatsButton, juce::jlimit (90, 220, top.getWidth() - 30 - 92 - 12));
    place (beatAfter, 30);
    top.removeFromLeft (6);
    place (randomButton, 92);
    area.removeFromTop (8);
    if (numBars > 1)
    {
        auto row = area.removeFromTop (32);
        barsLabel = row.removeFromLeft (54);
        bars->setBounds (row.withWidth (juce::jmin (row.getWidth(), numBars * 72)));
        area.removeFromTop (8);
    }
    const auto rowHeight = juce::jmin (68, area.getHeight() / numPads);
    for (int pad = 0; pad < numPads; ++pad)
    {
        auto row = area.removeFromTop (rowHeight).withTrimmedBottom (5);
        names[(size_t) pad]->setBounds (row.removeFromLeft (188));
        row.removeFromLeft (8);
        grids[(size_t) pad].setBounds (row.removeFromLeft (56).withSizeKeepingCentre (56, juce::jmin (32, row.getHeight())));
        row.removeFromLeft (10);

        const auto count = rows[(size_t) pad].steps;
        for (int i = 0; i < count; ++i)
        {
            const auto x = row.getX() + (row.getWidth() + 3) * i / count;
            const auto right = row.getX() + (row.getWidth() + 3) * (i + 1) / count - 3;
            steps[(size_t) (pad * DrumRow::maxSteps + i)]->setBounds (x, row.getY(), right - x, row.getHeight());
        }
    }

}

} // namespace deadbeat
