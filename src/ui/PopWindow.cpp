#include "PopWindow.h"

namespace deadbeat
{

PopWindow::PopWindow (const juce::String& name, juce::Component& c, juce::Point<int> smallest) : content (c), least (smallest), heading (name), colour (theme::red), edges (this, &limits)
{
    setTitle (name + " window");
    setOpaque (true);
    limits.setMinimumSize (least.x, least.y);
    limits.setMinimumOnscreenAmounts (0xffffff, 0xffffff, 0xffffff, 0xffffff);
    addAndMakeVisible (content);
    setUpButton (*this, fillButton, "Make this as big as it can be, or go back", [this] { setPlace (place, ! filled); if (onMoved) onMoved(); });
    setUpButton (*this, closeButton, "Close this window", [this] { onClose(); });
    fillButton.setTitle ("Fill " + name);
    closeButton.setTitle ("Close " + name);
    edges.setBorderThickness (juce::BorderSize<int> (border));
    addAndMakeVisible (edges);
}

void PopWindow::setHeading (const juce::String& text, juce::Colour c)
{
    if (heading == text && colour == c)
        return;
    heading = text;
    colour = c;
    resized();
    repaint();
}

void PopWindow::setExtra (juce::Component& c, int width)
{
    if (extra == &c && extraWidth == width)
        return;
    if (extra != nullptr && extra != &c)
        removeChildComponent (extra);
    extra = &c;
    extraWidth = width;
    addAndMakeVisible (extra);
    resized();
}

void PopWindow::ignoreDoubleClick()
{
    shield.setAccessible (false);
    shield.setAlwaysOnTop (true);
    shield.setBounds (getLocalBounds());
    addAndMakeVisible (shield);
    juce::Timer::callAfterDelay (juce::MouseEvent::getDoubleClickTimeout(), [self = SafePointer<PopWindow> (this)] { if (self != nullptr) self->shield.setVisible (false); });
}

void PopWindow::setLeast (juce::Point<int> smallest)
{
    if (std::exchange (least, smallest) == smallest)
        return;
    limits.setMinimumSize (least.x, least.y);
    fit();
}

void PopWindow::setFront (bool on)
{
    if (std::exchange (front, on) != on)
        repaint();
}

void PopWindow::setPlace (juce::Rectangle<int> area, bool fill)
{
    place = area;
    filled = fill;
    fit();
}

void PopWindow::fit()
{
    const auto* desk = getParentComponent();
    if (desk == nullptr || desk->getLocalBounds().isEmpty())
        return;

    const auto room = desk->getLocalBounds();
    const juce::ScopedValueSetter<bool> scope (fitting, true);
    edges.setVisible (! filled);
    fillButton.setButtonText (filled ? "Restore" : "Fill");
    setBounds (filled ? room : place.withSize (juce::jmin (room.getWidth(), juce::jmax (least.x, place.getWidth())), juce::jmin (room.getHeight(), juce::jmax (least.y, place.getHeight())))
                                    .constrainedWithin (room));
    resized();
}

juce::String PopWindow::getState() const    { return place.toString() + (filled ? " filled" : ""); }

void PopWindow::restore (const juce::String& state)
{
    const auto area = juce::Rectangle<int>::fromString (state);
    if (area.getWidth() > 0 && area.getHeight() > 0)
        setPlace (area, state.endsWith ("filled"));
}

void PopWindow::moved()
{
    // Dragged by an edge or its title
    if (! fitting && ! filled && getParentComponent() != nullptr && juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        place = getBounds();
        if (onMoved)
            onMoved();
    }
}

void PopWindow::resized()
{
    if (! fitting)
        moved();
    edges.setBounds (getLocalBounds());
    shield.setBounds (getLocalBounds());
    auto area = getLocalBounds().reduced (filled ? 1 : border);
    auto top = area.removeFromTop (titleHeight).reduced (6, 3);
    closeButton.setBounds (top.removeFromRight (32));
    top.removeFromRight (4);
    fillButton.setBounds (top.removeFromRight (70));
    top.removeFromRight (10);
    titleArea = top.removeFromLeft (juce::jmin (300, juce::GlyphArrangement::getStringWidthInt (theme::heading (22.0f), heading) + 30));
    if (extra != nullptr)
        extra->setBounds (top.removeFromLeft (juce::jmin (top.getWidth(), extraWidth)));
    content.setBounds (area);
}

void PopWindow::paint (juce::Graphics& g)
{
    g.fillAll (theme::tint);
    const auto bar = getLocalBounds().removeFromTop (titleHeight + (filled ? 1 : border));
    g.setColour (front ? theme::oxblood : theme::deep);
    g.fillRect (bar);
    g.setColour (front ? theme::red : theme::edge);
    g.drawRect (getLocalBounds(), front ? 2 : 1);

    auto area = titleArea;
    g.setColour (colour);
    g.fillRect (area.removeFromLeft (6).reduced (0, 3));
    g.setColour (theme::bone);
    g.setFont (theme::heading (22.0f));
    g.drawFittedText (heading, area.withTrimmedLeft (8), juce::Justification::centredLeft, 1, 0.6f);
}

void PopWindow::mouseDown (const juce::MouseEvent& e)
{
    if (! filled)
        dragger.startDraggingComponent (this, e);
}

void PopWindow::mouseDrag (const juce::MouseEvent& e)
{
    if (! filled)
        dragger.dragComponent (this, e, &limits);
}

void PopWindow::mouseDoubleClick (const juce::MouseEvent&)    { fillButton.onClick(); }

//==============================================================================
int TitleRow::set (const Parts& all)
{
    auto width = 0;
    for (const auto& part : all)
        width += part.second + 6;
    if (std::exchange (shown, all) == all)
        return width;

    for (auto* old : getChildren())
        if (std::none_of (all.begin(), all.end(), [old] (const auto& part) { return part.first == old; }))
            old->setVisible (false);
    auto x = 0;
    for (const auto& [part, wide] : all)
    {
        addAndMakeVisible (part);
        part->setBounds (x, 0, wide, 28);
        x += wide + 6;
    }
    setSize (width, 28);
    return width;
}

} // namespace deadbeat
