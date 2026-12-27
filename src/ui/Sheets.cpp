#include "Sheets.h"
#include "PatternArt.h"
#include "engine/Project.h"

namespace deadbeat
{

Sheet::Sheet (const juce::String& t, juce::Colour b) : title (t), background (b)
{
    setTitle (title);
}

void Sheet::setHeading (const juce::String& text)    { title = text; setTitle (text); repaint(); }
void Sheet::setNote (const juce::String& text)       { note = text; repaint(); }
void Sheet::setMessage (const juce::String& text)    { message = text; repaint(); }

juce::Rectangle<int> Sheet::getContent() const
{
    return getLocalBounds().reduced (20, 14).withTrimmedTop (46);
}

void Sheet::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (theme::rule);
    g.drawRect (getLocalBounds());
    auto top = getLocalBounds().reduced (20, 14).removeFromTop (36);
    g.setColour (theme::red);
    g.fillRect (top.removeFromBottom (3).withTrimmedBottom (1));
    g.setColour (theme::bone);
    g.setFont (theme::typed (16.0f));
    g.drawText (note, top, juce::Justification::centredRight);
    g.setFont (theme::heading (30.0f));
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
    const auto area = getLocalBounds();
    g.setColour (clipHold > 0 ? theme::redText : theme::edge);
    g.drawRect (area.toFloat(), 1.5f);

    const auto inner = area.reduced (3);
    const auto lit = juce::roundToInt ((level + 60.0f) / 60.0f * (float) inner.getHeight());
    g.setColour (theme::red);
    for (int y = 0; y < lit; y += 7)
        g.fillRect (inner.getX(), inner.getBottom() - y - 4, inner.getWidth(), 4);
}

} // namespace deadbeat
