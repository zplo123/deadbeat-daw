#include "Sheets.h"
#include "PatternArt.h"
#include "engine/Project.h"

namespace deadbeat
{

Sheet::Sheet (const juce::String& t) : title (t)
{
    setTitle (title);
}

void Sheet::setHeading (const juce::String& text)
{
    if (std::exchange (title, text) == text)
        return;
    setTitle (text);
    repaint();
}

void Sheet::setNote (const juce::String& text)
{
    if (std::exchange (note, text) != text)
        repaint();
}

void Sheet::setMessage (const juce::String& text)
{
    if (std::exchange (message, text) != text)
        repaint();
}

juce::Rectangle<int> Sheet::getContent() const
{
    return getLocalBounds().reduced (16, 10).withTrimmedTop (36);
}

void Sheet::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds().toFloat());
    if (theme::isMachine())
        for (const auto x : { 8, getWidth() - 8 })
            for (const auto y : { 8, getHeight() - 8 })
                theme::drawScrew (g, juce::Point<int> (x, y).toFloat());
    auto top = getLocalBounds().reduced (16, 10).removeFromTop (28);
    g.setColour (theme::mid);
    g.setFont (theme::typed (14.0f));
    g.drawText (note, top, juce::Justification::centredRight);
    g.setColour (theme::ink);
    g.setFont (theme::heading (23.0f));
    g.drawText (title, top, juce::Justification::centredLeft);

    if (message.isNotEmpty())
    {
        g.setFont (theme::heading (20.0f));
        g.drawFittedText (message, getContent(), juce::Justification::topLeft, 4, 1.0f);
    }
}

//==============================================================================
void Meter::update (float peak)
{
    const auto old = level;
    const auto oldClip = clipHold;
    level = juce::jmax (juce::Decibels::gainToDecibels (peak, -60.0f), level - 0.8f, -60.0f);
    clipHold = peak >= 1.0f ? 60 : juce::jmax (0, clipHold - 1);

    if (level != old || (clipHold == 0) != (oldClip == 0))
        repaint();
}

void Meter::paint (juce::Graphics& g)
{
    // A ladder of thin bars. The top one stays lit for a while after it's been too loud.
    const auto area = getLocalBounds().toFloat();
    const auto lit = juce::jlimit (0.0f, 1.0f, (level + 60.0f) / 60.0f) * area.getHeight();
    juce::RectangleList<float> on, off;
    for (auto y = area.getBottom() - 3.0f; y >= area.getY(); y -= 5.0f)
        (area.getBottom() - y <= lit || (clipHold > 0 && y < area.getY() + 5.0f) ? on : off).addWithoutMerging ({ area.getX(), y, area.getWidth(), 3.0f });
    g.setColour (theme::dim);
    g.fillRectList (off);
    g.setColour (theme::accent);
    g.fillRectList (on);
}

} // namespace deadbeat
