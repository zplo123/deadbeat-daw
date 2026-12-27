#pragma once

#include "ParamSlider.h"
#include "engine/Effects.h"
#include <optional>

namespace deadbeat
{

// The curve of one shaper, drawn over the sound going through it. Click to add a point, drag a point to move it or a line to
// bend it, drag over empty space to pick several, and double-click a point to remove it.
class ShaperCurve final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum Pen { points, steps, down, up, arch, numPens };

    ShaperCurve();

    std::function<void (const ShaperWave&)> onChange;
    int grid = 16;                                        // parts of a turn
    bool snap = true;
    int pen = points;

    void show (const ShaperWave&, ShaperKind, int lane, int band, double beats, double reach);     // reach is how far down the picture goes back in time, in turns
    void show (const ShaperScope*);                       // what it's doing now. Null stops the picture moving.
    bool removeChosen();                                  // returns whether there was anything to remove

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override    { over = -1; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override;

    juce::Point<float> toScreen (float x, float y) const;

private:
    enum class Doing { nothing, moving, bending, picking, drawing };

    juce::Rectangle<float> getPlot() const               { return getLocalBounds().toFloat().reduced (8.0f, 10.0f); }
    ShaperWave::Point fromScreen (juce::Point<float>) const;
    float getSnapped (float x, bool turned) const;        // turned swaps between snapping and not
    int findPoint (juce::Point<float>) const;             // -1 for none
    int findLine (juce::Point<float>) const;              // the point it starts from, or -1
    void draw (juce::Point<float>);
    void showPointMenu (int point);
    void change()                                         { onChange (wave); repaint(); }

    ShaperWave wave, before;
    ShaperKind kind = ShaperKind::volume;
    int lane = 0, band = 1, over = -1, grabbed = -1;
    std::vector<bool> chosen;
    double beats = 4.0, reach = 1.0;
    Doing doing = Doing::nothing;
    bool moved = false;
    juce::Point<float> from;
    juce::Rectangle<float> picked;
    std::array<float, ShaperScope::size> in {}, out {};
    float place = -1.0f, height = 0.0f;
};

// The whole shaper: a row of shapers the sound goes through, the chosen one's curve, and its knobs.
class ShaperView final : public juce::Component
{
public:
    ShaperView();
    ~ShaperView() override;

    std::function<void (std::function<void (ShaperSettings&)>)> onEdit;
    std::function<void (float)> onMix;
    std::function<void()> onSwitch, onClose, onAutomateMix;

    void show (const EffectSettings&, const juce::String& where);
    void update (const ShaperScope*);
    bool handleKey (const juce::KeyPress&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Chip;

    const ShaperUnit* getUnit() const                     { return settings.find (chosen); }
    void editUnit (std::function<void (ShaperUnit&)>);
    void editWave (std::function<void (ShaperWave&)>);
    void choose (ShaperKind);
    void add (ShaperKind);
    void move (ShaperKind, int newIndex);
    void refresh();
    void buildKnobs();
    ParamSlider& addKnob (const EffectParam&, float value, const juce::String& help, std::function<void (ShaperUnit&, float)>);
    void setSplit (bool low, float hz);
    void showAddMenu();
    void showPresetMenu();
    void usePreset (const juce::String& name);
    void stepPreset (int by);
    juce::String findPreset() const;                      // the one these settings are, or nothing
    void showShapeMenu();
    void showEditMenu();
    void showLengthMenu();
    void showRestartMenu();
    void showChipMenu (ShaperKind);

    ShaperSettings settings;
    ShaperKind chosen = ShaperKind::volume;
    int band = ShaperUnit::middle, lane = 0;
    std::uint32_t effect = 0;
    juce::String title, lastPreset;

    std::vector<std::unique_ptr<Chip>> chips;
    juce::TextButton back { "< Mixer" }, presets { "Presets" }, previousPreset { "<" }, nextPreset { ">" }, adder { "+ Add shaper" };
    juce::ToggleButton power { "On" }, unitPower { "On" }, solo { "Solo" };
    std::unique_ptr<ParamSlider> mix;
    ShaperCurve curve;
    std::array<juce::TextButton, 2> lanes;
    std::array<juce::TextButton, 3> bandTabs { juce::TextButton ("Low"), juce::TextButton ("Mid"), juce::TextButton ("High") };
    std::array<juce::TextButton, ShaperCurve::numPens> pens { juce::TextButton ("Points"), juce::TextButton ("Steps"), juce::TextButton ("Down"), juce::TextButton ("Up"), juce::TextButton ("Arch") };
    juce::TextButton shapes { "Shapes" }, edit { "Edit" }, gridButton, snapButton { "Snap" }, length, half { "/2" }, twice { "x2" }, restart, once { "Play once" }, remove { "Remove" };
    std::unique_ptr<ParamSlider> smooth;
    struct Knob { std::unique_ptr<ParamSlider> slider; std::function<float (const ShaperUnit&)> read; };
    std::vector<Knob> knobs;
    ShaperWave held;                                      // as the slider that moves all of it was pressed
    float heldAt = 0.0f;
    juce::String built;                                   // what the knobs were last made for
    juce::Rectangle<int> plot, headline;
    bool wasShown = false;
};

} // namespace deadbeat
