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
        g.setColour (lit ? theme::bone : on ? theme::red : (index / perBeat) % 2 == 1 ? theme::deep : theme::ink);
        g.fillRect (area);
        g.setColour (on ? theme::red : over ? theme::bone : theme::edge);
        g.drawRect (area.toFloat(), 1.5f);

        if (times > 1)       // a roll, as that many bars
        {
            const auto inside = area.toFloat().reduced (4.0f, 5.0f);
            const auto each = inside.getWidth() / (float) times;
            g.setColour (theme::ink);
            for (int i = 0; i < times; ++i)
                g.fillRect (inside.getX() + ((float) i + 0.5f) * each - juce::jmin (2.0f, each * 0.3f), inside.getY(), juce::jmin (4.0f, each * 0.6f), inside.getHeight());
        }
        else if (on)
        {
            const auto size = (float) juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
            const auto cross = area.toFloat().withSizeKeepingCentre (size, size);
            g.setColour (theme::ink);
            g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 3.0f);
            g.drawLine ({ cross.getTopRight(), cross.getBottomLeft() }, 3.0f);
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
        g.setColour (isSelected ? theme::blood : over ? theme::oxblood : theme::deep);
        g.fillRect (area);
        g.setColour (isSelected || over ? theme::red : theme::edge);
        g.drawRect (area);

        area.reduce (8, 1);
        g.setColour (theme::bone);
        g.setFont (theme::heading (18.0f));
        g.drawText (getButtonText(), area.getHeight() >= 36 ? area.removeFromTop (area.getHeight() * 55 / 100) : area.removeFromLeft (74), juce::Justification::centredLeft);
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
        g.setFont (theme::heading (15.0f));
        for (int i = 0; i < sheet.numBars; ++i)
        {
            const auto area = juce::Rectangle<float> ((float) i * each, 0.0f, juce::jmax (1.0f, each - 2.0f), (float) getHeight());
            const auto hasHits = std::any_of (sheet.rows.begin(), sheet.rows.end(), [i] (const DrumRow& r) { for (int s = 0; s < r.steps; ++s) if (r.get (i * r.steps + s) > 0) return true; return false; });
            g.setColour (i == sheet.bar ? theme::bone : hasHits ? theme::blood : theme::deep);
            g.fillRect (area);
            g.setColour (i == sheet.playingBar ? theme::redText : theme::edge);
            g.drawRect (area, i == sheet.playingBar ? 2.0f : 1.0f);
            if (each >= 22.0f || i % 4 == 0)
            {
                g.setColour (i == sheet.bar ? theme::ink : theme::bone);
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

DrumSheet::DrumSheet()
{
    bars = std::make_unique<Bars> (*this);
    addChildComponent (*bars);
    setTitle ("Drum machine");
    playing.fill (-1);
    for (int pad = 0; pad < numPads; ++pad)
    {
        auto& grid = grids[(size_t) pad];
        setUpButton (*this, grid, "Straight steps or triplets, for this drum only", [this, pad] { showGridMenu (pad); });
        grid.setTitle (juce::String (Project::padNames[(size_t) pad]) + " grid");
        addAndMakeVisible (*names.emplace_back (std::make_unique<Name> (*this, pad)));
        for (int i = 0; i < DrumRow::maxSteps; ++i)
            addChildComponent (*steps.emplace_back (std::make_unique<Step> (*this, pad, i)));
    }

    for (auto* button : { &kitButton, &clearButton })
        button->setWantsKeyboardFocus (false);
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

void DrumSheet::setPattern (const Pattern& pattern)
{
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
        grids[i].setButtonText (count == 16 ? "Straight" : count == 12 ? "Triplet" : "Fast trip.");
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
        const auto now = step < 0.0 ? -1 : (int) std::floor (step * count / stepsPerBar + 1.0e-6) % count;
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
    if (numBars > 1)
    {
        bars->setBounds (area.removeFromTop (22).withTrimmedLeft (286));
        area.removeFromTop (5);
    }
    const auto rowHeight = juce::jmin (68, area.getHeight() / numPads);
    for (int pad = 0; pad < numPads; ++pad)
    {
        auto row = area.removeFromTop (rowHeight).withTrimmedBottom (5);
        names[(size_t) pad]->setBounds (row.removeFromLeft (188));
        row.removeFromLeft (8);
        grids[(size_t) pad].setBounds (row.removeFromLeft (80).withSizeKeepingCentre (80, juce::jmin (32, row.getHeight())));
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
