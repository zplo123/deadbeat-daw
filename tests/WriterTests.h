#pragma once

#include "engine/Project.h"
#include "engine/Writer.h"
#include <map>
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

    // How well notes point to a key, from how long each note of the scale is heard. The weights are Krumhansl and Kessler's, from asking listeners.
    static int findKey (const std::vector<Note>& notes)
    {
        constexpr std::array<double, 12> major { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 },
                                         minor { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        std::array<double, 12> heard {};
        for (const auto& n : notes)
            heard[(size_t) (n.pitch % 12)] += n.length;
        const auto match = [&] (int root, const std::array<double, 12>& weights)
        {
            auto a = 0.0, b = 0.0;
            for (int i = 0; i < 12; ++i)
            {
                a += heard[(size_t) i] / 12.0;
                b += weights[(size_t) i] / 12.0;
            }
            auto both = 0.0, first = 0.0, second = 0.0;
            for (int i = 0; i < 12; ++i)
            {
                const auto x = heard[(size_t) i] - a, y = weights[(size_t) ((i - root + 12) % 12)] - b;
                both += x * y;
                first += x * x;
                second += y * y;
            }
            return both / std::sqrt (first * second + 1.0e-12);
        };
        std::pair<double, int> best { -2.0, 0 };
        for (int k = 0; k < 24; ++k)
            best = juce::jmax (best, { match (k % 12, k < 12 ? minor : major), k });
        return best.second;                                                 // 12 and up are major
    }

    void runTest() override
    {
        beginTest ("The key that was chosen is the one you hear");
        {
            std::map<juce::String, std::pair<int, int>> kinds;
            auto right = 0, homeFirst = 0, homeInBass = 0, bassStarts = 0, all = 0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto chords = w.makeProgression (steps, Writer::Feel::any);
                auto notes = w.writeChords (chords, steps);
                const auto bass = w.writeBass (chords, steps, Writer::Pace::any), tune = w.writeMelody (chords, steps, Writer::Pace::any);
                notes.insert (notes.end(), bass.begin(), bass.end());
                notes.insert (notes.end(), tune.begin(), tune.end());
                ++all;
                const auto heard = findKey (notes) == song.keyRoot + (song.keyMinor ? 0 : 12);
                right += heard;
                auto& tally = kinds[(song.keyMinor ? "minor" : "major") + [&] { juce::String all; for (size_t i = 0; i < juce::jmin ((size_t) 4, chords.size()); ++i) all << " " << chords[i].degree + 1; return all; }()];
                tally.first += heard;
                ++tally.second;
                homeFirst += chords.front().degree == 0;
                bassStarts += bass.front().pitch % 12 == song.keyRoot;
                homeInBass += std::any_of (bass.begin(), bass.end(), [&] (const Note& n) { return n.pitch % 12 == song.keyRoot; });
            });
            const auto share = [&] (int n) { return juce::String (100.0 * n / all, 1) + "%"; };
            logMessage ("    heard in the chosen key " + share (right) + ", starting on the home chord " + share (homeFirst) + ", bass starting on the home note " + share (bassStarts) + ", bass with it anywhere " + share (homeInBass));
            for (const auto& [chords, tally] : kinds)
                if (tally.second > 5 && tally.first * 4 < tally.second * 3)
                    logMessage ("    weak: " + chords + ", " + juce::String (tally.first) + " of " + juce::String (tally.second));
            expect (right > all * 93 / 100);
            expectEquals (homeFirst, all);
            expectEquals (bassStarts, all);
            expectEquals (homeInBass, all);
        }

        beginTest ("Whatever a synth plays, the others are written to fit it");
        {
            auto wrong = 0, astray = 0, homeless = 0, chosen = 0, all = 0;
            auto fits = 0.0, wouldFit = 0.0;
            forMany ([&] (const Song& song, juce::Random& random, int steps)
            {
                Writer w (song, random);
                const auto first = w.makeProgression (steps, Writer::Feel::any);
                const auto as = [] (std::vector<Note> notes, Note::By by) { for (auto& n : notes) n.by = by; return notes; };
                const auto clash = [&] (const std::vector<Note>& tune, const Writer::Chords& chords)
                {
                    auto in = 0, total = 0;
                    for (const auto& n : tune)
                        for (const auto& c : chords)
                            if (n.start >= c.start && n.start < c.start + c.length)
                            {
                                total += n.length;
                                in += w.isInChord (n.pitch, c.degree) ? n.length : 0;
                            }
                    return (double) in / juce::jmax (1, total);
                };

                // Chords made after a bassline have its roots, and ones made after a tune suit it better than any others would
                const auto bass = as (w.writeBass (first, steps, Writer::Pace::any), Note::By::bass);
                const auto under = w.chordsFor (bass, steps, Writer::Feel::any);
                for (const auto& c : first)
                    for (const auto& n : bass)
                        astray += n.start == c.start && ! std::any_of (under.begin(), under.end(), [&] (const Writer::Chord& u) { return n.start >= u.start && n.start < u.start + u.length && w.isInChord (n.pitch, u.degree); });
                const auto tune = as (w.writeMelody (first, steps, Writer::Pace::any), Note::By::you);
                fits += clash (tune, w.chordsFor (tune, steps, Writer::Feel::any));
                wouldFit += clash (tune, w.makeProgression (steps, Writer::Feel::any));

                // Other chords, and what was written for the last ones comes along
                const auto next = w.makeProgression (steps, Writer::Feel::any);
                for (const auto& part : { bass, as (tune, Note::By::melody) })
                    for (const auto& n : part)
                    {
                        const auto moved = w.refit (n, first, next);
                        wrong += ! song.isInKey (moved.pitch) || moved.start != n.start || moved.length != n.length;
                        for (const auto& c : next)
                            if (n.start == c.start || (n.by == Note::By::melody && n.start % 8 == 0 && n.start > c.start && n.start < c.start + c.length))
                                wrong += ! w.isInChord (moved.pitch, c.degree);
                    }

                // Chords of the user's own that never go home. If the home note is in any of them, the bassline still finds it.
                const Writer::Chords away { { 0, juce::jmax (8, steps / 2), 5 }, { juce::jmax (8, steps / 2), juce::jmax (8, steps / 2), 6 } };
                const auto low = w.writeBass (away, steps, Writer::Pace::any);
                homeless += std::none_of (low.begin(), low.end(), [&] (const Note& n) { return n.pitch % 12 == song.keyRoot; });
                chosen += w.chordsFor (as (w.writeChords (first, steps), Note::By::you), steps, Writer::Feel::any).front().degree == 0;
                ++all;
            });
            expectEquals (wrong, 0);
            expectEquals (homeless, 0);
            expectEquals (astray, 0);
            logMessage ("    home chord recognised first " + juce::String (100.0 * chosen / all, 1) + "%");
            expect (chosen > all * 95 / 100);
            logMessage ("    " + juce::String (100.0 * fits / all, 0) + "% of a tune is in chords made for it, and " + juce::String (100.0 * wouldFit / all, 0) + "% in any others");
            expect (fits > wouldFit * 1.1);

            // Something in quite another key can't be followed, and one odd note in the right key isn't an odd chord
            Song song;
            song.keyRoot = 4;
            juce::Random random (3);
            Writer w (song, random);
            const std::vector<Note> off { { 61, 0, 8, 80 }, { 65, 8, 8, 80 }, { 68, 16, 8, 80 }, { 70, 24, 8, 80 } };
            expect (! w.fitsKey (off) && w.chordsFor (off, 64, Writer::Feel::any).front().degree == 0);
            expect (w.findChords ({ { 54, 0, 16, 80 } }, 16).front().degree != 1);
        }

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
