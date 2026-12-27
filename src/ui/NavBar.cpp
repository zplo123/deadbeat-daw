#include "NavBar.h"
#include "Theme.h"

namespace deadbeat
{

NavBar::NavBar()
{
    constexpr std::array<std::pair<const char*, const char*>, numWindows> all { {
        { "Playlist", "The whole song (F5)" },
        { "Editor", "Every sound, its beat or notes, and how it sounds (F6)" },
        { "Mixer", "Volumes and effects for every sound (F9)" } } };
    for (int i = 0; i < numWindows; ++i)
    {
        const auto& [name, tip] = all[(size_t) i];
        auto* b = windows.add (new juce::TextButton (name));
        setUpButton (*this, *b, tip, [this, i] { onWindow (i); });
        b->setColour (juce::TextButton::buttonOnColourId, theme::bone);
        b->setColour (juce::TextButton::textColourOnId, theme::ink);
        b->setTitle ("Show " + juce::String (name));
    }
    setUpButton (*this, addButton, "Add a drum machine, a synth, or an audio track for your mic", [this] { onAdd(); });
    addButton.setColour (juce::TextButton::buttonColourId, theme::blood);
    setUpButton (*this, metronome, "Click along with the beat", [this] { onMetronome (! metronome.getToggleState()); });
    setUpButton (*this, undo, "Take back the last change (Ctrl+Z)", [this] { onUndo (false); });
    setUpButton (*this, redo, "Put back what you just undid (Ctrl+Y)", [this] { onUndo (true); });
    for (auto* b : { &undo, &redo })
        b->setTitle (b->getButtonText() + " anywhere");
}

void NavBar::setOpen (int window, bool open)         { windows[window]->setToggleState (open, juce::dontSendNotification); }
void NavBar::setMetronome (bool on)                  { metronome.setToggleState (on, juce::dontSendNotification); }

void NavBar::setHistory (bool canUndo, bool canRedo)
{
    undo.setEnabled (canUndo);
    redo.setEnabled (canRedo);
}

void NavBar::resized()
{
    auto area = getLocalBounds();
    const auto fromRight = [&area] (juce::Component& c, int width, int space) { c.setBounds (area.removeFromRight (width)); area.removeFromRight (space); };
    fromRight (redo, 60, 5);
    fromRight (undo, 60, 10);
    fromRight (metronome, 94, 10);
    fromRight (addButton, 80, 14);

    // As wide as their words, with what's left shared out
    auto words = 0;
    for (auto* b : windows)
        words += getButtonWidth (b->getButtonText()) + 6;
    const auto spare = juce::jlimit (0, 60, (area.getWidth() - words) / numWindows);
    for (auto* b : windows)
    {
        b->setBounds (area.removeFromLeft (getButtonWidth (b->getButtonText()) + spare));
        area.removeFromLeft (6);
    }
}

//==============================================================================
HelpLine::HelpLine()
{
    setTitle ("Help");
    setInterceptsMouseClicks (false, false);
}

void HelpLine::setUsual (const juce::String& newText)    { usual = newText; }

void HelpLine::update (juce::Component& window)
{
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    show (under != nullptr && window.isParentOf (under) ? under : nullptr);
}

void HelpLine::show (juce::Component* under)
{
    auto now = usual;
    for (auto* c = under; c != nullptr; c = c->getParentComponent())
    {
        auto* client = dynamic_cast<juce::TooltipClient*> (c);
        const auto tip = client != nullptr ? client->getTooltip() : juce::String();
        auto* slider = dynamic_cast<juce::Slider*> (c);
        if (slider != nullptr && slider->getTitle().isNotEmpty())
        {
            const auto value = slider->getTitle() + ": " + slider->getTextFromValue (slider->getValue());
            now = tip.isEmpty() ? value : value + ".  " + tip;
        }
        else if (tip.isNotEmpty())
            now = tip;
        else
            continue;
        break;
    }

    if (std::exchange (text, now) != now)
        repaint();
}

void HelpLine::paint (juce::Graphics& g)
{
    g.setColour (theme::red);
    g.fillRect (getLocalBounds().removeFromLeft (4).reduced (0, 4));
    g.setColour (theme::bone);
    g.setFont (theme::typed (15.0f));
    g.drawFittedText (text, getLocalBounds().withTrimmedLeft (14), juce::Justification::centredLeft, 1, 0.7f);
}

} // namespace deadbeat
