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
        b->setTitle ("Show " + juce::String (name));
        theme::setKind ({ b }, theme::Key::toggle);
    }
    setUpButton (*this, addButton, "Add a drum machine, a synth, or an audio track for your mic", [this] { onAdd(); });
    setUpButton (*this, settingsButton, {}, [this] { onSettings(); });
    tip.setTitle ("Tip");
    tip.setWantsKeyboardFocus (false);
    tip.setTooltip ("Support Deadbeat, in your browser");
    tip.onClick = [this] { onTip(); };
    addAndMakeVisible (tip);
    setUpButton (*this, metronome, "Click along with the beat", [this] { onMetronome (! metronome.getToggleState()); });
    setUpButton (*this, undo, "Take back the last change (Ctrl+Z)", [this] { onUndo (false); });
    setUpButton (*this, redo, "Put back what you just undid (Ctrl+Y)", [this] { onUndo (true); });
    addAndMakeVisible (ask);
    theme::setKind ({ &metronome }, theme::Key::toggle);
    theme::setIcon (metronome, "metronome");
    theme::setIcon (undo, "undo");
    theme::setIcon (redo, "redo");
    for (auto* b : { &undo, &redo })
        b->setTitle (b->getButtonText() + " anywhere");
}

void NavBar::TipButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto colour = theme::drawKey (g, theme::Key::action, getLocalBounds().toFloat(), down, over, false);
    auto area = getLocalBounds().reduced (12, 0);
    theme::drawIcon (g, "heart", area.removeFromLeft (16).toFloat(), down ? colour : theme::accent);
    g.setColour (colour);
    g.setFont (theme::heading (17.0f));
    g.drawText (getButtonText(), area.withTrimmedLeft (6), juce::Justification::centredLeft);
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
    fromRight (settingsButton, getButtonWidth (settingsButton.getButtonText()) + 8, 10);
    fromRight (tip, 24 + 16 + 6 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::heading (17.0f), tip.getButtonText())) + 2, 10);
    fromRight (redo, 36, 4);
    fromRight (undo, 36, 10);
    fromRight (metronome, 40, 10);
    fromRight (addButton, getButtonWidth (addButton.getButtonText()) + 8, 14);

    // As wide as their words, with what's left shared out
    auto words = 0;
    for (auto* b : windows)
        words += getButtonWidth (b->getButtonText()) + 6;
    const auto spare = juce::jlimit (0, 26, (area.getWidth() - words - 200) / numWindows);
    for (auto* b : windows)
    {
        b->setBounds (area.removeFromLeft (getButtonWidth (b->getButtonText()) + spare));
        area.removeFromLeft (6);
    }
    area.removeFromLeft (10);
    ask.setBounds (area.removeFromLeft (juce::jmin (460, area.getWidth())));
    ask.setVisible (ask.getWidth() > 90);
}

} // namespace deadbeat
