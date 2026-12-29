#pragma once

#include "engine/Engine.h"
#include "engine/Project.h"
#include "engine/Writer.h"
#include <map>

namespace deadbeat
{

struct SongTests final : juce::UnitTest
{
    SongTests() : UnitTest ("Song") {}

    static constexpr int stepSamples = 6000;   // at 120 bpm and 48 kHz

    struct Rig
    {
        Engine engine;
        Song song = Song::starter();
        std::vector<float> audio;

        Rig()
        {
            for (const auto& t : std::vector<Track> (song.tracks))
                song.add (t);
            engine.prepare (48000.0);
            engine.metronomeOn = false;
            engine.transport.setTempo (120.0);

            // A plain sound that stops quickly, so it's clear when notes end
            SynthPatch plain;
            plain.values[param::osc (0, param::pos)] = 0.5f;
            plain.values[param::filter (0, param::cutoff)] = 0.6f;
            plain.values[param::env (0, param::release)] = 0.15f;
            for (int i = 0; i < maxSynths; ++i)
                engine.setSynth (i, plain);
        }

        Pattern& pattern (size_t i)    { return song.patterns[i]; }

        // Each of the starter song's tracks has a pattern, in the same order
        void clip (size_t p, int start, int length)    { song.place (pattern (p).id, song.tracks[p].id, start, length); }

        // Just one of them, over and over
        SongPlanPtr loop (size_t p) const
        {
            auto s = song;
            s.clips.clear();
            s.place (song.patterns[p].id, song.tracks[p].id, 0, song.patterns[p].getSteps());
            return SongPlan::forPlace (s, 0, song.patterns[p].bars);
        }

        void note (size_t p, int pitch, int start, int length)
        {
            auto& n = pattern (p).notes.emplace_back();
            n.pitch = pitch;
            n.start = start;
            n.length = length;
        }

        void run (int steps, int block = 480)
        {
            std::vector<float> l ((size_t) (steps * stepSamples)), r (l.size());
            for (int done = 0; done < (int) l.size(); done += block)
            {
                float* outs[] { l.data() + done, r.data() + done };
                engine.render (nullptr, 0, outs, 2, juce::jmin (block, (int) l.size() - done));
            }
            audio = std::move (l);
        }

        // Which steps have sound a third of the way in, once any earlier note has faded
        juce::String sounding() const
        {
            juce::String s;
            for (size_t i = 0; i + stepSamples <= audio.size(); i += stepSamples)
            {
                float peak = 0.0f;
                for (size_t j = i + 4000; j < i + stepSamples; ++j)
                    peak = juce::jmax (peak, std::abs (audio[j]));
                s << (peak > 0.01f ? "x" : ".");
            }
            return s;
        }

        // The pitch heard in a step, from the strongest match among all notes
        int pitchAt (int step) const
        {
            int best = 0;
            double strongest = 0.0;
            for (int p = 30; p < 100; ++p)
            {
                const auto w = juce::MathConstants<double>::twoPi * 440.0 * std::exp2 ((p - 69) / 12.0) / 48000.0;
                std::complex<double> sum;
                for (int i = 1000; i < stepSamples; ++i)
                    sum += (double) audio[(size_t) (step * stepSamples + i)] * std::polar (1.0, -w * i);
                if (std::abs (sum) > strongest)
                {
                    strongest = std::abs (sum);
                    best = p;
                }
            }
            return best;
        }
    };

