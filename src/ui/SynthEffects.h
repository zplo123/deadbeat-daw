#pragma once

#include "EffectList.h"
#include "EffectView.h"
#include "EqView.h"
#include "engine/SynthPatch.h"

namespace deadbeat
{

// A synth sound's own effects, which are kept with it. They come before the ones on its mixer track.
class SynthEffects final : public juce::Component
{
public:
    static constexpr int most = 8;

    SynthEffects();
    ~SynthEffects() override;

    std::function<void (std::function<void (SynthPatch&)>)> onEdit;
    std::function<std::shared_ptr<const SoundScope> (std::uint32_t effect)> getSound;

    void show (const SynthPatch&);
    void setSong (double bpm, int key)      { tempo = bpm; songKey = key; }
    void update();                                                       // every frame

    // The ones that make sense on one sound, in groups
    static const std::vector<EffectGroup>& getChoices();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    const EffectSettings* find() const;
    void refresh();
    void edit (std::function<void (EffectSettings&)>);
    void move (std::uint32_t id, int to);

    std::vector<EffectSettings> effects;
    bool on = true;
    std::uint32_t chosen = 0, built = 0;
    double tempo = 120.0;
    int songKey = 0xfff;
    juce::Rectangle<int> column, panel;

    EffectList list { most };
    EffectPicker picker { getChoices() };
    bool browsing = false;                                               // choosing one to add
    juce::ToggleButton all, power;
    juce::TextButton add { "+ Add effect" }, removeButton { "Remove" };
    EffectView picture;
    EqView eq;
    std::vector<std::unique_ptr<ParamSlider>> knobs;
};

} // namespace deadbeat
