#include "PatternArt.h"

namespace deadbeat
{

PatternColours getColours (const Pattern& p)
{
    if (p.kind == Pattern::Kind::audio)
        return { juce::Colour (0xff241c1d), theme::bone, theme::faded };
    if (p.kind == Pattern::Kind::automation)
        return { theme::ink, theme::redText, theme::redText };
    return p.kind == Pattern::Kind::drums ? PatternColours { theme::blood, theme::bone, theme::red }
                                          : PatternColours { juce::Colour (0xff310a0f), theme::bone, juce::Colour (0xffa3202a) };
}

juce::Colour getTrackColour (int channel)
{
    if (channel < 0 || channel >= tracks::firstSend)
        return theme::faded;
    const auto t = tracks::isPad (channel) ? tracks::getMachine (channel) : channel;
    const auto place = t < tracks::firstSynth ? (t - tracks::firstDrums) * 3 : t < tracks::firstAudio ? 1 + t - tracks::firstSynth : 3 + t - tracks::firstAudio;
    const std::array<juce::Colour, 7> all { theme::red, juce::Colour (0xffffb3b0), juce::Colour (0xffc2455a), theme::bone, juce::Colour (0xffff7a59), juce::Colour (0xffd98a9c), juce::Colour (0xff9c1f3a) };
    return all[(size_t) place % all.size()];
}

void drawPattern (juce::Graphics& g, juce::Rectangle<float> area, const Pattern& p, int length, juce::Colour ink, int offset, const ClipLook& look)
{
    const auto stepWidth = area.getWidth() / (float) length;
    const auto visible = g.getClipBounds().toFloat();
    const auto steps = p.getSteps();
    g.setColour (ink);

    if (p.kind == Pattern::Kind::audio)
    {
        const auto sound = look.find (p.audio.path);
        if (sound == nullptr)
        {
            g.setFont (theme::typed (13.0f));
            g.drawText (look.isMissing (p.audio.path) ? "File missing" : "Loading...", area.withTrimmedLeft (6.0f), juce::Justification::centredLeft);
            return;
        }

        const auto gain = juce::Decibels::decibelsToGain ((float) p.audio.gainDb);
        const auto middle = area.getCentreY(), half = area.getHeight() * 0.5f;
        const auto slicesPerPixel = p.audio.toSeconds (1.0, look.bpm) / stepWidth / sound->getSeconds() * (double) sound->outline.size();
        const auto first = (p.audio.toSeconds (offset, look.bpm) + p.audio.skip) / sound->getSeconds() * (double) sound->outline.size();
        juce::RectangleList<float> bars;
        for (auto x = juce::jmax (area.getX(), std::floor (visible.getX())); x < juce::jmin (area.getRight(), visible.getRight()); x += 1.0f)
        {
            const auto from = first + (x - area.getX()) * slicesPerPixel;
            const auto last = juce::jmin ((int) sound->outline.size(), juce::jmax ((int) from + 1, (int) (from + slicesPerPixel)));
            juce::Range<float> reach;
            for (int i = (int) from; i < last; ++i)
                reach = reach.getUnionWith (sound->outline[(size_t) i]);
            if (from >= (double) sound->outline.size())
                break;
            const auto top = juce::jmin (1.0f, reach.getEnd() * gain) * half, bottom = juce::jmin (1.0f, -reach.getStart() * gain) * half;
            bars.addWithoutMerging ({ x, middle - top, 1.0f, juce::jmax (1.0f, top + bottom) });
        }
        g.fillRectList (bars);
        return;
    }

    if (p.kind == Pattern::Kind::automation)
    {
        juce::Path line;
        const auto from = juce::jmax (area.getX(), visible.getX() - 3.0f), to = juce::jmin (area.getRight(), visible.getRight() + 3.0f);
        for (auto x = from; x <= to; x += 2.0f)
        {
            const auto step = (double) ((x - area.getX()) / stepWidth) + offset;
            const auto y = area.getBottom() - 1.5f - p.curve.at ((float) (std::fmod (step, steps) / steps)) * (area.getHeight() - 3.0f);
            x == from ? line.startNewSubPath (x, y) : line.lineTo (x, y);
        }
        g.strokePath (line, juce::PathStrokeType (2.0f));
        return;
    }

    int lowest = 127, highest = 0;
    for (const auto& n : p.notes)
    {
        lowest = juce::jmin (lowest, n.pitch);
        highest = juce::jmax (highest, n.pitch);
    }
    const auto range = juce::jmax (12, highest - lowest + 1);
    const auto top = (highest + lowest + range) / 2;
    const auto noteHeight = juce::jlimit (1.5f, 4.0f, area.getHeight() / (float) range);

    for (int start = -(offset % steps); start < length; start += steps)
    {
        const auto x = area.getX() + (float) start * stepWidth;
        if (x > visible.getRight() || x + (float) steps * stepWidth < visible.getX())
            continue;

        if (start > 0 && p.kind == Pattern::Kind::notes)
        {
            const float dashes[] { 3.0f, 3.0f };
            g.drawDashedLine ({ x, area.getY(), x, area.getBottom() }, dashes, 2, 1.0f);
        }

        if (p.kind == Pattern::Kind::drums)
        {
            const auto rowHeight = area.getHeight() / (float) numPads;
            for (int pad = 0; pad < numPads; ++pad)
            {
                const auto& row = p.rows[(size_t) pad];
                const auto each = (float) stepsPerBar / (float) row.steps;
                for (int step = 0; step < (int) row.hits.size() && (float) step * each < (float) (length - start); ++step)
                    if (const auto times = p.getHit (pad, step); times > 0)
                        for (int n = 0; n < times; ++n)
                            g.fillRect (x + ((float) step + (float) n / (float) times) * each * stepWidth, area.getY() + (float) pad * rowHeight,
                                        juce::jmax (1.0f, each * stepWidth * 0.7f / (float) times), juce::jmax (1.5f, rowHeight * 0.7f));
            }
            continue;
        }

        for (const auto& n : p.notes)
        {
            const auto shown = juce::jmin (n.length, length - start - n.start);
            if (shown > 0)
                g.fillRect (x + (float) n.start * stepWidth, area.getY() + (area.getHeight() - noteHeight) * (float) (top - n.pitch) / (float) range,
                            juce::jmax (1.0f, (float) shown * stepWidth - 1.0f), noteHeight);
        }
    }
}

void askForText (juce::Component& over, juce::Rectangle<int> area, const juce::String& text, std::function<void (const juce::String&)> done)
{
    auto* editor = new juce::TextEditor();
    editor->setTitle ("Name");
    editor->setFont (theme::typed (16.0f));
    editor->setInputRestrictions (40);
    editor->setText (text, false);
    editor->setBounds (area);
    over.addAndMakeVisible (editor);
    editor->grabKeyboardFocus();
    editor->selectAll();

    // Hiding it makes it report lost focus too, so it only ever finishes once
    const auto finished = std::make_shared<bool> (false);
    const auto finish = [editor, finished, done, owner = juce::Component::SafePointer<juce::Component> (&over)] (bool keep)
    {
        if (std::exchange (*finished, true))
            return;

        const auto typed = editor->getText().trim();
        editor->setVisible (false);
        juce::MessageManager::callAsync ([doomed = juce::Component::SafePointer<juce::TextEditor> (editor)] { delete doomed.getComponent(); });

        for (auto* c = owner.getComponent(); c != nullptr; c = c->getParentComponent())
            if (c->getWantsKeyboardFocus())
            {
                c->grabKeyboardFocus();
                break;
            }

        if (keep && typed.isNotEmpty())
            juce::MessageManager::callAsync ([done, typed, owner] { if (owner != nullptr) done (typed); });
    };
    editor->onReturnKey = [finish] { finish (true); };
    editor->onFocusLost = [finish] { finish (true); };
    editor->onEscapeKey = [finish] { finish (false); };
}

void setUpButton (juce::Component& parent, juce::TextButton& button, const juce::String& tooltip, std::function<void()> onClick)
{
    button.setWantsKeyboardFocus (false);
    button.setTooltip (tooltip);
    button.onClick = std::move (onClick);
    parent.addAndMakeVisible (button);
}

int getButtonWidth (const juce::String& text)
{
    return juce::GlyphArrangement::getStringWidthInt (theme::heading (18.0f), text) + 22;
}

} // namespace deadbeat
