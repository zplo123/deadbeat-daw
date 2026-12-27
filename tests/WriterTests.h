#pragma once

#include "engine/Project.h"
#include "engine/Writer.h"
#include <set>

namespace deadbeat
{

// Every rule is checked over hundreds of pieces, in every key
struct WriterTests final : juce::UnitTest
{
    WriterTests() : UnitTest ("Writer") {}

    template <typename Fn>
    static void forMany (Fn&& fn)
    {
        for (int seed = 0; seed < 600; ++seed)
        {
            juce::Random random (seed);
            Song song;
            song.keyRoot = seed % 12;
            song.keyMinor = seed / 12 % 2 == 0;
            fn (song, random, std::array { 16, 32, 64, 128, 256 }[(size_t) (seed % 5)]);
        }
    }

    void runTest() override
    {
        beginTest ("Everything is in key, in its own range, and inside the clip");
        {
            auto wrong = 0, bad = 0, lowestBass = 127, highestBass = 0, lowestChord = 127, highestChord = 0, lowestTune = 127, highestTune = 0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto chords = w.makeProgression (steps, Writer::Feel::any);
                const auto look = [&] (const std::vector<Note>& notes, int& low, int& high)
                {
                    bad += notes.empty();
                    for (const auto& n : notes)
                    {
                        wrong += ! song.isInKey (n.pitch);
                        bad += n.start < 0 || n.length < 1 || n.start + n.length > steps || n.volume < 1 || n.volume > 100;
                        low = juce::jmin (low, n.pitch);
                        high = juce::jmax (high, n.pitch);
                    }
                };
                look (w.writeChords (chords, steps), lowestChord, highestChord);
                look (w.writeBass (chords, steps, Writer::Pace::any), lowestBass, highestBass);
                look (w.writeMelody (chords, steps, Writer::Pace::any), lowestTune, highestTune);
            });
            expectEquals (wrong, 0);
            expectEquals (bad, 0);
            logMessage ("    chords " + pitchName (lowestChord) + " to " + pitchName (highestChord) + ", bass " + pitchName (lowestBass) + " to " + pitchName (highestBass) + ", melody " + pitchName (lowestTune) + " to " + pitchName (highestTune));
            expect (lowestBass >= 24 && highestBass <= 55 && lowestChord >= 52 && highestChord <= 80 && lowestTune >= 67 && highestTune <= 87);
        }

