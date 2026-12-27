#pragma once

#include "PatternArt.h"
#include "engine/Project.h"

namespace deadbeat
{

// Down the side of the playlist: everything the song plays, once each. The chosen one is pasted wherever a track is clicked.
class PatternPicker final : public juce::Component
{
public:
    static constexpr int width = 150;

    struct Choice
    {
        Pattern pattern;
        int length = 0;                                   // how long its clip is, which a pasted one starts out as too
        juce::String name, where;
        juce::Colour colour;
        bool operator== (const Choice&) const = default;
    };

    PatternPicker();
    ~PatternPicker() override;

    std::function<void (const Pattern& like, const juce::String& name)> onRename;
    std::function<void()> onPick;

    void setProject (const Project&, const ClipLook&);
    void clear();                                         // for another project
    void pick (const Choice*);                            // null for empty clips
    const Choice* getPicked() const                       { return picked ? &*picked : nullptr; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Card;

    std::vector<Choice> choices;
    std::optional<Choice> picked;                         // a copy, so it can still be pasted once its last clip is gone
    ClipLook look;
    std::vector<std::unique_ptr<Card>> cards;             // the first is for empty clips
    juce::Viewport viewport;
    juce::Component list;
};

} // namespace deadbeat
