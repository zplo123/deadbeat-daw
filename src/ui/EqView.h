#pragma once

#include "ParamSlider.h"
#include "PatternArt.h"
#include "engine/DynamicEq.h"
#include <optional>

namespace deadbeat
{

// The Dynamic EQ's curve over the sound going through it. Drag a band to move it, turn the wheel over it for its width,
// double-click empty space to add one, or a band to take it out.
class EqPlot final : public juce::Component
{
public:
    enum { low = dyn::numBands, high, whole };             // what can be chosen besides the bands

    EqPlot();
    std::function<void (std::vector<std::pair<int, float>>)> onChange;
    std::function<void (int band)> onChoose;

    void show (const EffectValues&, int chosen);
    void show (const SoundScope*);                         // what it's doing now. Null stops the picture moving.

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override      { hover = {}; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Point<float> getPoint (int band) const;
    static bool isOn (const EffectValues&, int band);

private:
    static constexpr float range = 24.0f;                  // dB either way
    static constexpr int order = 12, size = 1 << order;

    float toX (double hz) const    { return (float) (std::log (hz / 20.0) / std::log (1000.0)) * (float) getWidth(); }
    double toHz (float x) const    { return 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) x / juce::jmax (1, getWidth()))); }
    float toY (double db) const    { return (0.5f - (float) db / (2.0f * range)) * (float) getHeight(); }
    int findBand (juce::Point<float>) const;               // -1 for none
    void change (std::vector<std::pair<int, float>>);
    void measure (const std::array<std::atomic<float>, SoundScope::size>&, const SoundScope&, std::vector<float>& levels);
    juce::Path trace (const std::vector<float>& levels) const;

    EffectValues values {};
    dyn::Moves moves {};
    int chosen = 1, over = -1, grabbed = -1;
    juce::Point<float> offset;
    std::optional<juce::Point<float>> hover;
    std::uint32_t seen = 0;
    double rate = 48000.0;
    juce::dsp::FFT fft { order };
    std::vector<float> work, before, after;                // the last two in dB, one for each part of the width
};

// The whole of it, in a window of its own
class EqView final : public juce::Component
{
public:
    EqView();
    ~EqView() override;

    std::function<void (std::vector<std::pair<int, float>>)> onChange;
    std::function<void (int param)> onAutomate;
    std::function<void()> onSwitch;

    void show (const EffectSettings&);
    void update (const SoundScope*);
    void paint (juce::Graphics& g) override                { g.fillAll (theme::plate); }
    void resized() override;

private:
    void choose (int band);
    void refresh();
    void build();
    bool isOn (int param) const                            { return values[(size_t) param] > 0.5f; }
    void flip (int param)                                  { onChange ({ { param, isOn (param) ? 0.0f : 1.0f } }); }

    EffectValues values {};
    std::uint32_t effect = 0;
    int chosen = 1, built = -1;
    EqPlot plot;
    juce::ToggleButton power;
    juce::TextButton linear { "Linear phase" }, match { "Match loudness" }, changes { "Changes only" }, channels;
    std::array<juce::TextButton, dyn::numBands + 3> tabs;
    juce::TextButton bandOn { "On" }, solo { "Solo" }, shape, moves { "Dynamics" }, when;
    struct Knob { int param; std::unique_ptr<ParamSlider> slider; };
    std::vector<Knob> knobs;
    std::unique_ptr<ParamSlider> output, mix;
};

} // namespace deadbeat
