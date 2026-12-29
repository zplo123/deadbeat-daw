#include "Assistant.h"
#include "PatternArt.h"
#include "Theme.h"

namespace deadbeat
{

AskBox::AskBox()
{
    addAndMakeVisible (box);
    box.setTitle ("Ask Deadbeat");
    box.setFont (theme::typed (15.0f));
    box.setTextToShowWhenEmpty ("Ask Deadbeat", theme::mid);
    box.setInputRestrictions (200);
    box.setSelectAllWhenFocused (true);
    box.setIndents (8, 7);
    box.onReturnKey = [this]
    {
        const auto typed = box.getText().trim();
        box.setText ({}, false);
        onLeave();
        if (typed.isNotEmpty())
            onAsk (typed);
    };
    box.onEscapeKey = [this] { box.setText ({}, false); onLeave(); };
}

void AskBox::focus()    { box.grabKeyboardFocus(); }

//==============================================================================
AskReply::AskReply()
{
    setTitle ("Answer");
    setUpButton (*this, closeButton, {}, [this] { hide(); });
    closeButton.setTitle ("Close answer");
}

void AskReply::show (const juce::StringArray& lines, const juce::StringArray& choices, juce::Point<int> topLeft, int width)
{
    said = lines;
    said.removeEmptyStrings();
    buttons.clear();
    for (int i = 0; i < choices.size(); ++i)
        setUpButton (*this, *buttons.add (new juce::TextButton (choices[i])), {}, [this, i] { onChoice (i); });
    if (said.isEmpty() && buttons.isEmpty())
        return hide();

    setDescription (said.joinIntoString ("\n"));
    // As tall as its words
    juce::AttributedString text;
    text.append (said.joinIntoString ("\n"), theme::typed (16.0f), theme::ink);
    juce::TextLayout layout;
    layout.createLayout (text, (float) (width - 62));
    setBounds (topLeft.x, topLeft.y, width, juce::jmax (44, (int) std::ceil (layout.getHeight()) + 24) + 38 * buttons.size());
    resized();
    setVisible (true);
    toFront (false);
    repaint();
    auto letters = 0;
    for (const auto& line : said)
        letters += line.length();
    left = buttons.isEmpty() ? 40 + letters : 0;
    startTimer (100);
}

void AskReply::hide()
{
    stopTimer();
    setVisible (false);
}

void AskReply::timerCallback()
{
    if (left > 0 && ! isMouseOver (true) && --left == 0)
        hide();
}

void AskReply::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds().toFloat());
    juce::AttributedString text;
    text.append (said.joinIntoString ("\n"), theme::typed (16.0f), theme::ink);
    text.draw (g, getLocalBounds().withTrimmedBottom (38 * buttons.size()).reduced (16, 12).withTrimmedRight (30).toFloat());
}

void AskReply::resized()
{
    auto area = getLocalBounds();
    closeButton.setBounds (area.withHeight (44).removeFromRight (44).reduced (9));
    area = area.removeFromBottom (38 * buttons.size()).reduced (12, 0);
    for (auto* b : buttons)
        b->setBounds (area.removeFromTop (38).withTrimmedBottom (8));
}

//==============================================================================
Pointer::Pointer()
{
    setTitle ("Pointer");
    setInterceptsMouseClicks (false, false);
}

juce::Component* Pointer::find (juce::Component& in, const juce::String& name)
{
    // Exactly that, or else something that starts or ends with it, such as "Bass sidechain"
    for (const auto exact : { true, false })
    {
        const std::function<juce::Component* (juce::Component&)> look = [&] (juce::Component& c) -> juce::Component*
        {
            for (int i = c.getNumChildComponents(); --i >= 0;)        // the ones on top first
                if (auto* child = c.getChildComponent (i); child->isVisible() && ! child->getBounds().isEmpty())
                {
                    const auto* button = dynamic_cast<juce::Button*> (child);
                    const auto matches = [&] (const juce::String& says)
                    {
                        return exact ? says.equalsIgnoreCase (name) : says.isNotEmpty() && (says.startsWithIgnoreCase (name) || says.endsWithIgnoreCase (name));
                    };
                    if (matches (child->getTitle()) || (button != nullptr && matches (button->getButtonText())))
                        return child;
                    if (auto* found = look (*child))
                        return found;
                }
            return nullptr;
        };
        if (auto* found = look (in))
            return found;
    }
    return nullptr;
}

void Pointer::pointAt (juce::Component& c)
{
    setBounds (getParentComponent()->getLocalArea (&c, c.getLocalBounds()).expanded (6));
    beats = 14;
    setVisible (true);
    toFront (false);
    startTimer (250);
}

void Pointer::timerCallback()
{
    if (--beats <= 0)
    {
        stopTimer();
        setVisible (false);
    }
    repaint();
}

void Pointer::paint (juce::Graphics& g)
{
    if (beats % 2 != 0)
        return;
    g.setColour (theme::accent);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 8.0f, 4.0f);
}

} // namespace deadbeat
