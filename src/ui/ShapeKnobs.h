#pragma once

#include "ParamSlider.h"
#include "engine/SoundShape.h"

namespace deadbeat
{

// Knobs for shaping a sound, in named groups that fill as many rows as they need. Drums and recordings each have their own set.
class ShapeKnobs final : public juce::Component
{
public:
    static constexpr int own = 100;                       // numbers from here on aren't a SoundShape's
    struct Knob { int id; EffectParam param; };
    struct Group { const char* name; std::vector<Knob> knobs; };

    explicit ShapeKnobs (std::vector<Group>);
    static Knob shape (int param)       { return { param, SoundShape::get (param) }; }
    static std::vector<Knob> shapes (std::initializer_list<int> params);

    std::function<void (int id, float value)> onChange;

    void show (const SoundShape&);
    void set (int id, float value);                       // one of its own
    int getHeightFor (int width) const;                   // the least they need

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Box { juce::String name; std::vector<std::pair<int, std::unique_ptr<ParamSlider>>> sliders; juce::Rectangle<int> area; };
    std::vector<juce::Rectangle<int>> arrange (int width, int knobWidth) const;
    static int getRowHeight (int knobWidth)    { return knobWidth + 22; }

    static constexpr int least = 56, most = 104, gap = 6;    // how wide a knob is
    std::vector<Box> boxes;
};

// A row of switches: lit when on
class ShapeSwitches final : public juce::Component
{
public:
    explicit ShapeSwitches (std::vector<std::pair<int, juce::String>>);
    std::function<void (int id, bool on)> onChange;
    void set (int id, bool on);
    int getNeededWidth() const;
    void resized() override;

private:
    std::vector<std::pair<int, std::unique_ptr<juce::TextButton>>> buttons;
};

} // namespace deadbeat
