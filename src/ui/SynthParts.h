#pragma once

#include "PatternArt.h"
#include "engine/Synth.h"

namespace deadbeat
{

// The patch on show, what its newest note is doing, and how to change it. The knobs and pictures below all share one.
struct SynthFace
{
    SynthPatch patch;
    std::function<void (std::function<void (SynthPatch&)>)> onEdit;

    bool sounding = false;
    std::array<float, param::count> live {};         // where links have moved each knob; the knob's own value when silent
    std::array<float, param::numEnvs> envs {};       // see SynthScope
    std::array<float, param::numLfos> lfos {};

    int armed = -1;                                  // a source waiting for a knob to be picked
    std::function<void()> onArm;
    std::function<void (int param)> onAutomate;

    void read (const SynthScope&);
    void arm (int source)                            { armed = source; if (onArm) onArm(); }
    void link (int target);                          // the armed source to a knob
    void set (int param, float value)                { onEdit ([=] (SynthPatch& p) { p.values[(size_t) param] = value; }); }
};

// A knob with its name and value. A ring outside it shows how far links can move it, and a dot where it is right now.
class SynthKnob final : public juce::Slider
{
public:
    static constexpr int width = 56, height = 70;

    SynthKnob (SynthFace&, int param);
    void setParam (int);
    int getParam() const    { return index; }
    void refresh();                                  // after the patch has changed
    void animate();                                  // repaints if the dot has moved

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::String getTextFromValue (double) override;

private:
    SynthFace& face;
    int index;
    bool linking = false;
    float shown = -1.0f;
};

// An oscillator's wavetable, drawn as a stack of waves with the current one in white. Dragging moves through the table.
class WavePicture final : public juce::Component
{
public:
    WavePicture (SynthFace&, int osc);
    void refresh();
    void animate();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    juce::Path getWave (float place, float warp) const;

    SynthFace& face;
    int osc;
    juce::Image stack;                               // the waves behind, which only change with the table, warp or size. None after a change of table.
    std::tuple<int, float, int, int, float> drawn;
    WavetablePtr waves;
    std::pair<int, juce::String> wavesFrom { -1, {} };
    std::pair<float, float> shown;
    float grabbed = 0.0f;
};

class FilterPicture final : public juce::Component
{
public:
    explicit FilterPicture (SynthFace&);
    void setFilter (int);
    void animate();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent& e) override    { mouseDown (e); }

private:
    SynthFace& face;
    int index = 0;
    std::pair<float, float> shown;
};

class EnvelopePicture final : public juce::Component
{
public:
    explicit EnvelopePicture (SynthFace&);
    void setEnvelope (int);
    void animate();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    struct Shape { float attack, decay, hold, release, sustain, top, bottom; };   // x, and the last three y
    Shape getShape() const;

    SynthFace& face;
    int index = 0, grabbed = 0;
    float shown = -1.0f;
};

class LfoPicture final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LfoPicture (SynthFace&);
    void setLfo (int);
    void animate();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override    { grabbed = -1; }

private:
    juce::Point<float> toScreen (LfoShape::Point) const;
    LfoShape::Point fromScreen (juce::Point<float>) const;

    SynthFace& face;
    int index = 0, grabbed = -1;
    float shown = -1.0f;
};

// Links a source to a knob: drag this onto one, or click this and then the knob.
class LinkButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    LinkButton (SynthFace&, int source, const juce::String& text);
    void setSource (int, const juce::String& text);

    std::function<void (juce::Point<int> screen)> onDrag;      // while being dragged
    std::function<void (juce::Point<int> screen)> onDrop;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    SynthFace& face;
    int source;
    juce::String text;
    bool wasArmed = false, dragging = false;
};

} // namespace deadbeat
