#include "EffectView.h"

namespace deadbeat
{

namespace
{
    juce::Path makeLine (const std::vector<float>& heights, juce::Rectangle<float> area, float low, float high)
    {
        juce::Path path;
        for (size_t i = 0; i < heights.size(); ++i)
        {
            const auto x = area.getX() + area.getWidth() * (float) i / (float) juce::jmax ((size_t) 1, heights.size() - 1);
            const auto y = juce::jlimit (area.getY() - 3.0f, area.getBottom() + 3.0f, juce::jmap (heights[i], low, high, area.getBottom(), area.getY()));
            i == 0 ? path.startNewSubPath (x, y) : path.lineTo (x, y);
        }
        return path;
    }

    void fillTo (juce::Graphics& g, juce::Path path, juce::Rectangle<float> area, float level, juce::Colour colour)
    {
        path.lineTo (area.getRight(), level);
        path.lineTo (area.getX(), level);
        path.closeSubPath();
        g.setColour (colour);
        g.fillPath (path);
    }

}

EffectView::EffectView()     { setTitle ("Effect picture"); }

EffectView::~EffectView()
{
    stop = true;
    worker.removeAllJobs (true, 10000);
    cancelPendingUpdate();
}

void EffectView::show (const EffectSettings& e, double bpm, int songKey)
{
    if (! (rack == e.rack))
    {
        rack = e.rack;
        repaint();
    }
    const Wanted wanted { e.type, e.values, bpm, songKey };
    if (now == wanted)
        return;
    if (now.type != wanted.type)
        repaint();
    now = wanted;
    waiting = true;
    start();
}

// One at a time, and always the newest settings next, so dragging a knob shows as many as there's time for
void EffectView::start()
{
    if (measuring || ! waiting)
        return;
    waiting = false;
    measuring = true;
    worker.addJob ([this, wanted = now]
    {
        auto made = EffectPicture::measure (wanted.type, wanted.values, wanted.bpm, wanted.key, [this] { return stop.load(); });
        {
            const juce::ScopedLock sl (result.lock);
            result.picture = std::move (made);
            result.of = wanted;
        }
        triggerAsyncUpdate();
    });
}

void EffectView::handleAsyncUpdate()
{
    measuring = false;
    {
        const juce::ScopedLock sl (result.lock);
        picture = std::move (result.picture);
        shown = result.of.type;
    }
    repaint();
    start();
}

void EffectView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    if (now.type == EffectType::shaper)
        return paintShaper (g, area);
    if (shown != now.type || picture.panels.empty())
        return theme::drawWell (g, area);

    constexpr float gap = 8.0f;
    const auto count = (float) picture.panels.size();
    auto rest = area;
    const auto each = (area.getWidth() - gap * (count - 1.0f)) / count;
    for (const auto& panel : picture.panels)
    {
        paintPanel (g, rest.removeFromLeft (each), panel);
        rest.removeFromLeft (gap);
    }
}

