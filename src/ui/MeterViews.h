#pragma once

#include "ParamSlider.h"
#include "PatternArt.h"
#include "engine/Loudness.h"
#include "engine/TonalBalance.h"
#include "engine/DynamicEq.h"

namespace deadbeat
{

// Holds a mix up against how others are balanced: four broad bands, or the whole curve, and how punchy the lows are
class TonalView final : public juce::Component
{
public:
    TonalView();
    ~TonalView() override;

    std::function<void (std::function<void (EffectSettings&)>)> onEdit;
    std::function<void()> onSwitch;

    void show (const EffectSettings&);
    void update (const SoundScope*);
    void paint (juce::Graphics&) override;
    void resized() override;

    void learn (const juce::String& name, const juce::Array<juce::File>&);      // makes a target from songs, and uses it
    bool isLearning() const                                { return learning; }

private:
    void set (int param, float value)                      { onEdit ([=] (EffectSettings& e) { e.values[(size_t) param] = value; }); }
    void showTargets();
    void pickSongs (bool folder);
    void drawBroad (juce::Graphics&, juce::Rectangle<float>);
    void drawFine (juce::Graphics&, juce::Rectangle<float>);
    void drawCrest (juce::Graphics&, juce::Rectangle<float>);
    juce::Rectangle<int> getColumn (int band) const;

    EffectValues values {};
    std::uint32_t effect = 0, seen = 0;
    TonalTarget target = TonalTarget::usual().front();
    TonalMeter meter;
    TonalCurve curve;                                      // lined up with the target
    std::vector<float> fresh;
    double rate = 0.0;
    bool learning = false;
    juce::TextButton targetButton, broad { "Broad" }, fine { "Fine" }, average, restart { "Reset" };
    std::array<juce::TextButton, TonalMeter::numBands> solo;
    juce::ToggleButton power;
    juce::Rectangle<int> plot, side;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions().withNumberOfThreads (1).withDesiredThreadPriority (juce::Thread::Priority::low) };
};

// How loud a song is, the way streaming services and TV measure it
class LoudnessView final : public juce::Component
{
public:
    LoudnessView();
    ~LoudnessView() override;

    std::function<void (std::function<void (EffectSettings&)>)> onEdit;
    std::function<void()> onSwitch;

    void show (const EffectSettings&);
    void update (std::shared_ptr<const LoudnessScope>);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void set (int param, float value)                      { onEdit ([=] (EffectSettings& e) { e.values[(size_t) param] = value; }); }
    void drawNumbers (juce::Graphics&, juce::Rectangle<int>);
    void drawHistory (juce::Graphics&, juce::Rectangle<float>);

    EffectValues values {};
    std::shared_ptr<const LoudnessScope> scope;
    std::uint32_t seen = 0;
    int still = 0;                                         // how many looks there's been nothing new
    juce::ToggleButton power;
    juce::TextButton targetButton, span, onPlay { "Restart on play" }, restart { "Reset" };
    std::unique_ptr<ParamSlider> level, ceiling;
    juce::Rectangle<int> numbers, history;
};

} // namespace deadbeat
