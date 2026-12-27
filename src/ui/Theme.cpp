#include "Theme.h"

// From dwmapi.h, without pulling in the rest of windows.h. JUCE already links the library.
extern "C" __declspec (dllimport) long __stdcall DwmSetWindowAttribute (void* window, unsigned long attribute, const void* value, unsigned long size);

namespace deadbeat::theme
{

juce::Font heading (float height)
{
    // Arial squeezed to a condensed width. Bahnschrift has a real condensed cut, but JUCE spaces
    // variable fonts by their default width, which leaves gaps between the letters.
    return juce::Font (juce::FontOptions ("Arial", height * 0.92f, juce::Font::bold)).withHorizontalScale (0.76f);
}

juce::Font typed (float height)
{
    return juce::Font (juce::FontOptions ("Courier New", height, juce::Font::bold));
}

LookAndFeel::LookAndFeel()
    : LookAndFeel_V4 (ColourScheme { pane, ink, pane, edge, bone, red, bone, blood, bone })
{
    setColour (juce::ResizableWindow::backgroundColourId, desk);
    setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::buttonOnColourId, oxblood);
    setColour (juce::TextButton::textColourOffId, bone);
    setColour (juce::TextButton::textColourOnId, bone);
    setColour (juce::PopupMenu::backgroundColourId, pane);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, blood);
    setColour (juce::PopupMenu::highlightedTextColourId, bone);
    setColour (juce::ListBox::backgroundColourId, ink);
    setColour (juce::TextEditor::highlightColourId, blood);
    setColour (juce::TextEditor::highlightedTextColourId, bone);
    setColour (juce::ScrollBar::thumbColourId, edge);
    setColour (juce::CaretComponent::caretColourId, redText);
    setColour (juce::TooltipWindow::backgroundColourId, bone);
    setColour (juce::TooltipWindow::textColourId, ink);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int height)    { return heading (juce::jmin (21.0f, (float) height * 0.6f)); }
juce::Font LookAndFeel::getPopupMenuFont()                                   { return heading (19.0f); }
void LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    g.fillAll (ink);
    g.setColour (box.isEnabled() && box.isMouseOver (true) ? bone : edge);
    g.drawRect (0, 0, width, height, 2);
    g.setColour (box.isEnabled() ? bone : faded);

    const auto x = (float) width - 16.0f, y = (float) height * 0.5f;
    juce::Path arrow;
    arrow.addTriangle (x - 5.0f, y - 3.0f, x + 5.0f, y - 3.0f, x, y + 4.0f);
    g.fillPath (arrow);
}

juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox&)                    { return heading (17.0f); }

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& fill, bool over, bool down)
{
    const auto area = button.getLocalBounds();
    const auto alpha = button.isEnabled() ? 1.0f : 0.35f;
    g.setColour ((down ? fill.darker (0.3f) : over && button.isEnabled() ? fill.overlaidWith (bone.withAlpha (0.15f)) : fill).withMultipliedAlpha (alpha));
    g.fillRect (area);

    // Dark letters mean the button is already a solid block. Coloured ones get an edge to match.
    const auto on = button.getToggleState();
    const auto letters = button.findColour (on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    g.setColour ((letters == ink ? fill : on ? red : letters != bone ? letters : over && button.isEnabled() ? bone : edge).withMultipliedAlpha (alpha));
    g.drawRect (area, 2);
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool over, bool)
{
    // A form tick box, crossed when on
    const auto fade = button.isEnabled() ? 1.0f : 0.35f;
    const auto box = juce::Rectangle<float> (0.0f, 0.0f, 20.0f, 20.0f).withCentre ({ 11.0f, (float) button.getHeight() * 0.5f });
    g.setColour ((button.getToggleState() ? red : ink).withMultipliedAlpha (fade));
    g.fillRect (box);
    g.setColour ((button.getToggleState() ? red : over && button.isEnabled() ? bone : faded).withMultipliedAlpha (fade));
    g.drawRect (box, 2.0f);

    if (button.getToggleState())
    {
        g.setColour (ink);
        const auto cross = box.reduced (4.5f);
        g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 3.0f);
        g.drawLine ({ cross.getTopRight(), cross.getBottomLeft() }, 3.0f);
    }

    g.setColour (bone.withMultipliedAlpha (fade));
    g.setFont (heading (18.0f));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().withTrimmedLeft (30), juce::Justification::centredLeft, 1, 0.6f);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                                    float endAngle, juce::Slider& slider)
{
    // A ring filled up to the value, or outward from the top for something with a centre
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (2.5f);
    const auto centre = area.getCentre();
    const auto radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
    const auto angle = startAngle + position * (endAngle - startAngle);
    const auto from = slider.getMinimum() == -slider.getMaximum() ? (startAngle + endAngle) * 0.5f : startAngle;

    juce::Path ring, value;
    ring.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
    g.setColour (edge);
    g.strokePath (ring, juce::PathStrokeType (2.0f));
    g.setColour (redText);
    g.strokePath (value, juce::PathStrokeType (3.5f));

    const auto tip = centre.getPointOnCircumference (radius, angle), inner = centre.getPointOnCircumference (radius * 0.55f, angle);
    g.setColour (bone);
    g.drawLine ({ inner, tip }, 2.0f);
    g.setFont (heading (14.0f));
    g.drawText (slider.getProperties()["letter"].toString(), area, juce::Justification::centred);
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minimum,
                                    float maximum, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearVertical)
        return LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, minimum, maximum, style, slider);

    const auto centre = (float) x + (float) width * 0.5f;
    g.setColour (edge);
    g.fillRect (juce::Rectangle<float> (centre - 1.5f, (float) y, 3.0f, (float) height));
    g.setColour (bone);
    g.fillRect (juce::Rectangle<float> (centre - 17.0f, position - 7.0f, 34.0f, 14.0f));
}

