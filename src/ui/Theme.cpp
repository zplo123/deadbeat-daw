#include "Theme.h"
#include "BinaryData.h"

// From dwmapi.h, without pulling in the rest of windows.h. JUCE already links the library.
extern "C" __declspec (dllimport) long __stdcall DwmSetWindowAttribute (void* window, unsigned long attribute, const void* value, unsigned long size);

namespace deadbeat::theme
{

const std::array<const char*, Look::numStyles> Look::styles { "LCD", "Machine" };
const std::array<const char*, Look::numFonts> Look::fonts { "Marker", "Plain", "Tall", "Wide", "Machine", "Terminal", "Soft", "Gothic" };

Look Look::usual (int style)
{
    Look look;
    look.style = style;
    if (style == machine)
    {
        look.main = juce::Colour (0xff0a0a0b);
        look.secondary = juce::Colour (0xffece6e2);
        look.accent = juce::Colour (0xffb8141f);
    }
    return look;
}

juce::String Look::toString() const
{
    return juce::StringArray { styles[(size_t) style], fonts[(size_t) font], main.toString(), secondary.toString(), accent.toString() }.joinIntoString (" ");
}

Look Look::fromString (const juce::String& text)
{
    Look look;
    const auto parts = juce::StringArray::fromTokens (text, " ", {});
    if (parts.size() != 5)
        return look;
    for (int i = 0; i < numStyles; ++i)
        if (parts[0] == styles[(size_t) i])
            look = usual (i);
    for (int i = 0; i < numFonts; ++i)
        if (parts[1] == fonts[(size_t) i])
            look.font = i;
    int part = 2;
    for (auto* colour : { &look.main, &look.secondary, &look.accent })
        if (const auto& hex = parts[part++]; hex.length() == 8 && hex.containsOnly ("0123456789abcdefABCDEF"))
            *colour = juce::Colour::fromString (hex).withAlpha (1.0f);
    return look;
}

//==============================================================================
namespace
{
    Look current;

    // The letters come with Deadbeat, so they look the same on any computer
    struct Typefaces final : public juce::DeletedAtShutdown
    {
        ~Typefaces() override    { clearSingletonInstance(); }
        JUCE_DECLARE_SINGLETON_SINGLETHREADED_INLINE (Typefaces, false)

        struct Face { juce::Typeface::Ptr type; float size = 1.0f; };     // size is its em for each pixel of height asked for

        // Some letters are much wider than others, so those are made smaller until a line takes no more room than it was given
        static Face make (const void* data, int bytes, float size, float widest)
        {
            Face face { juce::Typeface::createSystemTypefaceFor (data, (size_t) bytes), size };
            const juce::Font font (juce::FontOptions (face.type).withPointHeight (100.0f));
            const auto width = juce::GlyphArrangement::getStringWidth (font, "Snare Release Pattern 0123456789 E minor Threshold Randomize") * 0.01f / 60.0f;
            face.size = juce::jmin (size, widest / width);
            return face;
        }

        void choose (int font)
        {
            if (std::exchange (chosen, font) == font)
                return;
            using namespace BinaryData;
            struct Files { const char* text; int textBytes; const char* title; int titleBytes; float titleSize; };
            const std::array<Files, Look::numFonts> all { {
                { barlowsemicondensed600_ttf, barlowsemicondensed600_ttfSize, permanentmarker400_ttf, permanentmarker400_ttfSize, 0.84f },
                { intertight600_ttf, intertight600_ttfSize, intertight700_ttf, intertight700_ttfSize, 0.80f },
                { barlowcondensed600_ttf, barlowcondensed600_ttfSize, barlowcondensed700_ttf, barlowcondensed700_ttfSize, 1.0f },
                { unbounded600_ttf, unbounded600_ttfSize, unbounded700_ttf, unbounded700_ttfSize, 0.66f },
                { chakrapetch600_ttf, chakrapetch600_ttfSize, chakrapetch700_ttf, chakrapetch700_ttfSize, 0.86f },
                { jetbrainsmono600_ttf, jetbrainsmono600_ttfSize, jetbrainsmono700_ttf, jetbrainsmono700_ttfSize, 0.76f },
                { mplusrounded1c700_ttf, mplusrounded1c700_ttfSize, mplusrounded1c800_ttf, mplusrounded1c800_ttfSize, 0.82f },
                { barlowsemicondensed600_ttf, barlowsemicondensed600_ttfSize, pirataone400_ttf, pirataone400_ttfSize, 1.05f } } };
            const auto& f = all[(size_t) font];
            text = make (f.text, f.textBytes, 0.86f, 0.405f);
            title = make (f.title, f.titleBytes, f.titleSize, 0.52f);
            if (screen.type == nullptr)
                screen = make (jetbrainsmono700_ttf, jetbrainsmono700_ttfSize, 0.86f, 0.46f);
        }

        Face text, title, screen;
        int chosen = -1;
    };

    juce::Font getFont (const Typefaces::Face& face, float height)
    {
        return juce::Font (juce::FontOptions (face.type).withPointHeight (height * face.size));
    }

    const Typefaces& getTypefaces()
    {
        auto& all = *Typefaces::getInstance();
        all.choose (current.font);
        return all;
    }

    // Cut into the plate, with light catching its lower edge
    void drawGroove (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float corner, float alpha = 1.0f)
    {
        const auto r = round (area, corner);
        g.setColour (ink.withAlpha (0.17f * alpha));
        g.fillRoundedRectangle (area, r);
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (area.withTrimmedBottom (1.0f), r);
    }

    // Cut in, with light catching its lower edge
    void drawRim (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour inside, float corner)
    {
        g.setGradientFill (juce::ColourGradient::vertical (mix (0.02f), mix (0.38f), area));
        g.fillRoundedRectangle (area, round (area, corner));
        const auto hole = area.reduced (1.0f);
        g.setColour (inside);
        g.fillRoundedRectangle (hole, juce::jmax (0.0f, round (area, corner) - 1.0f));
    }