void EffectView::paintPanel (juce::Graphics& g, juce::Rectangle<float> area, const EffectPicture::Panel& p) const
{
    using Kind = EffectPicture::Panel::Kind;
    theme::drawWell (g, area);
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.toNearestInt());
        const auto inside = area.reduced (0.0f, 6.0f);
        const auto toY = [&] (float v) { return juce::jmap (v, p.low, p.high, inside.getBottom(), inside.getY()); };
        const auto grid = [&] (float y) { g.setColour (theme::low); g.fillRect (area.getX(), y, area.getWidth(), 1.0f); };
        const auto words = [&] (const juce::String& text, juce::Rectangle<float> at, juce::Justification how)
        {
            g.setColour (theme::mid);
            g.setFont (theme::typed (11.0f));
            g.drawText (text, at, how, false);
        };
        const auto stroke = [&] (const std::vector<float>& line, juce::Colour colour, float thick)
        {
            g.setColour (colour);
            g.strokePath (makeLine (line, inside, p.low, p.high), juce::PathStrokeType (thick, juce::PathStrokeType::curved));
        };

        if (p.kind == Kind::response)
            for (const auto& [hz, name] : { std::pair (100.0, "100"), { 1000.0, "1k" }, { 10000.0, "10k" } })
            {
                const auto x = area.getX() + area.getWidth() * (float) (std::log (hz / 20.0) / std::log (1000.0));
                g.setColour (theme::low);
                g.fillRect (x, area.getY(), 1.0f, area.getHeight());
                words (name, { x + 3.0f, area.getBottom() - 15.0f, 40.0f, 13.0f }, juce::Justification::centredLeft);
            }

        switch (p.kind)
        {
            case Kind::response:
                grid (toY (0.0f));
                if (p.lines.size() > 1)                    // everywhere it moves to
                {
                    auto band = makeLine (p.lines[0], inside, p.low, p.high);
                    const auto other = p.lines[1];
                    for (auto i = other.size(); i-- > 0;)
                        band.lineTo (area.getX() + area.getWidth() * (float) i / (float) (other.size() - 1), juce::jlimit (inside.getY() - 3.0f, inside.getBottom() + 3.0f, toY (other[i])));
                    band.closeSubPath();
                    g.setColour (theme::accent.withAlpha (0.22f));
                    g.fillPath (band);
                    stroke (other, theme::accent.withAlpha (0.5f), 1.2f);
                }
                else
                    fillTo (g, makeLine (p.lines[0], inside, p.low, p.high), area, toY (0.0f), theme::accent.withAlpha (0.18f));
                stroke (p.lines[0], theme::accent, 2.2f);
                break;

            case Kind::wave:
                grid (toY (0.0f));
                stroke (p.lines[0], theme::mid, 1.2f);
                stroke (p.lines[1], theme::accent, 2.0f);
                break;

            case Kind::levels:
            {
                const std::array<juce::Colour, 3> colours { theme::accent, theme::ink, theme::mid };
                for (const auto db : { -40.0f, -20.0f })
                    grid (toY (db));
                g.setColour (theme::low);
                g.drawLine (area.getX(), inside.getBottom(), area.getRight(), inside.getY(), 1.0f);      // no change
                for (size_t i = 0; i < p.lines.size(); ++i)
                {
                    stroke (p.lines[i], colours[i % 3], 2.0f);
                    if (p.lines.size() == 3)
                    {
                        g.setColour (colours[i]);
                        g.setFont (theme::typed (11.0f));
                        g.drawText (juce::StringArray { "Low", "Mid", "High" }[(int) i], area.reduced (6.0f, 3.0f).withTrimmedLeft ((float) i * 32.0f), juce::Justification::topLeft, false);
                    }
                }
                break;
            }

            case Kind::hits:
                fillTo (g, makeLine (p.lines[0], inside, 0.0f, 1.0f), inside, inside.getBottom(), theme::mid.withAlpha (0.35f));
                fillTo (g, makeLine (p.lines[1], inside, 0.0f, 1.0f), inside, inside.getBottom(), theme::accent.withAlpha (0.35f));
                stroke (p.lines[1], theme::accent, 1.8f);
                break;

            case Kind::echoes:
            {
                const auto middle = area.getCentreY(), half = inside.getHeight() * 0.5f;
                const auto each = area.getWidth() / (float) p.lines[0].size();
                for (int side = 0; side < 2; ++side)
                {
                    juce::RectangleList<float> bars;
                    for (size_t i = 0; i < p.lines[(size_t) side].size(); ++i)
                        if (const auto h = p.lines[(size_t) side][i] * half; h > 0.0f)
                            bars.addWithoutMerging ({ area.getX() + (float) i * each, side == 0 ? middle - h : middle, juce::jmax (1.0f, each - 0.6f), h });
                    g.setColour (side == 0 ? theme::accent : theme::accent.withAlpha (0.6f));
                    g.fillRectList (bars);
                }
                words ("L", area.reduced (5.0f, 2.0f), juce::Justification::topLeft);
                words ("R", area.reduced (5.0f, 2.0f), juce::Justification::bottomLeft);
                break;
            }

            case Kind::drift:
                grid (toY (0.0f));
                stroke (p.lines[0], theme::accent, 1.8f);
                words ("Pitch", area.reduced (6.0f, 3.0f), juce::Justification::topLeft);
                break;
        }
        words (p.span, area.reduced (6.0f, 3.0f), juce::Justification::topRight);
    }
    theme::frameWell (g, area);
}

// Its own curves, one for each part that's on
void EffectView::paintShaper (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto& units = rack.get().units;
    if (units.empty())
        return theme::drawWell (g, area);
    constexpr float gap = 8.0f;
    const auto each = (area.getWidth() - gap * (float) (units.size() - 1)) / (float) units.size();
    for (const auto& unit : units)
    {
        const auto box = area.removeFromLeft (each);
        area.removeFromLeft (gap);
        theme::drawWell (g, box);
        const auto inside = box.reduced (1.0f, 8.0f);
        std::vector<float> line (160);
        size_t near = 0;
        for (size_t i = 0; i < line.size(); ++i)
            line[i] = (float) unit.bands[ShaperUnit::middle].waves[0].at ((double) i / (double) (line.size() - 1), near);
        const auto path = makeLine (line, inside, 0.0f, 1.0f);
        fillTo (g, path, inside, box.getBottom(), theme::accent.withAlpha (unit.on ? 0.2f : 0.06f));
        g.setColour (unit.on ? theme::accent : theme::low);
        g.strokePath (path, juce::PathStrokeType (2.0f));
        g.setColour (unit.on ? theme::ink : theme::mid);
        g.setFont (theme::typed (11.5f));
        g.drawFittedText (ShaperInfo::get (unit.kind).name, box.reduced (6.0f, 4.0f).toNearestInt(), juce::Justification::topLeft, 1, 0.6f);
        theme::frameWell (g, box);
    }
}

void EffectView::mouseMove (const juce::MouseEvent&)
{
    setMouseCursor (canDrag() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void EffectView::mouseDown (const juce::MouseEvent&)    { atStart = now.values; }

void EffectView::mouseDrag (const juce::MouseEvent& e)
{
    if (! canDrag())
        return;
    // Across moves its frequency, and up and down its resonance or its tilt
    const auto isTilt = now.type == EffectType::tilt;
    constexpr int frequency = 1;
    const auto height = isTilt ? 0 : 2;
    const auto& params = EffectInfo::get (now.type).params;
    const auto set = [&] (int p, float v) { onChange (p, juce::jlimit (params[(size_t) p].low, params[(size_t) p].high, v)); };
    const auto across = (float) e.getDistanceFromDragStartX() / (float) juce::jmax (1, getWidth()), up = -(float) e.getDistanceFromDragStartY() / (float) juce::jmax (1, getHeight());
    const auto was = atStart;
    set (frequency, was[(size_t) frequency] * std::pow (1000.0f, across));
    set (height, was[(size_t) height] + up * (isTilt ? 24.0f : 100.0f));
}

} // namespace deadbeat
