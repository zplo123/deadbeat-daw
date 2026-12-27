#pragma once

#include "Song.h"

namespace deadbeat
{

// Writes chords, basslines and melodies from rules of music theory and some luck.
// Everything stays in the song's key. Basslines and melodies follow the chords that are already there.
struct Writer
{
    enum class Feel { any, dark, sad, hopeful };                          // of the chords

    // How busy a bassline or a melody is
    enum class Pace { any, calm, medium, busy };

    // One chord of the key: 0 is the chord on the key's own note, 1 the one after it, and so on
    struct Chord
    {
        int start = 0, length = stepsPerBar, degree = 0;
        bool operator== (const Chord&) const = default;
    };
    using Chords = std::vector<Chord>;
    using Notes = std::vector<Note>;

    int root = 0;
    bool minor = true;
    juce::Random& random;

    Writer (const Song& song, juce::Random& r) : root (song.keyRoot), minor (song.keyMinor), random (r) {}

    Chords makeProgression (int steps, Feel);
    Chords findChords (const Notes& playing, int steps) const;            // the ones that fit best, or none if nothing plays
    Notes writeChords (const Chords&, int steps);
    Notes writeBass (const Chords&, int steps, Pace);
    Notes writeMelody (const Chords&, int steps, Pace);

    juce::String describe (const Chords&) const;                          // such as "Cm G# D# A#"
    bool isInChord (int pitch, int degree) const;

private:
    int pitchAt (int index) const;                                        // counting notes of the key up from the bottom
    int indexFrom (int lowest) const;                                     // the first of those at or above a pitch
    static int degreeOf (int index)                                       { return ((index % 7) + 7) % 7; }
    int getOdd() const                                                    { return minor ? 1 : 6; }       // the unstable chord every key has
    static const Chord& at (const Chords&, int step);
    template <typename List> const auto& pick (const List& list)          { return list[(size_t) random.nextInt ((int) std::size (list))]; }
};

} // namespace deadbeat
