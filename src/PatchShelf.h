#pragma once

#include "engine/SynthPatch.h"

namespace deadbeat
{

// The built-in patches, then your own, which are small files in a folder.
class PatchShelf
{
public:
    static constexpr auto extension = ".deadpatch";

    explicit PatchShelf (juce::File folder);
    static juce::File getUsualFolder();                         // Documents\Deadbeat\Patches

    const std::vector<SynthPatch>& getPatches() const           { return patches; }
    int getNumBuiltIn() const                                   { return (int) SynthPatch::factory().size(); }
    int find (const juce::String& name) const;                  // -1 if it isn't here
    void refresh();                                             // picks up files added or taken away since

    void show() const                                           { folder.revealToUser(); }

    // Adds it, under a slightly different name if that one is taken. The name it got goes into the patch.
    juce::Result save (SynthPatch&);

private:
    juce::File folder;
    std::vector<SynthPatch> patches;
};

} // namespace deadbeat