//==============================================================================
namespace
{
    // Minimise, maximise or close
    class FrameButton final : public juce::Button
    {
    public:
        FrameButton (const juce::String& name, int k) : Button (name), kind (k)
        {
            setTitle (name);
            setWantsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            if (over || down)
                g.fillAll (kind == juce::DocumentWindow::closeButton ? (down ? blood : red) : (down ? blood : oxblood));
            g.setColour (over || down ? juce::Colours::white : faded);
            const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (10.0f, 10.0f);
            if (kind == juce::DocumentWindow::closeButton)
            {
                g.drawLine ({ area.getTopLeft(), area.getBottomRight() }, 1.6f);
                g.drawLine ({ area.getTopRight(), area.getBottomLeft() }, 1.6f);
            }
            else if (kind == juce::DocumentWindow::minimiseButton)
                g.fillRect (area.withSizeKeepingCentre (10.0f, 1.6f));
            else if (getToggleState())        // it's maximised, so this puts it back
            {
                g.drawRect (area.withTrimmedRight (2.5f).withTrimmedTop (2.5f), 1.4f);
                g.fillRect (area.getX() + 2.5f, area.getY(), 7.5f, 1.4f);
                g.fillRect (area.getRight() - 1.4f, area.getY(), 1.4f, 7.5f);
            }
            else
                g.drawRect (area, 1.4f);
        }

    private:
        const int kind;
    };
}

juce::Button* LookAndFeel::createDocumentWindowButton (int kind)
{
    return new FrameButton (kind == juce::DocumentWindow::closeButton ? "Close" : kind == juce::DocumentWindow::minimiseButton ? "Minimise" : "Maximise", kind);
}

void LookAndFeel::positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int width, int height, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool)
{
    auto area = juce::Rectangle<int> (x, y, width, height);
    for (auto* b : { close, maximise, minimise })
        if (b != nullptr)
            b->setBounds (area.removeFromRight (46));
}

void LookAndFeel::drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g, int width, int height, int textX, int textWidth, const juce::Image*, bool)
{
    const auto active = window.isActiveWindow();
    g.fillAll (desk);
    g.setColour (active ? red : edge);
    g.fillRect (textX + 10, height / 2 - 7, 5, 14);
    g.setColour (active ? bone : faded);
    g.setFont (heading (18.0f));
    g.drawText (window.getName(), textX + 24, 0, textWidth - 24, height, juce::Justification::centredLeft);
    juce::ignoreUnused (width);
}

void LookAndFeel::drawResizableWindowBorder (juce::Graphics& g, int width, int height, const juce::BorderSize<int>& border, juce::ResizableWindow&)
{
    if (border.isEmpty())
        return;
    const juce::Graphics::ScopedSaveState whole (g);      // the title is drawn next, with the same g
    g.excludeClipRegion (border.subtractedFrom (juce::Rectangle<int> (width, height)));
    g.fillAll (desk);
    g.setColour (edge);
    g.drawRect (0, 0, width, height);
}

//==============================================================================
// Windows' own frame shows through one pixel wide down each side, and it's white unless we ask for the dark one
static void useDarkFrame (juce::Component& window)
{
    constexpr unsigned long darkMode = 20;     // DWMWA_USE_IMMERSIVE_DARK_MODE
    const int on = 1;
    if (auto* peer = window.getPeer())
        DwmSetWindowAttribute (peer->getNativeHandle(), darkMode, &on, sizeof (on));
}

void drawSteadily (juce::Component& window)
{
    if (auto* peer = window.getPeer())
        if (const auto software = peer->getAvailableRenderingEngines().indexOf ("Software Renderer"); software >= 0)
            peer->setCurrentRenderingEngine (software);
    useDarkFrame (window);
}

void frame (juce::DocumentWindow& window)
{
    window.setUsingNativeTitleBar (false);
    window.setTitleBarHeight (titleBarHeight);
    window.setTitleBarTextCentred (false);
}

void LookAndFeel::preparePopupMenuWindow (juce::Component& menu)
{
    drawSteadily (menu);
}

} // namespace deadbeat::theme
