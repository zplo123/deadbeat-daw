#pragma once

#include "engine/Engine.h"
#include "engine/Project.h"

namespace deadbeat
{

// Does random things to the whole engine, as someone messing around would, then stops and listens for anything left playing
struct MashTests final : juce::UnitTest
{
    MashTests (int p, int n) : UnitTest ("Mash" + juce::String (p + 1)), part (p), parts (n) {}
    const int part, parts;

    static juce::String what (Engine& engine, const Project& p)
    {
        juce::String text;
        for (int i = 0; i < 3; ++i)
        {
            const auto& scope = engine.getSynthScope (i);
            text << "[synth " << i + 1 << (scope.sounding ? " sounding" : " quiet") << (scope.held[0] != 0 || scope.held[1] != 0 ? " held" : "") << " meter "
                 << juce::String (juce::Decibels::gainToDecibels (engine.takeTrackPeak (tracks::firstSynth + i)), 0);
            for (const auto& e : p.mixer.tracks[(size_t) (tracks::firstSynth + i)].effects)
                text << " " << EffectInfo::get (e.type).name;
            text << "] ";
        }
        return text;
    }

    void runTest() override
    {
        beginTest ("Nothing keeps playing after Stop, whatever came before");
        for (int trial = part; trial < 45; trial += parts)
        {
            juce::Random random (trial * 77 + 5);
            const auto engine = std::make_unique<Engine>();
            engine->prepare (48000.0);
            engine->metronomeOn = false;
            Project p;
            for (const auto& t : std::vector<Track> (p.song.tracks))
                p.song.add (t);
            for (int i = 0; i < 12; ++i)
                p.song.patterns[(size_t) (1 + i % 3)].notes.push_back ({ 40 + random.nextInt (36), random.nextInt (60), 1 + random.nextInt (16), 80 });
            for (int i = 0; i < 4; ++i)
            {
                const auto& from = p.song.patterns[(size_t) (1 + i % 3)];
                const auto start = random.nextInt (32);
                p.song.place (from.id, p.song.tracks[(size_t) (1 + i % 3)].id, start, 1 + random.nextInt (64));
            }
            engine->setSong (SongPlan::forSong (p.song));
            engine->setMixer (p.mixer);
            for (int i = 0; i < 3; ++i)
                engine->setSynth (i, p.synths[(size_t) i]);

            juce::AudioBuffer<float> out (2, 1024);
            const auto run = [&] (int samples)
            {
                engine->render (nullptr, 0, out.getArrayOfWritePointers(), 2, samples);
                engine->collectGarbage();
                return out.getMagnitude (0, samples);
            };

            juce::String did;
            using Type = KeyEvent::Type;
            const auto& factory = SynthPatch::factory();
            for (int i = 0; i < 260; ++i)
            {
                const auto synth = random.nextInt (3), pitch = 48 + random.nextInt (24);
                for (int now = random.nextInt (4); now > 0; --now)
                {
                    const auto what = random.nextInt (15);
                    did << (char) ('a' + what);
                    switch (what)
                    {
                        case 0: case 1:  engine->holdKey (synth, pitch, 90); break;
                        case 2:          engine->releaseKeys(); break;
                        case 3:          engine->press ({ Type::down, synth, pitch, 80.0f }); break;
                        case 4:          engine->press ({ Type::up, synth, pitch }); break;
                        case 5:          engine->press ({ Type::pedal, synth, 0, (float) random.nextInt (2) }); break;
                        case 6:          engine->transport.play(); break;
                        case 7:          engine->transport.pause(); break;
                        case 8:          engine->transport.stop(); break;
                        case 9:          engine->transport.seek (random.nextInt (16)); break;
                        case 10:         engine->setSynth (synth, factory[(size_t) random.nextInt ((int) factory.size())]); break;
                        case 11:         engine->setSong (random.nextBool() ? SongPlan::forSong (p.song) : SongPlan::forPlace (p.song, synth, 2)); break;
                        case 12:         engine->auditionNotes (synth, { pitch, pitch + 7 }, 80); break;
                        default:
                        {
                            auto& track = p.mixer.tracks[(size_t) (tracks::firstSynth + synth)];
                            if (track.effects.size() < 3 && random.nextBool())
                            {
                                const auto type = (EffectType) random.nextInt (numEffectTypes);
                                if (type != EffectType::vinyl)
                                    track.effects.emplace_back (type);
                            }
                            else if (! track.effects.empty())
                                track.effects.pop_back();
                            track.mute = random.nextInt (4) == 0;
                            track.duck = random.nextBool() ? random.nextDouble() : 0.0;
                            engine->setMixer (p.mixer);
                        }
                    }
                }
                run (64 + random.nextInt (900));
            }

            // As a hand leaving the keys, then Stop
            engine->press ({ Type::pedal, 0, 0, 0.0f });
            engine->releaseKeys();
            engine->transport.stop();
            const auto button = trial % 3 == 0;                    // Stop on screen also silences echoes, at once
            if (button)
            {
                engine->silence();
                run (1024);
                run (1024);
                expect (run (1024) < 0.0003f, "Stop didn't silence trial " + juce::String (trial));
            }
            for (int i = 0; i < 48000 * 10 / 1024; ++i)
                run (1024);
            auto left = 0.0f;
            for (int i = 0; i < 100; ++i)
                left = juce::jmax (left, run (1024));
            expect (left < 0.0003f, "trial " + juce::String (trial) + " still plays at " + juce::String (juce::Decibels::gainToDecibels (left), 1) + " dB: " + what (*engine, p) + " after " + did.getLastCharacters (30));
        }
    }
};

} // namespace deadbeat
