#pragma once

#include "engine/Mixer.h"

namespace deadbeat
{

// Mixer presets: the effects on a track, in order, kept as small files in a folder.
class ChainShelf
{
public:
    static constexpr auto extension = ".deadmix";

    explicit ChainShelf (juce::File folder);
    static juce::File getUsualFolder();                         // Documents\Deadbeat\Mixer presets

    juce::StringArray getNames() const;                         // as they are now, in order
    std::optional<std::vector<EffectSettings>> load (const juce::String& name) const;     // nothing if it can't be read
    void show() const                                           { folder.revealToUser(); }

    // Never over another one: if the name is taken it gets a number. The name it got goes into name.
    juce::Result save (juce::String& name, const std::vector<EffectSettings>&) const;

private:
    juce::File folder;
};

} // namespace deadbeat