        beginTest ("Chords fill the clip, never use the unstable one, and move smoothly");
        {
            auto wrong = 0, moves = 0;
            auto moved = 0.0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto chords = w.makeProgression (steps, Writer::Feel::any);
                auto end = 0;
                for (const auto& c : chords)
                {
                    wrong += c.start != end || c.degree == (song.keyMinor ? 1 : 6);
                    end = c.start + c.length;
                }
                wrong += end != steps;

                const auto notes = w.writeChords (chords, steps);
                std::vector<int> before;
                for (const auto& c : chords)
                {
                    std::vector<int> now;
                    for (const auto& n : notes)
                        if (n.start == c.start)
                            now.push_back (n.pitch);
                    std::sort (now.begin(), now.end());
                    wrong += now.size() < 3 || now.size() > 4 || now.back() - now.front() > 12;
                    for (size_t i = 0; i < juce::jmin (before.size(), now.size()); ++i, ++moves)
                        moved += std::abs (now[i] - before[i]);
                    before = now;
                }
            });
            expectEquals (wrong, 0);
            logMessage ("    each note moves " + juce::String (moved / moves, 2) + " semitones on average");
            expect (moved / moves < 2.6);
        }

        beginTest ("The chords it finds are the ones that were written");
        {
            auto right = 0, all = 0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto chords = w.makeProgression (steps, Writer::Feel::any);
                const auto found = w.findChords (w.writeChords (chords, steps), steps);
                for (int step = 0; step < steps; step += 8, ++all)
                {
                    const auto in = [step] (const Writer::Chords& list) { for (const auto& c : list) if (step >= c.start && step < c.start + c.length) return c.degree; return -1; };
                    right += in (chords) == in (found);
                }
            });
            logMessage ("    " + juce::String (100.0 * right / all, 1) + "% right");
            expect (right > all * 97 / 100);

            Song song;
            juce::Random random (1);
            Writer w (song, random);
            expect (w.findChords ({}, 64).empty());
            // C minor, then nothing, then G# major from bar 3
            const auto found = w.findChords ({ { 60, 0, 16, 80 }, { 63, 0, 16, 80 }, { 67, 0, 16, 80 }, { 56, 32, 16, 80 }, { 60, 32, 16, 80 }, { 63, 32, 16, 80 } }, 64);
            expectEquals (w.describe (found), juce::String ("Cm G#"));
            expect (found.size() == 2 && found[0].length == 32 && found[1] == Writer::Chord { 32, 32, 5 });
        }

        beginTest ("Basslines sit on the root when a chord changes, and play one note at a time");
        {
            auto wrong = 0, roots = 0, all = 0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto chords = w.makeProgression (steps, Writer::Feel::any);
                const auto bass = w.writeBass (chords, steps, Writer::Pace::any);
                std::vector<Note> triad;
                for (const auto& c : chords)
                {
                    const auto first = std::find_if (bass.begin(), bass.end(), [&] (const Note& n) { return n.start == c.start; });
                    wrong += first == bass.end() || ! w.isInChord (first->pitch, c.degree) || w.findChords ({ *first }, steps).front().degree != c.degree;
                }
                for (size_t i = 0; i < bass.size(); ++i, ++all)
                {
                    wrong += i > 0 && bass[i - 1].start + bass[i - 1].length > bass[i].start;
                    for (const auto& c : chords)
                        roots += bass[i].start >= c.start && bass[i].start < c.start + c.length && w.isInChord (bass[i].pitch, c.degree);
                }
            });
            expectEquals (wrong, 0);
            expect (roots > all * 85 / 100);
        }

        beginTest ("Melodies land on the chord on strong beats, mostly step, and come back to their idea");
        {
            auto wrong = 0, small = 0, all = 0, repeats = 0, songs = 0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto chords = w.makeProgression (steps, Writer::Feel::any);
                const auto tune = w.writeMelody (chords, steps, Writer::Pace::any);
                std::map<int, std::vector<int>> rhythm;
                for (size_t i = 0; i < tune.size(); ++i)
                {
                    const auto& n = tune[i];
                    rhythm[n.start / 16].push_back (n.start % 16);
                    wrong += i > 0 && tune[i - 1].start + tune[i - 1].length > n.start;
                    if (n.start % 8 == 0)
                        for (const auto& c : chords)
                            wrong += n.start >= c.start && n.start < c.start + c.length && ! w.isInChord (n.pitch, c.degree);
                    if (i > 0)
                    {
                        small += std::abs (n.pitch - tune[i - 1].pitch) <= 4;
                        ++all;
                    }
                }
                if (steps >= 64)
                {
                    ++songs;
                    repeats += rhythm[0] == rhythm[2];
                }
            });
            expectEquals (wrong, 0);
            logMessage ("    " + juce::String (100.0 * small / all, 0) + "% of moves are small");
            expect (small > all * 65 / 100);
            expectEquals (repeats, songs);
        }

        beginTest ("There are plenty of each, and a pace changes how many notes there are");
        {
            Song song;
            juce::Random random (5);
            Writer w (song, random);
            const auto key = [] (const std::vector<Note>& notes) { juce::String k; for (const auto& n : notes) k << n.pitch << "/" << n.start << "/" << n.length << " "; return k; };
            std::set<juce::String> chordSets, basses, tunes;
            std::array<int, 3> bassNotes {}, tuneNotes {};
            const Writer::Chords fixed { { 0, 16, 0 }, { 16, 16, 5 }, { 32, 16, 2 }, { 48, 16, 6 } };
            expectEquals (w.describe (fixed), juce::String ("Cm G# D# A#"));
            for (int i = 0; i < 300; ++i)
            {
                chordSets.insert (key (w.writeChords (w.makeProgression (64, Writer::Feel::any), 64)));
                basses.insert (key (w.writeBass (fixed, 64, Writer::Pace::any)));
                tunes.insert (key (w.writeMelody (fixed, 64, Writer::Pace::any)));
                for (int p = 0; p < 3; ++p)
                {
                    bassNotes[(size_t) p] += (int) w.writeBass (fixed, 64, (Writer::Pace) (p + 1)).size();
                    tuneNotes[(size_t) p] += (int) w.writeMelody (fixed, 64, (Writer::Pace) (p + 1)).size();
                }
            }
            logMessage ("    of 300: " + juce::String (chordSets.size()) + " different progressions, " + juce::String (basses.size()) + " basslines, " + juce::String (tunes.size()) + " melodies");
            expect (chordSets.size() > 100 && basses.size() > 40 && tunes.size() > 280);
            expect (bassNotes[0] < bassNotes[1] && bassNotes[1] < bassNotes[2] && tuneNotes[0] < tuneNotes[1] && tuneNotes[1] < tuneNotes[2]);
        }

        beginTest ("Who wrote a note is saved with it");
        {
            juce::TemporaryFile file { ".deadbeat" };
            auto p = Project::fresh();
            auto& notes = p.song.patterns[1].notes;
            notes = { { 60, 0, 4, 80 }, { 63, 4, 4, 80 } };
            notes[1].by = Note::By::melody;
            p.save (file.getFile());
            Project loaded;
            Project::load (file.getFile(), loaded);
            const auto& back = loaded.song.patterns[1].notes;
            expect (back.size() == 2 && back[0].by == Note::By::you && back[1].by == Note::By::melody);
        }
    }
};

} // namespace deadbeat
