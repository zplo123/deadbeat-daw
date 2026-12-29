#pragma once

#include "PatternArt.h"
#include "engine/Effects.h"

namespace deadbeat
{

// A chain of effects, first at the top. Click one to work on it, drag it to change the order, and its lamp switches it off.
class EffectList final : public juce::Component
{
public:
    explicit EffectList (int most);
    ~EffectList() override;

    std::function<void (std::uint32_t id)> onChoose, onSwitch;
    std::function<void (std::uint32_t id)> onOpen;                            // clicked, once the mouse is let go
    std::function<void (std::uint32_t id, int to)> onMove;
    std::function<void (std::uint32_t id, juce::Component& at)> onMenu;      // right-clicked, if there's a menu

    void show (const std::vector<EffectSettings>&, std::uint32_t chosen, bool allOn = true);
    void resized() override;

private:
    struct Row;
    std::vector<EffectSettings> effects;
    std::uint32_t chosen = 0, held = 0;                                      // held is the one under the mouse
    bool allOn = true;
    juce::OwnedArray<Row> rows;
};

// Every effect there is to add, as a button each, under what they're for
class EffectPicker final : public juce::Component
{
public:
    explicit EffectPicker (const std::vector<EffectGroup>&);

    std::function<void (EffectType)> onPick;
    std::function<void()> onClose;
    void setCanClose (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    const std::vector<EffectGroup>& groups;
    juce::OwnedArray<juce::TextButton> buttons;                   // in the order of the groups
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> names;
    juce::TextButton closeButton { "X" };
};

} // namespace deadbeat
