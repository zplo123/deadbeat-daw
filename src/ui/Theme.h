#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace deadbeat::theme
{

inline const juce::Colour desk    { 0xff000000 };
inline const juce::Colour pane    { 0xff0d090a };   // a plain sheet
inline const juce::Colour tint    { 0xff15080a };   // a sheet with a little more red in it
inline const juce::Colour deep    { 0xff22080c };   // a warmer patch inside a sheet
inline const juce::Colour oxblood { 0xff430c12 };   // chosen, or filled in
inline const juce::Colour blood   { 0xff7d1019 };   // the strongest fill that still takes white text
inline const juce::Colour red     { 0xfff2222d };
inline const juce::Colour redText { 0xffff3b44 };   // red that stays readable as small text on black
inline const juce::Colour bone    { 0xfff7f1ef };
inline const juce::Colour ink     { 0xff050303 };
inline const juce::Colour rule    { 0xff2b1619 };
inline const juce::Colour edge    { 0xff642a30 };   // around buttons, boxes and pictures
inline const juce::Colour faded   { 0xffa08d8f };

inline constexpr int titleBarHeight = 32;

juce::Font heading (float height);   // condensed bold, for titles, buttons and labels
juce::Font typed (float height);     // typewriter, for values

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    void preparePopupMenuWindow (juce::Component&) override;

    // The frame around Deadbeat's own windows, see frame()
    juce::Button* createDocumentWindowButton (int) override;
    void positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int width, int height, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool onLeft) override;
    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics&, int width, int height, int textX, int textWidth, const juce::Image*, bool textOnLeft) override;
    void drawResizableWindowBorder (juce::Graphics&, int width, int height, const juce::BorderSize<int>&, juce::ResizableWindow&) override;

    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position, float startAngle,
                           float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float position, float minimum,
                           float maximum, juce::Slider::SliderStyle, juce::Slider&) override;
};

// Draws a window without the graphics card. JUCE's Direct2D drawing masks scattered changes with one complicated shape,
// and some Intel drivers lose that mask: big black and white blocks then flash over the window while things move.
void drawSteadily (juce::Component& window);

// Gives a window Deadbeat's own title bar in place of the plain Windows one
void frame (juce::DocumentWindow&);

} // namespace deadbeat::theme
