#pragma once

#include "Song.h"

namespace deadbeat
{

// A ready-made beat. Each drum is written out a step at a time: . for nothing, x for a hit, and 2 to 4 for a roll. Its grid follows from how many steps there are to a bar.
struct DrumPattern
{
    const char* name;
    int bars;
    std::array<const char*, numPads> rows;                // Kick, Snare, Clap, Hat, Open hat, Perc

    std::array<DrumRow, numPads> getRows() const;
    void putInto (Pattern&) const;                        // over again until the pattern's full
};

struct DrumGenre
{
    const char* name;
    std::vector<DrumPattern> patterns;
    static const std::vector<DrumGenre>& all();
};

// Every one of them in a single row, genre by genre
struct DrumChoice
{
    const DrumGenre* genre;
    const DrumPattern* pattern;
    std::array<DrumRow, numPads> rows;
    juce::String getName() const                          { return juce::String (genre->name) + ": " + pattern->name; }
    static const std::vector<DrumChoice>& all();
    static int find (const Pattern&);                     // the one it plays, or -1
};

// A new beat as long as the old one: parts of a few from one genre that go together, with some hits of its own
void randomize (Pattern&, juce::Random&);

} // namespace deadbeat