    // Pushed in, with the shadow of its edge over it
    void drawPressed (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float corner, float alpha)
    {
        const auto r = round (area, corner);
        const auto black = juce::Colours::black, white = juce::Colours::white;
        g.setColour (ink.withAlpha (0.3f * alpha));
        g.fillRoundedRectangle (area, r);
        area = area.withTrimmedBottom (1.0f);
        g.setColour (colour.interpolatedWith (black, 0.6f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (area, r);
        area = area.reduced (1.0f, 0.0f).withTrimmedTop (2.0f).withTrimmedBottom (1.0f);
        g.setGradientFill (juce::ColourGradient::vertical (colour.interpolatedWith (black, 0.22f).withMultipliedAlpha (alpha), colour.interpolatedWith (white, 0.1f).withMultipliedAlpha (alpha), area));
        g.fillRoundedRectangle (area, juce::jmax (0.0f, juce::jmin (r - 1.0f, area.getHeight() * 0.5f)));
    }
}

float getContrast (juce::Colour a, juce::Colour b)
{
    const auto light = [] (juce::Colour c)
    {
        const auto each = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * each (c.getFloatRed()) + 0.7152f * each (c.getFloatGreen()) + 0.0722f * each (c.getFloatBlue()) + 0.05f;
    };
    return juce::jmax (light (a), light (b)) / juce::jmin (light (a), light (b));
}

const Look& getLook()    { return current; }

void apply (const Look& look)
{
    current = look;
    const juce::Colour black (0xff000000), white (0xffffffff);
    const auto best = [&] (juce::Colour behind) { return getContrast (black, behind) > getContrast (white, behind) ? black : white; };

    // A colour that would disappear is swapped for one that won't, until what's behind it changes again
    back = look.main;
    ink = getContrast (look.secondary, back) >= 4.0f ? look.secondary : best (back);
    accent = getContrast (look.accent, back) >= 2.0f ? look.accent : ink;
    onAccent = getContrast (white, accent) >= 3.5f ? white : best (accent);
    onInk = best (ink);
    mid = back.interpolatedWith (ink, 0.72f);
    low = back.interpolatedWith (ink, 0.34f);
    dim = back.interpolatedWith (ink, 0.14f);
    line = low;
    stroke = 1.0f;
    plate = mix (0.07f);
    screen = back;
    screenInk = ink;
    if (look.style == Look::machine)
    {
        line = mix (0.3f);
        stroke = 1.2f;
        plate = mix (0.12f);
        screen = back.interpolatedWith (accent, 0.07f);
        const auto glowing = accent.interpolatedWith (best (screen), 0.2f);
        if (getContrast (glowing, screen) >= 4.0f)
            screenInk = glowing;
    }

    if (auto* drawing = dynamic_cast<LookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
        drawing->refresh();
    for (int i = juce::Desktop::getInstance().getNumComponents(); --i >= 0;)
        if (auto* window = juce::Desktop::getInstance().getComponent (i))
        {
            if (auto* w = dynamic_cast<juce::ResizableWindow*> (window))
                w->setBackgroundColour (back);
            window->sendLookAndFeelChange();
        }
}

juce::Font title (float height)     { return getFont (getTypefaces().title, height); }
juce::Font heading (float height)   { return getFont (getTypefaces().text, height); }
juce::Colour mix (float amount)      { return back.interpolatedWith (ink, amount); }
juce::Font typed (float height)     { return getFont (getTypefaces().text, height * 1.08f); }
juce::Font lettered (float height)  { return isMachine() ? getFont (getTypefaces().screen, height) : heading (height); }
bool isMachine()                    { return current.style == Look::machine; }

//==============================================================================
float round (juce::Rectangle<float> area, float corner)
{
    return juce::jmin (corner * (isMachine() ? 1.4f : 1.9f), juce::jmin (area.getWidth(), area.getHeight()) * 0.5f);
}

juce::Colour getBar (bool front)
{
    if (isMachine())
        return mix (front ? 0.27f : 0.18f);
    const auto tinted = plate.interpolatedWith (accent, 0.4f);        // the one being used has some colour in it
    return ! front ? mix (0.13f) : getContrast (ink, tinted) >= 4.5f ? tinted : mix (0.2f);
}

void drawPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour outline, float corner)
{
    if (outline == accent)
        return drawBlock (g, area, plate, accent, corner);
    if (! isMachine())
    {
        // Lit from above
        const auto r = round (area, corner);
        g.setGradientFill (juce::ColourGradient::vertical (mix (0.46f), mix (0.16f), area));
        g.fillRoundedRectangle (area, r);
        g.setColour (plate);
        return g.fillRoundedRectangle (area.reduced (1.0f), r - 1.0f);
    }
    const auto inside = area.reduced (1.0f);
    g.setColour (back.withAlpha (0.8f));
    g.fillRoundedRectangle (area, round (area, corner));
    g.setColour (ink.interpolatedWith (plate, 0.78f));
    g.fillRoundedRectangle (inside, round (inside, corner));
    g.setColour (plate);
    g.fillRoundedRectangle (inside.withTrimmedTop (1.0f), round (inside, corner));
}

void drawWell (juce::Graphics& g, juce::Rectangle<float> area, float corner)
{
    isMachine() ? drawGroove (g, area, screen, corner) : drawRim (g, area, screen, corner);
}

void drawTray (juce::Graphics& g, juce::Rectangle<float> area, bool chosen, float corner)
{
    const auto inside = mix (isMachine() ? 0.05f : 0.025f);
    if (chosen)
        return drawBlock (g, area, inside, accent, corner);
    isMachine() ? drawGroove (g, area, inside, corner) : drawRim (g, area, inside, corner);
}

void drawRaised (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float corner, float alpha)
{
    const auto r = round (area, corner);
    const auto lip = juce::jlimit (1.0f, 3.0f, area.getHeight() * 0.1f);
    const auto black = juce::Colours::black;
    g.setColour (black.withAlpha (0.55f * alpha));
    g.fillRoundedRectangle (area, r);
    area = area.withTrimmedBottom (1.0f);
    g.setColour (colour.interpolatedWith (black, 0.42f).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (area, r);
    area = area.withTrimmedBottom (lip);
    g.setColour (colour.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (area, r);
    g.setColour (juce::Colours::white.withAlpha (0.38f * alpha));
    g.fillRect (area.reduced (r * 0.8f, 0.0f).withHeight (1.0f));
}

void drawFace (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float corner, float alpha)
{
    const auto r = round (area, corner);
    const auto lip = juce::jlimit (1.0f, 2.5f, area.getHeight() * 0.09f);
    const auto black = juce::Colours::black, white = juce::Colours::white;
    g.setColour (black.withAlpha (0.6f * alpha));
    g.fillRoundedRectangle (area, r);
    area = area.withTrimmedBottom (1.0f);
    g.setColour (colour.interpolatedWith (black, 0.55f).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (area, r);
    area = area.withTrimmedBottom (lip);
    g.setColour (colour.interpolatedWith (white, 0.34f).withMultipliedAlpha (alpha));       // along its top edge
    g.fillRoundedRectangle (area, juce::jmin (r, area.getHeight() * 0.5f));
    area = area.withTrimmedTop (1.0f);
    g.setGradientFill (juce::ColourGradient::vertical (colour.interpolatedWith (white, 0.13f).withMultipliedAlpha (alpha), colour.interpolatedWith (black, 0.16f).withMultipliedAlpha (alpha), area));
    g.fillRoundedRectangle (area, juce::jmin (r, area.getHeight() * 0.5f));
}

void drawLamp (juce::Graphics& g, juce::Point<float> centre, float size, bool on)
{
    const auto lamp = juce::Rectangle<float> (size, size).withCentre (centre);
    if (on)
        for (const auto more : { 3.5f, 2.0f })
        {
            g.setColour (accent.withAlpha (0.2f));
            g.fillEllipse (lamp.expanded (more));
        }
    g.setColour (on ? accent.interpolatedWith (juce::Colours::white, 0.12f) : back.interpolatedWith (accent, 0.3f));
    g.fillEllipse (lamp);
}

void drawScrew (juce::Graphics& g, juce::Point<float> centre)
{
    const auto head = juce::Rectangle<float> (7.0f, 7.0f).withCentre (centre);
    g.setColour (back.withAlpha (0.8f));
    g.fillEllipse (head.expanded (1.0f));
    g.setColour (mix (0.42f));
    g.fillEllipse (head);
    g.setColour (mix (0.1f));
    g.drawLine (centre.x - 2.2f, centre.y - 2.2f, centre.x + 2.2f, centre.y + 2.2f, 1.2f);
}

void frameWell (juce::Graphics& g, juce::Rectangle<float> area, float corner)
{
    const auto r = round (area, corner);
    juce::Path corners;
    corners.setUsingNonZeroWinding (false);
    corners.addRectangle (area.expanded (0.5f));
    corners.addRoundedRectangle (area.reduced (0.5f), r);
    g.setColour (plate);
    g.fillPath (corners);
    if (isMachine())
        g.setColour (back);
    else
        g.setGradientFill (juce::ColourGradient::vertical (mix (0.12f), mix (0.38f), area));
    g.drawRoundedRectangle (area.reduced (stroke * 0.5f), r, stroke);
}

void drawBlock (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, juce::Colour outline, float corner)
{
    area = area.reduced (stroke * 0.5f);
    const auto r = round (area, corner);
    g.setColour (fill);
    g.fillRoundedRectangle (area, r);
    g.setColour (outline);
    g.drawRoundedRectangle (area, r, stroke);
}

juce::Colour drawKey (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool over, bool quiet, float corner, float alpha)
{
    // Up until it's on, then it stays down
    if (on)
        drawPressed (g, area, over ? accent.interpolatedWith (juce::Colours::white, 0.1f) : accent, corner, alpha);
    else
        drawFace (g, area, mix (over ? 0.27f : quiet ? 0.12f : 0.18f), corner, alpha);
    return on ? onAccent : ink;
}

juce::Colour drawKey (juce::Graphics& g, Key kind, juce::Rectangle<float> area, bool on, bool over, bool quiet, float corner, float alpha)
{
    if (! isMachine())
    {
        if (kind != Key::screen || on)
            return drawKey (g, area, on, over, quiet, corner, alpha);
        drawRim (g, area, screen.withMultipliedAlpha (alpha), corner);
        if (over)
        {
            g.setColour (accent);
            g.drawRoundedRectangle (area.reduced (0.6f), round (area, corner), 1.2f);
        }
        return screenInk;
    }
    const auto white = juce::Colours::white;
    const auto raise = [&] (juce::Colour colour, juce::Colour words)
    {
        drawRaised (g, area, over ? colour.interpolatedWith (white, 0.14f) : colour, corner, alpha);
        return words;
    };
    const auto sink = [&] (juce::Colour colour, juce::Colour words)
    {
        drawGroove (g, area, colour, corner, alpha);
        return over ? ink : words;
    };
    switch (kind)
    {
        case Key::action:   return on ? raise (accent, onAccent) : raise (quiet ? ink.interpolatedWith (back, 0.25f) : ink, onInk);
        case Key::name:     return on ? raise (ink, onInk) : raise (mix (quiet ? 0.17f : 0.23f), ink);
        case Key::toggle:   return on ? raise (mix (0.37f), ink) : sink (mix (0.06f), mid);
        case Key::mute:     return on ? raise (accent, onAccent) : sink (back, mid);
        case Key::solo:     return on ? raise (ink, onInk) : sink (back, mid);
        case Key::stop:     return raise (on ? accent : mix (0.34f), on ? onAccent : ink);
        case Key::play:
        case Key::record:
            if (kind == Key::record)
            {
                area = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), area.getHeight()), juce::jmin (area.getWidth(), area.getHeight()));
                corner = 50.0f;
            }
            raise (accent, onAccent);
            if (on)                                           // it's going, so there's a ring round it
            {
                const auto ring = area.withTrimmedBottom (4.0f).reduced (2.0f);
                g.setColour (onAccent.withMultipliedAlpha (alpha));
                g.drawRoundedRectangle (ring, juce::jmax (0.0f, round (area, corner) - 2.0f), 1.8f);
            }
            return onAccent;
        case Key::screen:   break;
    }
    drawGroove (g, area, screen, corner, alpha);
    if (over)
    {
        g.setColour (accent);
        g.drawRoundedRectangle (area.reduced (0.6f), round (area, corner), 1.2f);
    }
    return screenInk;
}

void setKind (std::initializer_list<juce::Button*> buttons, Key kind)
{
    for (auto* b : buttons)
        b->getProperties().set ("kind", (int) kind);
}

void drawKnob (juce::Graphics& g, juce::Point<float> centre, float radius, float position, float from, float startAngle, float endAngle)
{
    if (isMachine())
    {
        // Marks round a dark cap with a red line on it
        juce::Path marks, pointer;
        for (int i = 0; i <= 10; ++i)
        {
            const auto a = startAngle + (endAngle - startAngle) * (float) i * 0.1f;
            marks.startNewSubPath (centre.getPointOnCircumference (radius * 0.84f, a));
            marks.lineTo (centre.getPointOnCircumference (radius, a));
        }
        g.setColour (mix (0.62f));
        g.strokePath (marks, juce::PathStrokeType (juce::jmax (1.0f, radius * 0.06f)));
        const auto cap = juce::Rectangle<float> (radius * 1.44f, radius * 1.44f).withCentre (centre);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillEllipse (cap.translated (0.0f, 1.5f));
        g.setColour (mix (0.42f));
        g.fillEllipse (cap);
        g.setColour (mix (0.04f));
        g.fillEllipse (cap.reduced (1.3f));
        const auto a = startAngle + (endAngle - startAngle) * position;
        pointer.startNewSubPath (centre.getPointOnCircumference (radius * 0.22f, a));
        pointer.lineTo (centre.getPointOnCircumference (radius * 0.56f, a));
        g.setColour (accent);
        g.strokePath (pointer, juce::PathStrokeType (juce::jmax (2.2f, radius * 0.15f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    const auto cap = juce::PathStrokeType::rounded;
    const auto thickness = juce::jmax (2.5f, radius * 0.2f), track = radius - thickness * 0.5f;
    const auto arc = [&] (float a, float b, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, track, track, 0.0f, startAngle + (endAngle - startAngle) * juce::jmin (a, b), startAngle + (endAngle - startAngle) * juce::jmax (a, b), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, cap));
    };
    arc (0.0f, 1.0f, mix (0.2f));
    if (std::abs (position - from) > 0.002f)
        arc (from, position, accent);

    // A cap that stands up from the middle, brighter towards the top
    const auto top = juce::Rectangle<float> (radius * 1.34f, radius * 1.34f).withCentre (centre);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (top.expanded (0.6f).translated (0.0f, juce::jmax (1.2f, radius * 0.1f)));
    g.setGradientFill (juce::ColourGradient::vertical (mix (0.62f), mix (0.12f), top));
    g.fillEllipse (top);
    const auto face = top.reduced (juce::jmax (1.0f, radius * 0.07f));
    g.setGradientFill (juce::ColourGradient::vertical (mix (0.34f), mix (0.15f), face));
    g.fillEllipse (face);

    const auto angle = startAngle + (endAngle - startAngle) * position;
    juce::Path pointer;
    pointer.startNewSubPath (centre.getPointOnCircumference (radius * 0.2f, angle));
    pointer.lineTo (centre.getPointOnCircumference (radius * 0.52f, angle));
    g.setColour (ink);
    g.strokePath (pointer, juce::PathStrokeType (juce::jmax (1.8f, radius * 0.13f), juce::PathStrokeType::curved, cap));
}

void drawBar (juce::Graphics& g, juce::Rectangle<float> area, float from, float to)
{
    const auto corner = area.getHeight() * 0.5f;
    if (isMachine())
    {
        g.setColour (back);
        g.fillRoundedRectangle (area, corner);
    }
    else
        drawRim (g, area, mix (0.1f), 20.0f);
    const auto start = juce::jlimit (0.0f, 1.0f, juce::jmin (from, to)), end = juce::jlimit (0.0f, 1.0f, juce::jmax (from, to));
    const auto lit = juce::Rectangle<float>::leftTopRightBottom (area.getX() + start * area.getWidth(), area.getY(), area.getX() + end * area.getWidth(), area.getBottom());
    if (lit.getWidth() < 0.5f)
        return;
    g.setColour (accent);
    g.fillRoundedRectangle (lit.withWidth (juce::jmax (lit.getWidth(), area.getHeight())).constrainedWithin (area), corner);
}

void drawSkull (juce::Graphics& g, juce::Rectangle<float> area, float jawOpen)
{
    // On a grid of 40 by 48, with room under it for the jaw to drop
    static const auto head = juce::Drawable::parseSVGPath ("M20 1C8.5 1 1 8.8 1 18.5c0 6 2.8 10.3 7 13V35h24v-3.5c4.2-2.7 7-7 7-13C39 8.8 31.5 1 20 1Z");
    static const auto face = juce::Drawable::parseSVGPath ("M10 15l7 7M17 15l-7 7M23 15l7 7M30 15l-7 7M20 26v3");
    static const auto jaw = juce::Drawable::parseSVGPath ("M10 0h20v5c0 2-1 3-3 3H13c-2 0-3-1-3-3Z");
    const auto scale = juce::jmin (area.getWidth() / 40.0f, area.getHeight() / 48.0f);
    const auto place = juce::AffineTransform::scale (scale).translated (area.getCentreX() - 20.0f * scale, area.getCentreY() - 23.0f * scale);
    g.setColour (ink);
    g.fillPath (head, place);
    g.fillPath (jaw, juce::AffineTransform::translation (0.0f, 36.0f + 3.0f * juce::jlimit (0.0f, 1.0f, jawOpen)).followedBy (place));
    g.setColour (back);
    g.strokePath (face, juce::PathStrokeType (3.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded), place);
}

void setLit (juce::Button& button, bool lit)
{
    if ((bool) button.getProperties()["lit"] == lit)
        return;
    button.getProperties().set ("lit", lit);
    button.repaint();
}

void setIcon (juce::Button& button, const juce::String& name)
{
    if (button.getProperties()["icon"].toString() == name)
        return;
    button.getProperties().set ("icon", name);
    button.repaint();
}

void drawIcon (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, juce::Colour colour)
{
    // Drawn on a grid of 16 by 16
    const auto size = juce::jmin (area.getWidth(), area.getHeight());
    const auto box = area.withSizeKeepingCentre (size, size);
    juce::Path fill, lines;
    auto thickness = 1.8f;
    if (name == "play")          fill.addTriangle (3.5f, 1.5f, 14.0f, 8.0f, 3.5f, 14.5f);
    else if (name == "pause")    { fill.addRoundedRectangle (3.0f, 2.0f, 3.8f, 12.0f, 1.0f); fill.addRoundedRectangle (9.2f, 2.0f, 3.8f, 12.0f, 1.0f); }
    else if (name == "stop")     fill.addRoundedRectangle (2.5f, 2.5f, 11.0f, 11.0f, 1.5f);
    else if (name == "record")   fill.addEllipse (2.0f, 2.0f, 12.0f, 12.0f);
    else if (name == "prev")     { lines.startNewSubPath (10.0f, 3.0f); lines.lineTo (5.0f, 8.0f); lines.lineTo (10.0f, 13.0f); }
    else if (name == "next")     { lines.startNewSubPath (6.0f, 3.0f); lines.lineTo (11.0f, 8.0f); lines.lineTo (6.0f, 13.0f); }
    else if (name == "down")     { lines.startNewSubPath (3.5f, 6.0f); lines.lineTo (8.0f, 10.5f); lines.lineTo (12.5f, 6.0f); }
    else if (name == "up")       { lines.startNewSubPath (3.5f, 10.5f); lines.lineTo (8.0f, 6.0f); lines.lineTo (12.5f, 10.5f); }
    else if (name == "drag")
    {
        lines.startNewSubPath (8.0f, 3.0f); lines.lineTo (8.0f, 13.0f); lines.startNewSubPath (3.0f, 8.0f); lines.lineTo (13.0f, 8.0f);
        fill.addTriangle (8.0f, 0.2f, 10.6f, 3.6f, 5.4f, 3.6f); fill.addTriangle (8.0f, 15.8f, 10.6f, 12.4f, 5.4f, 12.4f);
        fill.addTriangle (0.2f, 8.0f, 3.6f, 5.4f, 3.6f, 10.6f); fill.addTriangle (15.8f, 8.0f, 12.4f, 5.4f, 12.4f, 10.6f);
        thickness = 1.5f;
    }
    else if (name == "close")    { lines.startNewSubPath (3.5f, 3.5f); lines.lineTo (12.5f, 12.5f); lines.startNewSubPath (12.5f, 3.5f); lines.lineTo (3.5f, 12.5f); }
    else if (name == "tick")     { lines.startNewSubPath (3.0f, 8.5f); lines.lineTo (6.5f, 12.0f); lines.lineTo (13.0f, 4.5f); thickness = 2.4f; }
    else if (name == "plus")     { lines.startNewSubPath (8.0f, 2.5f); lines.lineTo (8.0f, 13.5f); lines.startNewSubPath (2.5f, 8.0f); lines.lineTo (13.5f, 8.0f); }
    else if (name == "more")     for (const auto x : { 3.0f, 8.0f, 13.0f }) fill.addEllipse (x - 1.5f, 6.5f, 3.0f, 3.0f);
    else if (name == "fill")     lines.addRoundedRectangle (2.5f, 2.5f, 11.0f, 11.0f, 1.5f);
    else if (name == "restore")  { lines.addRoundedRectangle (2.0f, 5.0f, 9.0f, 9.0f, 1.0f); lines.startNewSubPath (5.0f, 2.5f); lines.lineTo (13.5f, 2.5f); lines.lineTo (13.5f, 11.0f); }
    else if (name == "undo" || name == "redo")
    {
        lines.addCentredArc (8.0f, 9.0f, 5.0f, 5.0f, 0.0f, -1.3f, 2.4f, true);
        fill.addTriangle (0.3f, 8.0f, 6.2f, 8.4f, 3.2f, 3.4f);
        if (name == "redo")
            for (auto* p : { &fill, &lines })
                p->applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, 8.0f, 8.0f));
    }
    else if (name == "metronome")
    {
        lines.startNewSubPath (5.8f, 2.0f); lines.lineTo (10.2f, 2.0f); lines.lineTo (13.0f, 14.0f); lines.lineTo (3.0f, 14.0f); lines.closeSubPath();
        lines.startNewSubPath (8.0f, 11.0f); lines.lineTo (13.0f, 3.5f);
        thickness = 1.5f;
    }
    else if (name == "heart")
    {
        fill.startNewSubPath (8.0f, 14.2f);
        fill.cubicTo (3.6f, 10.8f, 1.0f, 8.4f, 1.0f, 5.5f);
        fill.cubicTo (1.0f, 1.4f, 6.2f, 0.7f, 8.0f, 4.2f);
        fill.cubicTo (9.8f, 0.7f, 15.0f, 1.4f, 15.0f, 5.5f);
        fill.cubicTo (15.0f, 8.4f, 12.4f, 10.8f, 8.0f, 14.2f);
        fill.closeSubPath();
    }
    else if (name == "stream")
    {
        fill.addEllipse (6.2f, 6.2f, 3.6f, 3.6f);
        for (const auto r : { 4.4f, 7.0f })
            for (const auto side : { 0.0f, juce::MathConstants<float>::pi })
                lines.addCentredArc (8.0f, 8.0f, r, r, side, 0.8f, 2.34f, true);
        thickness = 1.5f;
    }
    else if (name == "save")
    {
        lines.startNewSubPath (8.0f, 2.0f); lines.lineTo (8.0f, 10.0f); lines.startNewSubPath (4.5f, 6.8f); lines.lineTo (8.0f, 10.3f); lines.lineTo (11.5f, 6.8f);
        lines.startNewSubPath (2.5f, 11.0f); lines.lineTo (2.5f, 13.8f); lines.lineTo (13.5f, 13.8f); lines.lineTo (13.5f, 11.0f);
    }
    else if (name == "edit")
    {
        lines.startNewSubPath (11.0f, 2.6f); lines.lineTo (13.4f, 5.0f); lines.lineTo (5.6f, 12.8f); lines.lineTo (2.6f, 13.4f); lines.lineTo (3.2f, 10.4f); lines.closeSubPath();
        thickness = 1.5f;
    }
    else if (name == "power")
    {
        lines.addCentredArc (8.0f, 8.8f, 5.2f, 5.2f, 0.0f, 0.7f, 5.58f, true);
        lines.startNewSubPath (8.0f, 1.8f); lines.lineTo (8.0f, 7.5f);
    }

    const auto place = juce::AffineTransform::scale (size / 16.0f).translated (box.getX(), box.getY());
    g.setColour (colour);
    if (! fill.isEmpty())
        g.fillPath (fill, place);
    if (! lines.isEmpty())
        g.strokePath (lines, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    if (back == juce::Colour())
        apply ({});
    refresh();
}

void LookAndFeel::refresh()
{
    setColourScheme (ColourScheme { plate, back, plate, low, ink, accent, onAccent, accent, ink });
    setColour (juce::ResizableWindow::backgroundColourId, back);
    setColour (juce::TextButton::buttonColourId, back);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, onAccent);
    setColour (juce::PopupMenu::backgroundColourId, plate);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, onAccent);
    setColour (juce::ComboBox::textColourId, screenInk);
    setColour (juce::ComboBox::backgroundColourId, back);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::Label::textWhenEditingColourId, ink);
    setColour (juce::ListBox::backgroundColourId, back);
    setColour (juce::ListBox::textColourId, ink);
    setColour (juce::ListBox::outlineColourId, low);
    setColour (juce::AlertWindow::backgroundColourId, plate);
    setColour (juce::AlertWindow::textColourId, ink);
    setColour (juce::AlertWindow::outlineColourId, line);
    setColour (juce::ProgressBar::backgroundColourId, low);
    setColour (juce::ProgressBar::foregroundColourId, accent);
    setColour (juce::TextEditor::backgroundColourId, back);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::highlightColourId, accent);
    setColour (juce::TextEditor::highlightedTextColourId, onAccent);
    setColour (juce::ScrollBar::thumbColourId, low);
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::TooltipWindow::backgroundColourId, back);
    setColour (juce::TooltipWindow::textColourId, ink);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int height)    { return heading (juce::jmin (21.0f, (float) height * 0.62f)); }
