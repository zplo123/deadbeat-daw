#pragma once

#include <juce_core/juce_core.h>

namespace deadbeat
{

// A folder of samples sorted as genre > type > pack, read from the folder names.
struct SampleLibrary
{
    enum Type { kicks, snares, claps, hats, percussion, cymbals, basses, fills, drumLoops, melodyLoops, oneShots, effects, vocals, other, numTypes };
    static const std::array<const char*, numTypes> typeNames;

    struct Sound
    {
        juce::String path, name, pack;
        juce::String title;           // what Deadbeat calls it, such as "House kick 10", or "Kick 10" in a kit. The file keeps its own name.
        juce::String searchText;      // lower case: genre, pack and name
        int genre = 0;
        Type type = other;
        juce::int64 bytes = 0;
    };

    struct Genre
    {
        juce::String name;
        bool hasDrums = false;        // a real genre, rather than a folder like FX or Vocals
        std::array<int, numTypes> counts {};

        bool isKit() const    { return name.trimCharactersAtEnd ("0123456789 ").endsWithIgnoreCase ("kit"); }     // one kit, such as Drumkit 1, rather than a genre
    };

    juce::File folder;
    std::vector<Genre> genres;        // real genres first
    std::vector<Sound> sounds;        // in order of genre, type, pack, then name

    // Reads the whole folder. Slow, so call it from a background thread.
    static std::shared_ptr<const SampleLibrary> scan (const juce::File& folder, const std::atomic<bool>& cancelled);

    const Sound* findPath (const juce::String& path) const;

    // What the drum machine offers: single kicks, snares, claps, hats and percussion.
    static bool isDrum (Type type)    { return type <= percussion; }

    // Sounds matching every word of the search. -1 means any genre, or any type of drum.
    std::vector<int> find (int genre, int type, const juce::String& search) const;

    // A random sound that suits a drum machine row, or null if the genre has none.
    const Sound* pickFor (int pad, int genre, juce::Random&) const;

    static Type typeForPad (int pad);

    // Drums kept in a folder beside the app, if there is one. Its name also marks their paths in projects.
    static constexpr auto bundledName = "Deadbeat Drums";
    static juce::File findBundledFolder();

    // A project remembers where the app was when it used a bundled drum. If that's gone, this finds the same drum in the
    // given folder. Any other path comes back as it was.
    static juce::String findMoved (const juce::String& path, const juce::File& bundled);

    // The bundled drum that a new drum machine starts with on this row.
    static juce::File getStarterDrum (int pad, const juce::File& bundled);
};

using LibraryPtr = std::shared_ptr<const SampleLibrary>;

} // namespace deadbeat
