#pragma once

#include "PatternArt.h"

namespace deadbeat
{

// The one place to edit anything: every sound down the side, and whatever was clicked beside them.
class EditorView final : public juce::Component
{
public:
    static constexpr int listWidth = 138;

    struct Sound
    {
        std::uint32_t track = 0;
        juce::String name, what;
        juce::Colour colour;
        bool plays = false, chosen = false;               // whether it plays in the part of the song that's being worked on
        bool operator== (const Sound&) const = default;
    };

    EditorView();
    ~EditorView() override;

    std::function<void (std::uint32_t track)> onChoose;
    std::function<void (std::uint32_t track, juce::Component& near)> onMenu;
    std::function<void()> onAdd, onStart;                  // onStart is for a sound with nothing to edit yet

    juce::TextButton addButton { "+ Add" };

    void setSounds (const std::vector<Sound>&);
    void show (juce::Component* main, juce::Component* side = nullptr, int sideWidth = 0);
    void showNothing (const juce::String& why, const juce::String& start, juce::Component* side = nullptr, int sideWidth = 0);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Row;

    std::vector<Sound> sounds;
    std::vector<std::unique_ptr<Row>> rows;
    juce::Viewport viewport;
    juce::Component list;
    juce::Component *main = nullptr, *side = nullptr;
    int sideWidth = 0;
    juce::String nothing;
    juce::Rectangle<int> middle;
    juce::TextButton startButton;
};

} // namespace deadbeat