juce::Font LookAndFeel::getPopupMenuFont()                                   { return typed (16.0f); }
juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox&)                    { return lettered (isMachine() ? 15.0f : 16.5f); }
juce::Font LookAndFeel::getLabelFont (juce::Label&)                          { return heading (16.5f); }

void LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto words = drawKey (g, Key::screen, juce::Rectangle<int> (width, height).toFloat(), false, box.isEnabled() && box.isMouseOver (true));
    drawIcon (g, "down", juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ (float) width - 13.0f, (float) height * 0.5f }), box.isEnabled() ? words : mid);
}

static bool isLit (const juce::Button& button)    { return button.getToggleState() || (bool) button.getProperties()["lit"]; }
static Key getKind (const juce::Button& button)   { return (Key) (int) button.getProperties()["kind"]; }
// The one to press first on its screen
static bool isPrimary (const juce::Button& b)     { return (b.getProperties()["go"] || getKind (b) == Key::play) && ! isLit (b) && b.isEnabled(); }

// Going down when it's pressed
static juce::Rectangle<float> getFace (const juce::Button& button, bool down)
{
    const auto area = button.getLocalBounds().toFloat();
    return down && button.isEnabled() ? area.withTrimmedTop (1.5f) : area;
}

static void drawMachineText (juce::Graphics& g, juce::TextButton& button, const juce::String& icon, const juce::Font& usual, bool over, bool down)
{
    const auto kind = getKind (button);
    const auto on = isLit (button);
    auto colour = kind == Key::action ? (on ? onAccent : onInk) : kind == Key::name || kind == Key::solo ? (on ? onInk : kind == Key::solo && ! over ? mid : ink)
                : kind == Key::toggle ? (on || over ? ink : mid) : kind == Key::mute ? (on ? onAccent : over ? ink : mid)
                : kind == Key::screen ? screenInk : kind == Key::stop && ! on ? ink : onAccent;
    if (button.getProperties()["go"] && ! on)
    {
        // As dark or as bright a red as it takes to read it
        colour = accent.interpolatedWith (juce::Colours::black, 0.3f);
        if (getContrast (colour, ink) < 4.0f)
            colour = getContrast (accent, ink) >= 3.5f ? accent : onInk;
    }
    colour = colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.45f);

    // On the face of the key, above its lip
    auto area = getFace (button, down).withTrimmedBottom (kind == Key::screen ? 0.0f : juce::jlimit (1.0f, 4.0f, (float) button.getHeight() * 0.12f));
    if (icon.isNotEmpty())
    {
        const auto size = juce::jlimit (9.0f, 18.0f, juce::jmin (area.getWidth(), area.getHeight()) * 0.5f);
        drawIcon (g, icon, juce::Rectangle<float> (size, size).withCentre (area.getCentre()), colour);
    }
    const auto font = kind == Key::screen ? lettered (juce::jmin (16.0f, (float) button.getHeight() * 0.56f)) : usual;
    const auto text = button.getButtonText();
    const auto wide = juce::GlyphArrangement::getStringWidth (font, text);
    if (kind == Key::toggle)
    {
        // A lamp beside its words, or along the top where there's no room for one
        if (icon.isEmpty() && wide * 0.78f + 18.0f <= area.getWidth())
        {
            auto both = area.withSizeKeepingCentre (juce::jmin (area.getWidth() - 6.0f, wide + 14.0f), area.getHeight());
            drawLamp (g, both.removeFromLeft (7.0f).getCentre(), 6.5f, on);
            g.setColour (colour);
            g.setFont (font);
            return g.drawFittedText (text, both.withTrimmedLeft (4.0f).expanded (1.5f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }
        else
        {
            const auto lamp = juce::Rectangle<float> (juce::jmin (12.0f, area.getWidth() * 0.4f), 2.5f).withCentre ({ area.getCentreX(), area.getY() + 4.0f });
            g.setColour (on ? accent : back.interpolatedWith (accent, 0.3f));
            g.fillRoundedRectangle (lamp, 1.2f);
            area = area.withTrimmedTop (4.0f);
        }
    }
    if (icon.isNotEmpty())
        return;
    g.setColour (colour);
    g.setFont (font);
    g.drawFittedText (text, area.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down)
{
    if (isMachine())
    {
        drawKey (g, getKind (button), getFace (button, down), isLit (button), over && button.isEnabled(), (bool) button.getProperties()["quiet"], 5.0f, button.isEnabled() ? 1.0f : 0.4f);
        return;
    }
    if (isPrimary (button) && ! down)
        return drawFace (g, button.getLocalBounds().toFloat(), over ? ink.interpolatedWith (accent, 0.18f) : ink.interpolatedWith (back, 0.1f), 5.0f, button.isEnabled() ? 1.0f : 0.35f);
    drawKey (g, getKind (button), button.getLocalBounds().toFloat(), isLit (button) || (down && button.isEnabled()), over && button.isEnabled(), (bool) button.getProperties()["quiet"], 5.0f, button.isEnabled() ? 1.0f : 0.4f);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool over, bool down)
{
    const auto text = button.getButtonText();
    const auto colour = (isLit (button) || (down && button.isEnabled()) ? onAccent : isPrimary (button) ? onInk : ink).withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.45f);
    auto icon = button.getProperties()["icon"].toString();
    if (icon.isEmpty())
        icon = text == "<" ? "prev" : text == ">" ? "next" : text == "X" ? "close" : text == "..." ? "more" : text == "+" ? "plus" : "";
    if (isMachine())
        return drawMachineText (g, button, icon, getTextButtonFont (button, button.getHeight()), over && button.isEnabled(), down);
    const auto isRaised = getKind (button) != Key::screen && ! isLit (button) && ! down;
    const auto face = button.getLocalBounds().withTrimmedBottom (isRaised ? 2 : 0);          // above its lip
    if (icon.isNotEmpty())
    {
        const auto size = juce::jlimit (9.0f, 18.0f, (float) juce::jmin (button.getWidth(), button.getHeight()) * 0.48f);
        return drawIcon (g, icon, juce::Rectangle<float> (size, size).withCentre (face.toFloat().getCentre()), colour);
    }
    g.setColour (colour);
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.drawFittedText (text, face.reduced (4, 0), juce::Justification::centred, 1, 0.7f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (plate);
    g.setColour (line);
    g.drawRect (juce::Rectangle<int> (width, height).toFloat(), stroke);
}

void LookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                     const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour (low);
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 1));
        return;
    }
    auto r = area.reduced (4, 1);
    const auto lit = isHighlighted && isActive;
    if (lit)
    {
        g.setColour (accent);
        g.fillRoundedRectangle (r.toFloat(), round (r.toFloat(), 4.0f));
    }
    const auto colour = (lit ? onAccent : ink).withMultipliedAlpha (isActive ? 1.0f : 0.45f);
    const auto mark = r.removeFromLeft (24).toFloat();
    if (isTicked)
        drawIcon (g, "tick", mark.withSizeKeepingCentre (11.0f, 11.0f), lit ? onAccent : accent);
    if (hasSubMenu)
        drawIcon (g, "next", r.removeFromRight (20).toFloat().withSizeKeepingCentre (11.0f, 11.0f), colour);
    r.removeFromRight (8);
    g.setColour (colour);
    g.setFont (getPopupMenuFont());
    g.drawFittedText (text, r, juce::Justification::centredLeft, 1, 0.85f);
    if (shortcut.isNotEmpty())
    {
        g.setColour (colour.withMultipliedAlpha (0.7f));
        g.drawText (shortcut, r, juce::Justification::centredRight);
    }
}

void LookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& text)
{
    g.setColour (mid);
    g.setFont (heading (15.0f));
    g.drawFittedText (text, area.reduced (12, 0), juce::Justification::centredLeft, 1);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (stroke * 0.5f);
    g.setColour (back);
    g.fillRoundedRectangle (area, round (area, 5.0f));
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (stroke * 0.5f);
    g.setColour (editor.hasKeyboardFocus (true) ? accent : low);
    g.drawRoundedRectangle (area, round (area, 5.0f), stroke);
}

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical, int start, int size, bool over, bool down)
{
    if (size <= 0)
        return;
    auto thumb = (isVertical ? juce::Rectangle<int> (x, start, width, size) : juce::Rectangle<int> (start, y, size, height)).toFloat();
    thumb = isVertical ? thumb.withSizeKeepingCentre (juce::jmin (7.0f, thumb.getWidth()), thumb.getHeight() - 2.0f) : thumb.withSizeKeepingCentre (thumb.getWidth() - 2.0f, juce::jmin (7.0f, thumb.getHeight()));
    g.setColour (down ? accent : over ? ink : low);
    g.fillRoundedRectangle (thumb, round (thumb, 3.5f));
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool over, bool)
{
    // Something that's switched on and off has a lamp. A choice with words has a box to tick.
    const auto fade = button.isEnabled() ? 1.0f : 0.4f;
    const auto on = button.getToggleState();
    over = over && button.isEnabled();
    const auto box = juce::Rectangle<float> (18.0f, 18.0f).withCentre ({ 11.0f, (float) button.getHeight() * 0.5f });
    if (button.getProperties()["chip"] && isMachine())
    {
        if (on || over)
            drawKey (g, Key::toggle, button.getLocalBounds().toFloat(), on, over);
        drawLamp (g, { 9.0f, (float) button.getHeight() * 0.5f - 1.0f }, 6.0f, on);
        g.setColour (ink);
        g.setFont (heading (16.0f));
        return g.drawFittedText (button.getButtonText(), button.getLocalBounds().withTrimmedLeft (16).withTrimmedRight (1).withTrimmedBottom (2), juce::Justification::centredLeft, 1, 0.7f);
    }
    if (button.getProperties()["chip"])
    {
        // An effect that's in use or not
        g.setColour (on || over ? drawKey (g, button.getLocalBounds().toFloat(), on, over, true) : ink);
        g.setFont (heading (16.0f));
        return g.drawFittedText (button.getButtonText(), button.getLocalBounds().withTrimmedLeft (8).withTrimmedRight (4), juce::Justification::centredLeft, 1, 0.7f);
    }
    if (button.getButtonText().isEmpty())
    {
        const auto power = box.expanded (2.0f);
        return drawIcon (g, "power", power.reduced (5.5f), drawKey (g, Key::mute, power, on, over, false, 9.0f, fade).withMultipliedAlpha (fade));
    }
    const auto mark = drawKey (g, Key::mute, box, on, over, false, 3.2f, fade);
    if (on)
        drawIcon (g, "tick", box.reduced (4.0f), mark.withMultipliedAlpha (fade));

    g.setColour (ink.withMultipliedAlpha (fade));
    g.setFont (heading (18.0f));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().withTrimmedLeft (30), juce::Justification::centredLeft, 1, 0.6f);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                                    float endAngle, juce::Slider& slider)
{
    // Small ones may have their name under them
    auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    if (const auto label = slider.getProperties()["letter"].toString(); label.isNotEmpty())
    {
        g.setColour (slider.isMouseOverOrDragging() ? accent : ink);
        g.setFont (heading (12.0f));
        const auto lines = juce::StringArray::fromLines (label);
        for (int i = lines.size(); --i >= 0;)
            g.drawText (lines[i], area.removeFromBottom (11.0f), juce::Justification::centred, false);
    }
    const auto radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 1.0f;
    drawKnob (g, area.getCentre(), radius, position, slider.getMinimum() == -slider.getMaximum() ? 0.5f : 0.0f, startAngle, endAngle);
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minimum,
                                    float maximum, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    juce::ignoreUnused (minimum, maximum);
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto drawCap = [&] (juce::Rectangle<float> cap)
    {
        if (isMachine())
        {
            // White, with a line across where it's set to
            const auto upright = style == juce::Slider::LinearVertical;
            cap = upright ? cap.expanded (0.0f, 3.5f) : cap.expanded (1.0f, 0.0f);
            drawRaised (g, cap, ink.interpolatedWith (juce::Colours::white, 0.3f), 2.6f);
            g.setColour (onInk);
            return g.fillRect (upright ? cap.withSizeKeepingCentre (cap.getWidth(), 2.4f).translated (0.0f, -1.0f) : cap.withSizeKeepingCentre (2.0f, cap.getHeight() - 3.0f).translated (0.0f, -1.0f));
        }
        const auto upright = style == juce::Slider::LinearVertical;
        cap = upright ? cap.expanded (0.0f, 3.5f) : cap.expanded (1.5f, 0.0f);
        drawFace (g, cap, accent, 2.6f);
        g.setColour (onAccent.withAlpha (0.9f));
        g.fillRect (upright ? cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 1.6f).translated (0.0f, -1.0f) : cap.withSizeKeepingCentre (1.6f, cap.getHeight() - 7.0f).translated (0.0f, -1.0f));
    };
    if (style != juce::Slider::LinearVertical)
    {
        const auto along = (position - area.getX()) / juce::jmax (1.0f, area.getWidth());
        drawBar (g, area.withSizeKeepingCentre (area.getWidth(), 5.0f), slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0 ? (float) slider.valueToProportionOfLength (0.0) : 0.0f, along);
        return drawCap (juce::Rectangle<float> (9.0f, 18.0f).withCentre ({ position, area.getCentreY() }));
    }

    const auto centre = area.getCentreX();
    drawGroove (g, { centre - 2.5f, area.getY(), 5.0f, area.getHeight() }, isMachine() ? back : mix (0.12f), 2.0f);
    drawCap (juce::Rectangle<float> (juce::jmin (28.0f, area.getWidth()), 11.0f).withCentre ({ centre, position }));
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
                g.fillAll (down || kind == juce::DocumentWindow::closeButton ? accent : dim);
            g.setColour (down || (over && kind == juce::DocumentWindow::closeButton) ? onAccent : over ? ink : mid);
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
    g.fillAll (back);
    g.setColour (active ? ink : mid);
    g.setFont (heading (18.0f));
    g.drawText (window.getName(), textX + 12, 0, textWidth - 12, height, juce::Justification::centredLeft);
    juce::ignoreUnused (width);
}

void LookAndFeel::drawResizableWindowBorder (juce::Graphics& g, int width, int height, const juce::BorderSize<int>& border, juce::ResizableWindow&)
{
    if (border.isEmpty())
        return;
    const juce::Graphics::ScopedSaveState whole (g);      // the title is drawn next, with the same g
    g.excludeClipRegion (border.subtractedFrom (juce::Rectangle<int> (width, height)));
    g.fillAll (back);
    g.setColour (low);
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

void keepGraphicsLoaded()
{
    // JUCE unloads Direct3D whenever nothing's using it, and Windows can lock up for good while that happens as it's also starting. Something
    // that's always there, never deleted even at the end, means it's only ever loaded once.
    [[maybe_unused]] static const auto* always = new juce::Image (juce::Image::ARGB, 1, 1, true, juce::NativeImageType());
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
