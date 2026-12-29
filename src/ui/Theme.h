#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace deadbeat::theme
{

// How Deadbeat looks, as picked in Settings
struct Look
{
    enum Style { lcd, machine, numStyles };
    enum Font { marker, plain, tall, wide, techno, terminal, soft, gothic, numFonts };

    int style = lcd, font = gothic;
    juce::Colour main { 0xff000000 }, secondary { 0xffffffff }, accent { 0xff99141b };

    static Look usual (int style);                          // with the colours it comes with
    juce::String toString() const;
    static Look fromString (const juce::String&);           // anything it can't read is left as it usually is
    bool operator== (const Look&) const = default;

    static const std::array<const char*, numStyles> styles;
    static const std::array<const char*, numFonts> fonts;
};

// Changes everything on the screen, right away
void apply (const Look&);
const Look& getLook();
float getContrast (juce::Colour, juce::Colour);              // from 1, the same, to 21, black and white

// Every colour on screen. They come from the three picked, but always so that they can be told apart.
inline juce::Colour back;            // behind everything
inline juce::Colour ink;             // words, outlines, notes and waveforms
inline juce::Colour onInk;           // words on top of that
inline juce::Colour plate;           // what windows are made of, a little lighter than what's behind them
inline juce::Colour screen;          // inside a box for a value or a picture
inline juce::Colour screenInk;       // words in there
inline juce::Colour accent;          // whatever's on, chosen or moving
inline juce::Colour onAccent;        // words on top of that
inline juce::Colour mid;             // quieter words
inline juce::Colour low;             // thin lines, and the part of a knob that isn't lit
inline juce::Colour dim;             // the faintest fill
inline juce::Colour line;            // around buttons
inline float stroke = 1.5f;          // and how thick that is

inline constexpr int titleBarHeight = 32;

juce::Font title (float height);     // for the logo and the names of windows
juce::Font heading (float height);   // for buttons and labels
juce::Font typed (float height);     // for values
juce::Font lettered (float height);  // for what's on a little screen

juce::Colour getBar (bool front);    // along the top of a window, so it stands apart from what's in it
juce::Colour mix (float amount);     // somewhere between what's behind everything and the words on it
bool isMachine();                    // the style that looks like a real drum machine

float round (juce::Rectangle<float>, float corner);          // how round a corner of something this size is in this style

// Everything on screen is made of these
void drawPanel (juce::Graphics&, juce::Rectangle<float>, juce::Colour outline = low, float corner = 8.0f);      // a sheet
void drawWell (juce::Graphics&, juce::Rectangle<float>, float corner = 5.0f);                                   // a box for a value or a picture
void frameWell (juce::Graphics&, juce::Rectangle<float>, float corner = 5.0f);                                  // around a picture that's already drawn, rounding its corners
void drawBlock (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, juce::Colour outline, float corner = 5.0f);
juce::Colour drawKey (juce::Graphics&, juce::Rectangle<float>, bool on, bool over, bool quiet = false, float corner = 5.0f, float alpha = 1.0f);     // anything that can be pressed. Gives the colour for what's on it.

// Each kind of control looks different from the others: a cream key does something, a dark one with a lamp stays on or off, a red screen
// shows what's been picked, and a grey one is named after a sound. On the LCD, keys are raised until they're on, and what's been picked is in a box that's cut in.
enum class Key { action, toggle, name, screen, mute, solo, play, stop, record };
juce::Colour drawKey (juce::Graphics&, Key, juce::Rectangle<float>, bool on, bool over, bool quiet = false, float corner = 5.0f, float alpha = 1.0f);
void setKind (std::initializer_list<juce::Button*>, Key);
void drawRaised (juce::Graphics&, juce::Rectangle<float>, juce::Colour, float corner = 5.0f, float alpha = 1.0f);                   // stands up from the plate
void drawLamp (juce::Graphics&, juce::Point<float> centre, float size, bool on);
void drawTray (juce::Graphics&, juce::Rectangle<float>, bool chosen, float corner = 7.0f);                                          // a darker part of the plate
void drawScrew (juce::Graphics&, juce::Point<float> centre);
void drawFace (juce::Graphics&, juce::Rectangle<float>, juce::Colour, float corner = 5.0f, float alpha = 1.0f);                     // the same, but with light falling on it from above
void drawKnob (juce::Graphics&, juce::Point<float> centre, float radius, float position, float from, float startAngle, float endAngle);
void drawBar (juce::Graphics&, juce::Rectangle<float>, float from, float to);                                   // how far along something is, both 0 to 1
void drawIcon (juce::Graphics&, const juce::String& name, juce::Rectangle<float>, juce::Colour);
void drawSkull (juce::Graphics&, juce::Rectangle<float>, float jawOpen);                                        // 0 to 1
void setIcon (juce::Button&, const juce::String& name);                                                         // drawn in place of its words
void setLit (juce::Button&, bool);                                                                              // filled in, as if it were on

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void refresh();                                        // after the colours change

    void preparePopupMenuWindow (juce::Component&) override;

    // The frame around Deadbeat's own windows, see frame()
    juce::Button* createDocumentWindowButton (int) override;
    void positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int width, int height, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool onLeft) override;
    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics&, int width, int height, int textX, int textWidth, const juce::Image*, bool textOnLeft) override;
    void drawResizableWindowBorder (juce::Graphics&, int width, int height, const juce::BorderSize<int>&, juce::ResizableWindow&) override;

    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getAlertWindowTitleFont() override          { return heading (22.0f); }
    juce::Font getAlertWindowMessageFont() override        { return typed (16.0f); }
    juce::Font getAlertWindowFont() override               { return typed (15.0f); }
    void drawComboBox (juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour*) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical, int thumbStart, int thumbSize, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position, float startAngle,
                           float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float position, float minimum,
                           float maximum, juce::Slider::SliderStyle, juce::Slider&) override;
};

// Draws a window without the graphics card. JUCE's Direct2D drawing masks scattered changes with one complicated shape,
// and some Intel drivers lose that mask: big black and white blocks then flash over the window while things move.
void keepGraphicsLoaded();                                 // call it once, first of all
void drawSteadily (juce::Component& window);

// Gives a window Deadbeat's own title bar in place of the plain Windows one
void frame (juce::DocumentWindow&);

} // namespace deadbeat::theme