    void runTest() override
    {
        beginTest ("A change of key takes the notes with it");
        {
            const auto pitches = [] (const Song& s, size_t i) { std::vector<int> all; for (const auto& n : s.patterns[i].notes) all.push_back (n.pitch); return all; };
            Song song;
            const auto part = [&] (std::vector<int> notes, Note::By by)
            {
                song.addTrack (Pattern::Kind::notes);
                song.addClip (song.tracks.back().id, 0, 64);
                for (const auto pitch : notes)
                    song.patterns.back().notes.push_back ({ pitch, 0, 4, 80, Note::newId(), by });
            };
            using By = Note::By;
            part ({ 60, 63, 67, 70 }, By::you);
            part ({ 48, 49, 55 }, By::you);                                 // with one between two notes of the key
            part ({ 48, 49, 55 }, By::bass);

            auto s = song;
            s.changeKey (4, true, true);
            expectEquals (s.getKeyName(), juce::String ("E minor"));
            expect (pitches (s, 0) == std::vector { 64, 67, 71, 74 } && pitches (s, 1) == std::vector { 52, 53, 59 } && pitches (s, 2) == std::vector { 52, 52, 59 });
            s.changeKey (0, true, true);
            expect (pitches (s, 0) == pitches (song, 0));

            s = song;                                                       // the third and seventh are what change
            s.changeKey (0, false, true);
            expect (pitches (s, 0) == std::vector { 60, 64, 67, 71 });
            s = song;
            s.changeKey (9, true, true);                                    // down is nearer
            expect (pitches (s, 0) == std::vector { 57, 60, 64, 67 });
            s = song;
            s.changeKey (4, true, false);
            expect (pitches (s, 0) == pitches (song, 0) && s.keyRoot == 4);

            // One that's already in the new key is left there, as when it was written before the key was set
            s.changeKey (0, true, true);
            expect (pitches (s, 0) == pitches (song, 0));

            // All the way round the keys, twice each way, and it's where it started
            s = song;
            for (int i = 1; i <= 24; ++i)
            {
                s.changeKey (i % 12, true, true);
                expect (std::abs (s.patterns[0].notes[0].pitch - 60) <= 11);
            }
            expect (pitches (s, 0) == pitches (song, 0));

            // Everything written lands in every key
            juce::Random random (9);
            for (int from = 0; from < 24; ++from)
                for (int to = 0; to < 24; ++to)
                {
                    Song one;
                    one.keyRoot = from % 12;
                    one.keyMinor = from < 12;
                    one.addTrack (Pattern::Kind::notes);
                    one.addClip (one.tracks.back().id, 0, 64);
                    Writer w (one, random);
                    one.patterns.back().notes = w.writeMelody (w.makeProgression (64, Writer::Feel::any), 64, Writer::Pace::any);
                    one.changeKey (to % 12, to < 12, true);
                    for (const auto& n : one.patterns.back().notes)
                        expect (one.isInKey (n.pitch));
                }

            auto p = Project::fresh();
            p.song.changeKey (7, false, true);
            Project back;
            expect (Project::fromJson (p.toJson(), back).wasOk() && back.song.keyRoot == 7 && ! back.song.keyMinor && back.song.keyMoved == p.song.keyMoved);
        }

        beginTest ("Notes start and stop on their steps, at the right pitch");
        {
            Rig rig;
            rig.note (1, 60, 0, 2);
            rig.note (1, 67, 4, 1);
            rig.note (1, 72, 8, 3);
            rig.engine.setSong (rig.loop (1));
            rig.engine.transport.play();
            rig.run (80);
            expectEquals (rig.sounding().substring (0, 16), juce::String ("xx..x...xxx....."));
            expectEquals (rig.sounding().substring (16, 64), juce::String::repeatedString (".", 48));
            expectEquals (rig.sounding().substring (64), rig.sounding().substring (0, 16));   // a four-bar pattern loops
            expectEquals (rig.pitchAt (1), 60);
            expectEquals (rig.pitchAt (4), 67);
            expectEquals (rig.pitchAt (9), 72);
            for (const auto v : rig.audio)
                expect (std::abs (v) < 0.5f);
        }

        beginTest ("The first sample of a note is where it should be, at any block size");
        for (const auto block : { 64, 441, 4096 })
        {
            Rig rig;
            rig.note (1, 60, 3, 1);
            rig.engine.setSong (rig.loop (1));
            rig.engine.transport.play();
            rig.run (8, block);
            const auto first = std::find_if (rig.audio.begin(), rig.audio.end(), [] (float v) { return std::abs (v) > 1.0e-9f; });
            expectWithinAbsoluteError ((int) (first - rig.audio.begin()), 3 * stepSamples, 3);
        }

        beginTest ("Clips play where they are, repeat their pattern, and cut notes at their end");
        {
            Rig rig;
            rig.pattern (1).bars = 1;
            rig.note (1, 60, 0, 1);
            rig.note (1, 64, 14, 2);
            rig.clip (1, 16, 31);        // starts at bar 2, and ends one step before bar 4
            expectEquals (rig.song.getBars(), 3);
            rig.engine.setSong (SongPlan::forSong (rig.song));
            rig.engine.transport.play();
            rig.run (64);
            expectEquals (rig.sounding(), juce::String ("................" "x.............xx" "x.............x." "................"));
        }

        beginTest ("A clip cut in two plays the same as before");
        {
            const auto listen = [] (bool cut)
            {
                Rig rig;
                for (const auto step : { 0, 3, 5, 8, 21, 30 })
                    rig.note (1, 60, step, 1);
                rig.pattern (1).bars = 2;
                rig.clip (1, 0, cut ? 5 : 48);
                if (cut)
                {
                    rig.clip (1, 5, 43);
                    rig.song.clips[1].offset = 5;
                }
                rig.engine.setSong (SongPlan::forSong (rig.song));
                rig.engine.transport.play();
                rig.run (48);
                return rig.sounding();
            };
            expectEquals (listen (true), listen (false));
            expect (listen (true).startsWith ("x..x.x..x"));
        }

        beginTest ("Kicks in the song dip a synth that's sidechained, in every size of block");
        {
            for (const auto block : { 64, 480, 1500 })
                for (const auto pad : { 0, 1 })
                {
                    Rig rig;
                    auto kit = std::make_shared<Kit>();
                    auto quiet = std::make_shared<SampleData>();    // so only the synth is measured
                    quiet->audio.setSize (1, 100);
                    quiet->audio.clear();
                    kit->pads[(size_t) pad].sample = quiet;
                    rig.engine.setKit (0, kit);
                    rig.pattern (0).setHit (pad, 8, 1);
                    rig.note (1, 72, 0, 16);
                    rig.clip (0, 0, 16);
                    rig.clip (1, 0, 16);
                    MixerSettings mixer;
                    mixer.tracks[tracks::firstSynth].duck = 1.0;
                    rig.engine.setMixer (mixer);
                    rig.engine.setSong (SongPlan::forSong (rig.song));
                    rig.engine.transport.play();
                    rig.run (14, block);
                    const auto peak = [&] (int from, int length)
                    {
                        auto top = 0.0f;
                        for (int i = from; i < from + length; ++i)
                            top = juce::jmax (top, std::abs (rig.audio[(size_t) i]));
                        return top;
                    };
                    const auto before = peak (7 * stepSamples, stepSamples - 10), during = peak (8 * stepSamples + 150, 300), after = peak (11 * stepSamples, stepSamples);
                    expect (before > 0.01f && after > 0.9f * before);
                    expect (pad == 0 ? during < 0.02f * before : during > 0.5f * before, "pad " + juce::String (pad) + ": " + juce::String (before) + ", " + juce::String (during));
                }
        }

        beginTest ("Drum clips trigger their own hits, and tracks mute and solo");
        {
            const auto listen = [] (std::function<void (MixerSettings&)> change)
            {
                Rig rig;
                auto kit = std::make_shared<Kit>();
                auto click = std::make_shared<SampleData>();
                click->audio.setSize (1, 5500);
                for (int i = 0; i < 5500; ++i)
                    click->audio.setSample (0, i, 0.5f);
                kit->pads[2].sample = click;
                rig.engine.setKit (0, kit);
                rig.pattern (0).setHit (2, 0, 1);
                rig.pattern (0).setHit (2, 5, 1);
                rig.note (1, 60, 2, 1);
                rig.clip (0, 0, 16);
                rig.clip (1, 0, 16);
                MixerSettings mixer;
                change (mixer);
                rig.engine.setMixer (mixer);
                rig.engine.setSong (SongPlan::forSong (rig.song));
                rig.engine.transport.play();
                rig.run (8);
                return rig.sounding();
            };
            constexpr auto drums = (size_t) tracks::firstDrums, synth = (size_t) tracks::firstSynth, clap = (size_t) 2, kick = (size_t) 0;
            using M = MixerSettings;
            const juce::String all ("x.x..x.."), justDrums ("x....x.."), justSynth ("..x....."), nothing ("........");
            expectEquals (listen ([] (M&) {}), all);
            expectEquals (listen ([=] (M& m) { m.tracks[drums].mute = true; }), justSynth);
            expectEquals (listen ([=] (M& m) { m.tracks[drums].solo = true; }), justDrums);
            expectEquals (listen ([=] (M& m) { m.tracks[drums].solo = m.tracks[drums].mute = true; }), nothing);
            expectEquals (listen ([=] (M& m) { m.tracks[clap].solo = true; }), justDrums);
            expectEquals (listen ([=] (M& m) { m.tracks[clap].mute = true; }), justSynth);
            expectEquals (listen ([=] (M& m) { m.tracks[kick].solo = true; }), nothing);
            expectEquals (listen ([=] (M& m) { m.tracks[kick].solo = m.tracks[drums].solo = true; }), nothing);
            expectEquals (listen ([=] (M& m) { m.tracks[clap].solo = m.tracks[drums].mute = true; }), nothing);
            expectEquals (listen ([=] (M& m) { m.tracks[clap].solo = m.tracks[synth].solo = true; }), all);
        }

        beginTest ("Triplets and rolls land on the exact sample, beside straight drums");
        for (const auto block : { 64, 441, 4096 })
        {
            Rig rig;
            auto kit = std::make_shared<Kit>();
            for (size_t i = 0; i < 3; ++i)
            {
                auto click = std::make_shared<SampleData>();
                click->audio.setSize (1, 1);
                click->audio.setSample (0, 0, i == 0 ? 0.1f : i == 1 ? 0.2f : 0.4f);
                kit->pads[i].sample = click;
            }
            rig.engine.setKit (0, kit);
            auto& p = rig.pattern (0);
            for (const auto step : { 0, 4, 8, 12 })
                p.setHit (0, step, 1);
            p.rows[1].steps = 12;
            for (int step = 0; step < 12; ++step)
                p.setHit (1, step, 1);
            p.setHit (2, 1, 3);
            p.setHit (2, 14, 4);
            rig.clip (0, 0, 32);
            rig.engine.setSong (SongPlan::forSong (rig.song));
            rig.engine.transport.play();
            rig.run (32, block);
            std::vector<std::pair<int, int>> found, wanted;
            for (int i = 0; i < (int) rig.audio.size(); ++i)
                if (const auto level = juce::roundToInt (rig.audio[(size_t) i] * 10.0f); level != 0)
                    found.emplace_back (i, level);
            std::map<int, int> at;
            for (const auto bar : { 0, 96000 })
            {
                for (int n = 0; n < 4; ++n)     at[bar + n * 24000] += 1;
                for (int n = 0; n < 12; ++n)    at[bar + n * 8000] += 2;
                for (int n = 0; n < 3; ++n)     at[bar + 6000 + n * 2000] += 4;
                for (int n = 0; n < 4; ++n)     at[bar + 84000 + n * 1500] += 4;
            }
            wanted.assign (at.begin(), at.end());
            expect (found == wanted, "block " + juce::String (block) + ": " + juce::String ((int) found.size()) + " hits, not " + juce::String ((int) wanted.size()));
        }

        beginTest ("Swing holds back every second straight step, rolls and all, and leaves triplets alone");
        for (const auto percent : { 0, 50, 67, 100 })
            for (const auto block : { 64, 4096 })
            {
                Rig rig;
                auto kit = std::make_shared<Kit>();
                for (size_t i = 0; i < 3; ++i)
                {
                    auto click = std::make_shared<SampleData>();
                    click->audio.setSize (1, 1);
                    click->audio.setSample (0, 0, i == 0 ? 0.1f : i == 1 ? 0.2f : 0.4f);
                    kit->pads[i].sample = click;
                }
                rig.engine.setKit (0, kit);
                auto& p = rig.pattern (0);
                for (int step = 0; step < 16; ++step)
                    p.setHit (0, step, 1);
                p.rows[1].steps = 12;
                for (int step = 0; step < 12; ++step)
                    p.setHit (1, step, 1);
                p.setHit (2, 6, 2);
                p.setHit (2, 7, 2);
                rig.clip (0, 0, 16);
                for (auto& t : rig.song.tracks)
                    if (t.kind == Pattern::Kind::drums)
                        t.swing = percent;
                rig.engine.setSong (SongPlan::forSong (rig.song));
                rig.engine.transport.play();
                rig.run (16, block);
                std::vector<std::pair<int, int>> found;
                for (int i = 0; i < (int) rig.audio.size(); ++i)
                    if (const auto level = juce::roundToInt (rig.audio[(size_t) i] * 10.0f); level != 0)
                        found.emplace_back (i, level);

                // A step is 6000 samples, or 36 ticks
                const auto late = percent == 0 ? 0 : percent == 50 ? 9 : percent == 67 ? 12 : 18;
                std::map<int, int> at;
                for (int n = 0; n < 16; ++n)    at[n * 6000 + n % 2 * late * 6000 / 36] += 1;
                for (int n = 0; n < 12; ++n)    at[n * 8000] += 2;
                for (const auto tick : { 0, (36 + late) / 2, 36 + late, 36 + late + (36 - late) / 2 })
                    at[36000 + tick * 6000 / 36] += 4;
                const std::vector<std::pair<int, int>> wanted (at.begin(), at.end());
                auto same = found.size() == wanted.size();
                for (size_t i = 0; i < wanted.size() && same; ++i)
                    same = std::abs (found[i].first - wanted[i].first) <= 1 && found[i].second == wanted[i].second;
                expect (same, juce::String (percent) + "%, block " + juce::String (block) + ": " + juce::String ((int) found.size()) + " hits, not " + juce::String ((int) wanted.size()));
            }

        beginTest ("Changing a row between straight and triplets keeps the beat");
        {
            DrumRow row;
            for (const auto step : { 0, 4, 8, 12 })
                row.set (step, 1);
            row.set (4, 3);
            const auto straight = row;
            row.setSteps (12);
            expect (row.steps == 12 && row.get (0) == 1 && row.get (3) == 3 && row.get (6) == 1 && row.get (9) == 1);
            row.setSteps (24);
            expect (row.get (6) == 3 && row.get (18) == 1);
            row.setSteps (16);
            expect (row == straight);
        }

        beginTest ("Each drum machine has its own kit and its own channel");
        {
            Rig rig;
            auto click = std::make_shared<SampleData>();
            click->audio.setSize (1, 5500);
            for (int i = 0; i < 5500; ++i)
                click->audio.setSample (0, i, 0.5f);
            auto kit = std::make_shared<Kit>();
            kit->pads[0].sample = click;
            rig.engine.setKit (1, kit);
            const auto second = *rig.song.addTrack (Pattern::Kind::drums);
            expect (second.slot == 1 && second.name == "Drums 2");
            rig.song.add (second).setHit (0, 3, 1);
            rig.pattern (0).setHit (0, 1, 1);                      // the first has no samples
            rig.clip (0, 0, 16);
            rig.clip (4, 0, 16);
            rig.engine.setSong (SongPlan::forSong (rig.song));
            rig.engine.transport.play();
            rig.run (8);
            expectEquals (rig.sounding(), juce::String ("...x...."));
            expect (rig.engine.takeTrackPeak (tracks::firstDrums + 1) > 0.4f && rig.engine.takeTrackPeak (tracks::getPad (1, 0)) > 0.4f && rig.engine.takeTrackPeak (tracks::firstDrums) == 0.0f);

            // A clip plays with the sound of the track it's on
            rig.song.clips.back().track = rig.song.tracks[0].id;
            rig.engine.setSong (SongPlan::forSong (rig.song));
            rig.engine.transport.seek (0.0);
            rig.run (8);
            expectEquals (rig.sounding(), juce::String ("........"));
        }

        beginTest ("Tracks come and go with everything of theirs");
        {
            auto p = Project::fresh();
            expect (p.song.tracks.size() == 2 && p.song.patterns.size() == 2 && p.synths.size() == 1 && p.song.clips.size() == 2 && p.song.getBars() == 4);
            const auto first = p.song.tracks[1].id;
            const auto second = p.addTrack (Pattern::Kind::notes, {}, SynthPatch::factory ("Broke Choir"))->id;
            expectEquals (p.getSynthName (1) + ", " + p.synths[1].name, juce::String ("Synth 2, Broke Choir"));
            p.mixer.tracks[tracks::firstSynth + 1].gainDb = -7.0;
            p.mixer.tracks[tracks::firstSynth + 1].effects.emplace_back (EffectType::delay);
            const auto delay = p.mixer.tracks[tracks::firstSynth + 1].effects[0].id;
            for (const auto& t : { Target { Target::What::synth, 0, 0, 3 }, Target { Target::What::synth, 1, 0, 3 }, Target { Target::What::pan, tracks::firstSynth + 1 }, Target { Target::What::effect, tracks::firstSynth + 1, delay, 1 } })
            {
                const auto track = *p.addTrack (Pattern::Kind::automation);
                auto& a = p.song.add (track);
                a.target = t;
                p.song.place (a.id, track.id, 0, 64);
            }
            const auto lost = p.song.findClipNear (second, 0, 1)->pattern;
            p.removeTrack (second);
            expect (p.song.findTrack (second) == nullptr && p.song.tracks.size() == 3 && p.mixer.tracks[tracks::firstSynth + 1] == TrackSettings());
            expect (p.song.find (lost) == nullptr && p.song.clips.size() == 3 && p.song.patterns.size() == 3);
            expect (p.song.patterns.back().target == Target { Target::What::synth, 0, 0, 3 });
            Project again;
            expect (Project::fromJson (p.toJson(), again).wasOk());
            expectEquals (again.toJson(), p.toJson());
            const auto* third = p.addTrack (Pattern::Kind::notes);
            expect (third != nullptr && third->slot == 1);         // the space is used again
            for (int i = 0; i < 20; ++i)
                p.addTrack (Pattern::Kind::drums);
            expect (p.addTrack (Pattern::Kind::drums) == nullptr && p.song.getFreeSlot (Pattern::Kind::drums) < 0);
            p.song.moveTrack (first, -1);
            expect (p.song.tracks[0].id == first);
        }

        beginTest ("Duplicating a track copies its sound, effects, clips and moving knobs, and leaves the first one alone");
        {
            using Kind = Pattern::Kind;
            using What = Target::What;
            Project p = Project::fresh();
            const auto synth = p.song.findSlot (Kind::notes, 0)->id, beat = p.song.findSlot (Kind::drums, 0)->id;
            const auto vocal = p.addTrack (Kind::audio, "Vocals")->id;
            p.addSend (EffectType::reverb);
            p.synths[0] = SynthPatch::factory ("Rent Money");
            p.kits[0][2].path = "clap.wav";
            p.song.find (p.song.findClipNear (beat, 0, 1)->pattern)->setHit (0, 4, 2);
            auto& voice = p.mixer.tracks[tracks::firstAudio];
            voice.effects = { EffectSettings (EffectType::autoTune), EffectSettings (EffectType::shaper) };
            voice.gainDb = -4.0;
            voice.duck = 0.5;
            voice.sendDb[0] = -9.0;
            p.mixer.tracks[(size_t) tracks::getPad (0, 1)].effects = { EffectSettings (EffectType::reverb) };
            for (const auto start : { 8, 40 })
            {
                auto& take = p.song.add (*p.song.findTrack (vocal));
                take.audio.path = "take.wav";
                take.audio.seconds = 3.0;
                take.audio.channel = start == 8 ? tracks::firstAudio : tracks::firstSynth;
                auto& c = p.song.place (take.id, vocal, start, 16);
                c.trimEnd = 0.25;
                c.muted = start == 40;
            }
            const auto line = p.song.getLine (vocal, 8, 16)->id;
            const auto automate = [&] (const juce::String& title, Target target)
            {
                const auto id = p.addTrack (Kind::automation, title)->id;
                auto& curve = p.song.add (*p.song.findTrack (id));
                curve.target = target;
                p.song.place (curve.id, id, 0, 64);
            };
            automate ("Vocals auto-tune speed", { What::effect, tracks::firstAudio, voice.effects[0].id, 1 });
            automate ("Synth 1 cutoff", { What::synth, 0, 0, 3 });
            automate ("Master volume", { What::volume, tracks::master, 0, 0 });
            p.song.findTrack (beat)->swing = 35;
            const auto before = p;

            // A voice: under its own lines, through the same effects
            const auto copy = *p.duplicateTrack (vocal, true);
            const auto at = [&p] (std::uint32_t id) { return (int) (p.song.findTrack (id) - p.song.tracks.data()); };
            expect (copy.name == "Vocals 2" && copy.slot == 1 && at (copy.id) == at (line) + 1, copy.name);
            auto strip = p.mixer.tracks[tracks::firstAudio + 1];
            expect (strip.effects.size() == 2 && strip.effects[0].id != voice.effects[0].id && strip.effects[1].id != voice.effects[1].id);
            const auto tuneId = strip.effects[0].id;
            for (size_t i = 0; i < 2; ++i)
                strip.effects[i].id = before.mixer.tracks[tracks::firstAudio].effects[i].id;
            expect (strip == before.mixer.tracks[tracks::firstAudio], "the same effects, levels, sends and sidechain");
            std::vector<Clip> takes;
            std::copy_if (p.song.clips.begin(), p.song.clips.end(), std::back_inserter (takes), [&] (const Clip& c) { return c.track == copy.id; });
            expect (takes.size() == 2 && takes[0].start == 8 && takes[0].trimEnd == 0.25 && ! takes[0].muted && takes[1].muted);
            expectEquals (p.song.find (takes[0].pattern)->audio.channel, -1, "it plays through the copy's effects");
            expectEquals (p.song.find (takes[1].pattern)->audio.channel, (int) tracks::firstSynth);
            expect (p.song.find (takes[0].pattern)->audio.path == "take.wav");
            const auto countMoves = [&] (const Target& t) { return std::count_if (p.song.patterns.begin(), p.song.patterns.end(), [&] (const Pattern& each) { return each.target == t; }); };
            expect (countMoves ({ What::effect, tracks::firstAudio + 1, tuneId, 1 }) == 1 && p.song.findSlot (Kind::automation, 3)->name == "Vocals 2 auto-tune speed");
            expect (p.song.findSlot (Kind::automation, 4) == nullptr, "only its own knobs");

            // A synth and a drum machine
            const auto bass = *p.duplicateTrack (synth, true);
            expect (bass.name == "Synth 2" && p.synths[(size_t) bass.slot].name == "Rent Money" && countMoves ({ What::synth, bass.slot, 0, 3 }) == 1);
            const auto drums = *p.duplicateTrack (beat, true);
            expect (drums.swing == 35 && p.kits[(size_t) drums.slot] == p.kits[0] && p.song.find (p.song.findClipNear (drums.id, 0, 1)->pattern)->getHit (0, 4) == 2);
            expect (p.mixer.tracks[(size_t) tracks::getPad (drums.slot, 1)].effects.size() == 1);

            // Changing or removing the copies does nothing to the first ones, and it all saves
            p.song.tidy();
            Project again;
            expect (Project::fromJson (p.toJson(), again).wasOk());
            expectEquals (again.toJson(), p.toJson());
            for (const auto id : { copy.id, bass.id, drums.id })
                p.removeTrack (id);
            expect (p.song.tracks == before.song.tracks && p.song.clips == before.song.clips && p.mixer == before.mixer && p.kits == before.kits);

            // Without clips there's just the sound
            const auto empty = *p.duplicateTrack (vocal, false);
            expect (p.mixer.tracks[tracks::firstAudio + 1].effects.size() == 2 && p.song.clips.size() == before.song.clips.size() && p.song.tracks.size() == before.song.tracks.size() + 1);
            expect (p.duplicateTrack (p.song.findSlot (Kind::automation, 0)->id, true) == nullptr);
            while (p.duplicateTrack (empty.id, false) != nullptr) {}
            expect (p.song.getFreeSlot (Kind::audio) < 0, "until there's no more room");

            Song names;
            for (const auto* each : { "Synth 1", "Synth 2", "Vocals" })
                names.addTrack (Kind::notes, each);
            expect (names.getCopyName ("Synth 1") == "Synth 3" && names.getCopyName ("Vocals (2)") == "Vocals 2" && names.getCopyName ("Bass 808") == "Bass 808 2" && names.getCopyName ("808") == "808 2");
        }

        beginTest ("Pausing, jumping and stopping never leave a note hanging");
        {
            Rig rig;
            rig.note (1, 60, 0, 64);
            rig.engine.setSong (rig.loop (1));
            rig.engine.transport.play();
            rig.run (4);
            expectEquals (rig.sounding(), juce::String ("xxxx"));
            rig.engine.transport.seek (4.0);
            rig.run (2);
            expectEquals (rig.sounding(), juce::String (".."));
            rig.engine.transport.stop();
            rig.engine.transport.play();
            rig.run (2);
            expectEquals (rig.sounding(), juce::String ("xx"));
            rig.engine.transport.pause();
            rig.run (2);
            expectEquals (rig.sounding(), juce::String (".."));
        }

        beginTest ("Synths go to their own mixer tracks, and heard notes stay out of the mixer");
        {
            Rig rig;
            rig.note (2, 60, 0, 8);
            rig.engine.setSong (rig.loop (2));
            rig.engine.transport.play();
            rig.run (2);
            expect (rig.engine.takeTrackPeak (tracks::firstSynth + 1) > 0.05f);
            expect (rig.engine.takeTrackPeak (tracks::firstSynth) == 0.0f);
            rig.engine.transport.stop();
            rig.run (4);
            rig.engine.takeTrackPeak (tracks::firstSynth);
            rig.engine.auditionNotes (1, { 60, 63, 67 }, 80);
            rig.run (6);
            expectEquals (rig.sounding(), juce::String ("xxx..."));   // about a third of a second
            expect (rig.engine.takeTrackPeak (tracks::firstSynth) == 0.0f);
        }

        beginTest ("A hundred notes at once stay under control");
        {
            Rig rig;
            for (int i = 0; i < 100; ++i)
                rig.note (1, 20 + i, i % 3, 40);
            rig.engine.setSong (rig.loop (1));
            rig.engine.transport.play();
            rig.run (8);
            for (const auto v : rig.audio)
                expect (std::isfinite (v) && std::abs (v) <= 1.0f);
        }

        beginTest ("High notes don't fold back as noise");
        {
            Rig rig;
            rig.note (1, 103, 0, 16);
            rig.engine.setSong (rig.loop (1));
            rig.engine.transport.play();
            rig.run (8);
            const auto strength = [&] (double hz)
            {
                std::complex<double> sum;
                for (int i = 0; i < 24000; ++i)
                    sum += (double) rig.audio[(size_t) (18000 + i)] * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / 24000.0))
                           * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * i / 48000.0);
                return std::abs (sum);
            };
            const auto pitch = 440.0 * std::exp2 (34.0 / 12.0);
            for (int harmonic = 8; harmonic < 14; ++harmonic)      // these land below 24 kHz only by folding
            {
                const auto folded = std::abs (std::remainder (pitch * harmonic, 48000.0));
                expect (juce::Decibels::gainToDecibels (strength (folded) / strength (pitch)) < -36.0);
            }
        }

        beginTest ("Old songs are freed once nothing plays them");
        {
            Rig rig;
            auto plan = SongPlan::forSong (rig.song);
            const std::weak_ptr<const SongPlan> watch = plan;
            rig.engine.setSong (std::move (plan));
            rig.run (1);
            rig.engine.collectGarbage();
            expect (! watch.expired());
            rig.engine.setSong (SongPlan::forSong (rig.song));
            rig.run (1);
            rig.engine.collectGarbage();
            expect (watch.expired());
        }

        beginTest ("Keys know their notes");
        {
            Song song;                                             // C minor
            juce::String notes;
            for (int p = 60; p < 72; ++p)
                if (song.isInKey (p))
                    notes << pitchName (p) << " ";
            expectEquals (notes, juce::String ("C5 D5 D#5 F5 G5 G#5 A#5 "));
            song.keyRoot = 7;
            song.keyMinor = false;
            notes.clear();
            for (int p = 0; p < 12; ++p)
                if (song.isInKey (p))
                    notes << pitchName (p) << " ";
            expectEquals (notes, juce::String ("C0 D0 E0 F#0 G0 A0 B0 "));
        }

        beginTest ("Patterns copy, shorten and go, and clips follow");
        {
            Rig rig;
            auto& s = rig.song;
            rig.note (1, 60, 14, 8);
            rig.note (1, 62, 40, 4);
            rig.clip (1, 32, 128);
            const auto bass = rig.pattern (1).id;
            expectWithinAbsoluteError (s.findStep (bass, 32.0 + 70.5), 6.5, 1.0e-9);
            expect (s.findStep (bass, 31.0) < 0.0 && s.findStep (bass, 160.0) < 0.0);

            s.setPatternBars (bass, 1);
            expect (s.find (bass)->notes.size() == 1 && s.find (bass)->notes[0].length == 2);
            s.clips.clear();
            s.tidy();
            expect (s.patterns.empty(), "nothing is kept that no clip plays");
        }

        beginTest ("Every clip has its own notes, so changing one never changes another");
        {
            auto p = Project::fresh();
            auto& s = p.song;
            const auto drums = s.tracks[0].id, synth = s.tracks[1].id;
            auto first = *s.findClipNear (synth, 0, 1);
            s.find (first.pattern)->notes.push_back ({ 60, 0, 4, 80 });
            auto copy = first;
            copy.id = Note::newId();
            copy.start = 64;
            s.clips.push_back (copy);
            s.tidy();
            const auto* second = s.findClip (copy.id);
            expect (second->pattern != first.pattern && s.find (second->pattern)->notes.size() == 1 && s.find (second->pattern)->notes[0].id != s.find (first.pattern)->notes[0].id);
            s.find (second->pattern)->notes.clear();
            expectEquals ((int) s.find (first.pattern)->notes.size(), 1);

            // Splitting too. The second half begins with what it plays.
            auto& notes = s.find (first.pattern)->notes;
            notes.push_back ({ 62, 34, 4, 80 });
            s.split (first.id, 32);
            const auto* half = s.findClipNear (synth, 32, 1);
            expect (half->start == 32 && half->length == 32 && half->offset == 0 && s.findClip (first.id)->length == 32);
            expect (s.find (half->pattern)->bars == 2 && s.find (half->pattern)->notes.size() == 1 && s.find (half->pattern)->notes[0].start == 2);
            s.split (first.id, 7);
            expectEquals (s.findClipNear (synth, 7, 1)->offset, 7);

            // New clips stop where the next one starts, and there's none where there's no room
            const auto* room = s.addClip (drums, 64, 64);
            expect (room != nullptr && room->length == 64 && s.find (room->pattern)->bars == 1);
            expect (s.addClip (drums, 8, 16) == nullptr && s.addClip (12345, 0, 16) == nullptr);
            s.findClip (s.findClipNear (drums, 0, 1)->id)->start = 200;
            expectEquals (s.addClip (drums, 0, 100)->length, 64);
            expect (s.findClipNear (drums, 100, 1)->start == 64 && s.findClipNear (drums, 190, 1)->start == 200 && s.findClipNear (99, 0, 1) == nullptr);
        }

        beginTest ("Pasting a pattern makes a copy of its own, only where it can play and there's room");
        {
            auto s = Song::starter();
            const auto drums = s.tracks[0].id, synth = s.tracks[1].id, other = s.tracks[2].id;
            const auto first = *s.addClip (synth, 0, 32);
            s.find (first.pattern)->notes.push_back ({ 60, 0, 4, 80 });
            const auto pattern = *s.find (first.pattern);

            const auto* there = s.paste (pattern, other, 64, 32);
            expect (there != nullptr && there->start == 64 && there->length == 32);
            const auto copy = there->pattern;
            expect (copy != first.pattern && s.find (copy)->sounds (pattern) && s.find (copy)->notes[0].id != pattern.notes[0].id);
            s.find (copy)->notes[0].pitch = 62;
            expect (! s.find (copy)->sounds (pattern) && s.find (first.pattern)->notes[0].pitch == 60);

            expect (s.paste (pattern, drums, 0, 32) == nullptr && s.paste (pattern, synth, 8, 32) == nullptr && s.paste (pattern, 999999, 0, 32) == nullptr);
            expectEquals (s.paste (pattern, other, 48, 32)->length, 16);
            const auto before = s;
            s.tidy();
            expect (s == before);
        }

        beginTest ("Looping a place in the song plays every sound there");
        {
            Rig rig;
            rig.pattern (1).bars = 1;
            rig.pattern (2).bars = 1;
            rig.note (1, 60, 2, 1);
            rig.note (2, 72, 5, 1);
            rig.clip (1, 32, 16);
            rig.clip (2, 0, 64);                                   // began before the place that loops
            rig.engine.setSong (SongPlan::forPlace (rig.song, 2, 1));
            rig.engine.transport.play();
            rig.run (32);
            expectEquals (rig.sounding(), juce::String ("..x..x.........." "..x..x.........."));

            // A muted clip isn't heard, and doesn't make the song longer
            rig.song.clips[1].muted = true;
            expectEquals (rig.song.getBars(), 3);
            rig.engine.setSong (SongPlan::forPlace (rig.song, 2, 1));
            rig.run (16);
            rig.run (16);
            expectEquals (rig.sounding(), juce::String ("..x............."));
        }

        beginTest ("Shared patterns from the last version become clips on each sound's own track");
        {
            const auto text = juce::String (R"({"app":"Deadbeat","format":8,"synths":[{"name":"A","values":{}},{"name":"B","values":{}}],
                "song":{"channels":[{"kind":"drums","name":"Big drums","slot":0},{"kind":"notes","name":"Bass","slot":0},{"kind":"notes","name":"Lead","slot":1},{"kind":"audio","name":"Vox","slot":0}],
                "patterns":[{"kind":"music","name":"Pattern 1","bars":2,"parts":[{"channel":0,"steps":["x...x...x...x..."]},{"channel":1,"notes":[[40,0,4,80],[43,20,4,70]]},{"channel":2,"notes":[]}]},
                            {"kind":"music","name":"Hook","bars":1,"parts":[{"channel":2,"notes":[[70,0,4,80]]}]},{"kind":"audio","name":"Take 1","channel":3,"file":"C:\t.wav","seconds":3},
                            {"kind":"automation","name":"Fade","bars":4,"target":{"what":"volume","track":"synth1"},"points":[[0,0],[1,1]]},
                            {"kind":"music","name":"Idea","bars":1,"parts":[{"channel":1,"notes":[[50,0,4,80]]}]}],)");
            Project p;
            const auto opened = Project::fromJson (text + R"("lanes":[{"lane":5,"name":"Old","mute":true}],"clips":[[0,0,0,64],[0,1,64,32,4],[1,2,32,16],[2,3,16,8],[3,4,0,64],[1,5,64,16]]}})", p);
            expect (opened.wasOk(), opened.getErrorMessage());
            const auto& s = p.song;
            juce::StringArray names, all;
            for (const auto& t : s.tracks)
            {
                names.add (t.name);
                for (const auto& c : s.clips)
                    if (c.track == t.id)
                        all.add (t.name + (c.muted ? " muted " : " ") + juce::String (c.start) + "+" + juce::String (c.length) + "@" + juce::String (c.offset));
            }
            expectEquals (names.joinIntoString (", "), juce::String ("Big drums, Bass, Lead, Vox, Fade"));
            expectEquals (all.joinIntoString (", "), juce::String ("Big drums 0+64@0, Big drums 64+32@4, Bass 0+64@0, Bass 64+32@4, Bass muted 96+16@0, Lead 32+16@0, Lead muted 64+16@0, Vox 16+8@0, Fade 0+64@0"));
            std::set<std::uint32_t> used;
            for (const auto& c : s.clips)
                expect (used.insert (c.pattern).second, "no two clips share");
            expect (used.size() == s.patterns.size() && s.getBars() == 6);
            const auto* bass = s.find (s.findClipNear (s.tracks[1].id, 0, 1)->pattern);
            expect (bass->notes.size() == 2 && bass->bars == 2 && bass->name.isEmpty() && s.find (s.findClipNear (s.tracks[2].id, 32, 1)->pattern)->name == "Hook");
            Project again;
            expect (Project::fromJson (p.toJson(), again).wasOk());
            expectEquals (again.toJson(), p.toJson());

            // With nothing on the playlist, the first pattern starts the song and the rest wait
            expect (Project::fromJson (text + R"("clips":[]}})", p).wasOk());
            int heard = 0;
            for (const auto& c : p.song.clips)
                if (! c.muted)
                {
                    ++heard;
                    expect (c.start == 0);
                }
            expect (heard == 2 && p.song.clips.size() == 6 && p.song.getBars() == 2, juce::String (heard) + " " + juce::String ((int) p.song.clips.size()) + " " + juce::String (p.song.getBars()));
        }

        beginTest ("Songs survive a save and load");
        {
            Rig rig;
            rig.pattern (0).setHit (1, 4, 1);
            rig.pattern (0).rows[3].steps = 24;
            rig.pattern (0).setHit (3, 23, 4);
            rig.pattern (0).rows[4].steps = 12;
            rig.note (2, 61, 5, 7);
            rig.pattern (2).notes[0].volume = 33;
            rig.pattern (3).bars = 7;
            rig.pattern (3).name = "Lead \"two\"";
            rig.clip (2, 32, 60);
            rig.clip (0, 0, 160);
            rig.song.clips[0].offset = 9;
            rig.song.sections = { { "Intro", 0 }, { "Hook", 8 } };
            rig.song.tracks[2].name = "Keys";
            rig.clip (1, 0, 16);
            rig.clip (3, 0, 16);
            rig.song.clips[3].muted = true;
            rig.song.keyRoot = 9;
            rig.song.keyMinor = false;
            Project saved, loaded;
            saved.song = rig.song;
            expect (Project::fromJson (saved.toJson(), loaded).wasOk());
            expectEquals (loaded.toJson(), saved.toJson());
            expect (loaded.song.patterns[0].notes.size() == 1 && loaded.song.patterns[0].notes[0].volume == 33);
            expect (loaded.song.clips[0].pattern == loaded.song.patterns[0].id && loaded.song.clips[3].muted && ! loaded.song.clips[2].muted && loaded.song.clips[0].getEnd() == 92 && loaded.song.clips[0].offset == 9);
            expect (loaded.song.patterns[1].hasHit (1, 4) && loaded.song.sections[1].name == "Hook" && loaded.song.tracks[2].name == "Keys");
            expect (loaded.song.patterns[1].rows == saved.song.patterns[0].rows && loaded.song.patterns[1].rows[3].steps == 24);
        }

        beginTest ("A project from before the playlist opens and sounds the same");
        {
            Project old;
            expect (Project::fromJson (R"({"app":"Deadbeat","format":3,"bars":12,"pads":[{"steps":"x...x.........xx"},{"steps":"....x"}]})", old).wasOk());
            const auto steps = [&] (size_t pad) { juce::String s; for (int i = 0; i < 16; ++i) s << old.song.patterns[0].getHit ((int) pad, i); return s; };
            expectEquals (steps (0), juce::String ("1000100000000011"));
            expectEquals (steps (1), juce::String ("0000100000000000"));
            expectEquals (old.song.getBars(), 12);
            expectEquals ((int) old.song.clips.size(), 1);
            expectEquals ((int) old.song.patterns.size(), 1);
        }

        beginTest ("A project with lanes becomes one with a track for each sound");
        {
            Project p;
            const auto opened = Project::fromJson (R"({"app":"Deadbeat","format":6,"pads":[{"sample":"C:\\k.wav"}],
                "synths":[{"name":"A","label":"Sub bass","values":{}},{"name":"B","values":{}}],
                "mixer":[{"track":"kick","gainDb":-3},{"track":"input","gainDb":-5},{"track":"synth2","gainDb":-6}],
                "song":{"patterns":[{"kind":"drums","name":"Beat","steps":["x..x","","","xxxxxxxxxxxxxxxx"]},{"kind":"notes","name":"Low","synth":0,"bars":1,"notes":[[40,0,4,80]]},
                                    {"kind":"notes","name":"High","synth":1,"bars":1,"notes":[[70,0,4,80]]},{"kind":"audio","name":"Take 1","file":"C:\\t.wav","seconds":3,"track":-1},
                                    {"kind":"audio","name":"Loop","file":"C:\\l.wav","seconds":3,"track":2},{"kind":"automation","name":"Fade","target":{"what":"volume","track":"input"},"points":[[0,0],[1,1]]},
                                    {"kind":"notes","name":"Fill","synth":0,"bars":1,"notes":[[45,0,4,80]]}],
                "clips":[[0,0,0,16],[1,1,0,16],[2,2,0,16],[3,3,0,8],[4,3,16,8],[5,4,0,16],[6,5,16,16],[6,2,32,16]],
                "lanes":[{"name":"Big drums"},{"name":"Track 2"},{"name":"Keys","mute":true},{"name":"Voice"},{"name":"Track 5"},{"name":"Track 6"}]}})", p);
            expect (opened.wasOk(), opened.getErrorMessage());
            juce::StringArray names;
            for (const auto& t : p.song.tracks)
                names.add (t.name + " " + juce::String (t.slot));
            expectEquals (names.joinIntoString (", "), juce::String ("Big drums 0, Sub bass 0, Keys 1, Voice 2, Voice 4, Fade 0"));
            expect (p.mixer.tracks[0].gainDb == -3.0 && p.mixer.tracks[tracks::firstAudio + 4].gainDb == -5.0 && p.kits[0][0].path == "C:\\k.wav");
            expect (p.mixer.tracks[tracks::firstSynth + 1].mute && ! p.mixer.tracks[tracks::firstSynth].mute, "a muted lane's own sound is muted");
            const auto at = [&p] (size_t clip) -> const Pattern& { return *p.song.find (p.song.clips[clip].pattern); };
            expect (at (5).target == Target { Target::What::volume, tracks::firstAudio + 4 });
            expect (at (0).getHit (3, 15) == 1 && at (0).rows[3].steps == 16 && at (0).rows[1].isEmpty() && at (0).rows[1].steps == 16);
            expect (p.song.clips.size() == 8 && p.song.clips[7].muted && ! p.song.clips[2].muted, "its synth is heard elsewhere, so only the clip on the muted lane is");
            for (const auto& c : p.song.clips)
                expect (p.song.findTrack (c.track) != nullptr && p.song.findTrack (c.track)->kind == p.song.find (c.pattern)->kind);
            Project again;
            expect (Project::fromJson (p.toJson(), again).wasOk());
            expectEquals (again.toJson(), p.toJson());
        }

        beginTest ("Damaged tracks are made safe");
        {
            Project p;
            expect (Project::fromJson (R"({"app":"Deadbeat","format":7,"kits":7,"synths":[],"song":{"tracks":[{"kind":"notes","slot":3},{"kind":"notes","slot":3},{"kind":"??"},{"kind":"drums","slot":31},5],
                "patterns":[{"kind":"notes","track":3},{"kind":"drums","track":3,"steps":["9.x",5,"............"]},{"kind":"notes","track":77}],"clips":[[0,1,0,16],[0,3,0,16],[2,0,0,8],[1,3,0,16]]}})", p).wasOk());
            expect (p.song.tracks.size() == 3 && p.song.tracks[0].slot == 3 && p.song.tracks[1].slot == 0 && p.song.tracks[2].slot == 0 && p.synths.size() == 4);
            for (const auto& c : p.song.clips)
                expect (p.song.findTrack (c.track)->kind == p.song.find (c.pattern)->kind);
            for (const auto& q : p.song.patterns)
                if (q.kind == Pattern::Kind::drums)
                    expect (q.getHit (0, 0) == 4 && q.getHit (0, 2) == 1 && q.rows[2].steps == 12);
        }

        beginTest ("Damaged songs are made safe");
        {
            Project p;
            expect (Project::fromJson (R"({"app":"Deadbeat","format":4,"song":{"patterns":[{"kind":"notes","bars":99,"synth":50,"notes":[[900,-5,0,"loud"],[60,99999,99999,5],7]},{"kind":"drums","steps":["xx"]}],"clips":[[9,0,0,16],[0,77,-4,0],[1,0,999999,999999],"no"],"sections":[{"name":"B","bar":9},{"name":"A","bar":-2}],"keyRoot":40}})", p).wasOk());
            const auto& notes = p.song.find (p.song.clips[0].pattern)->notes;
            expectEquals ((int) notes.size(), 3);
            for (const auto& n : notes)
                expect (n.pitch >= 0 && n.pitch <= 127 && n.start >= 0 && n.length >= 1 && n.start + n.length <= Pattern::maxBars * stepsPerBar && n.volume >= 1);
            expectEquals ((int) p.song.clips.size(), 2);
            for (const auto& c : p.song.clips)
                expect (p.song.findTrack (c.track) != nullptr && c.start >= 0 && c.length >= 1);
            expect (p.song.getBars() <= Song::maxBars && p.song.sections[0].name == "A" && p.song.keyRoot == 11);
        }
    }
};

} // namespace deadbeat
