#pragma once

#include "engine/Export.h"
#include "engine/Treatment.h"

namespace deadbeat
{

// What the playlist does to clips and recordings.
struct ClipTests final : juce::UnitTest
{
    ClipTests() : UnitTest ("Clips") {}

    using Kind = Pattern::Kind;

    static std::shared_ptr<SampleData> makeSound (double seconds, const std::function<float (double)>& wave, double rate = 48000.0)
    {
        auto s = std::make_shared<SampleData>();
        s->path = "made";
        s->rate = rate;
        s->audio.setSize (1, (int) (seconds * rate));
        for (int i = 0; i < s->audio.getNumSamples(); ++i)
            s->audio.setSample (0, i, wave (i / rate));
        return s;
    }

    static float sine (double hz, double t)    { return (float) std::sin (juce::MathConstants<double>::twoPi * hz * t); }

    static double getLevel (const SampleData& s, double from, double to)
    {
        return juce::Decibels::gainToDecibels ((double) s.audio.getRMSLevel (0, (int) (from * s.rate), (int) ((to - from) * s.rate)));
    }

    // How much of one frequency there is, from 0 to its height
    static double getTone (const SampleData& s, double hz, double from, double to)
    {
        double re = 0.0, im = 0.0;
        const auto first = (int) (from * s.rate), last = (int) (to * s.rate);
        for (int i = first; i < last; ++i)
        {
            const auto w = 1.0 - std::cos (juce::MathConstants<double>::twoPi * (i - first) / (last - first));
            const auto angle = juce::MathConstants<double>::twoPi * hz * i / s.rate;
            re += w * s.audio.getSample (0, i) * std::cos (angle);
            im += w * s.audio.getSample (0, i) * std::sin (angle);
        }
        return 2.0 * std::sqrt (re * re + im * im) / (last - first);
    }

    struct Made { Song song; std::uint32_t clip; Pattern& pattern() { return *song.find (song.findClip (clip)->pattern); } Clip& get() { return *song.findClip (clip); } };

    static Made makeClip (Kind kind, int start, int length)
    {
        Made m;
        const auto track = *m.song.addTrack (kind);
        const auto id = m.song.add (track).id;
        m.clip = m.song.place (id, track.id, start, length).id;
        return m;
    }

    void runTest() override
    {
        beginTest ("Extending a beat adds empty bars and keeps what it repeated, while looping repeats it");
        {
            auto m = makeClip (Kind::drums, 32, 32);                      // a bar, twice
            m.pattern().setHit (0, 0, 1);
            m.pattern().rows[3].setSteps (24);
            m.pattern().setHit (3, 23, 2);
            auto looped = m;
            looped.song.resize (looped.clip, 32, 96, true);
            expect (looped.pattern().bars == 1 && looped.get().length == 64);

            m.song.resize (m.clip, 32, 96, false);
            const auto& p = m.pattern();
            expect (p.bars == 4 && m.get().length == 64 && m.get().offset == 0);
            expect (p.hasHit (0, 0) && p.hasHit (0, 16) && ! p.hasHit (0, 32) && ! p.hasHit (0, 48));
            expect (p.getHit (3, 23) == 2 && p.getHit (3, 47) == 2 && ! p.hasHit (3, 71));

            // To the left as well, by whole bars, so nothing already there moves in the song
            m.song.resize (m.clip, 24, 96, false);
            expect (m.pattern().bars == 5 && m.get().offset == 8 && m.get().start == 24);
            expect (m.pattern().hasHit (0, 16) && m.pattern().hasHit (0, 32) && ! m.pattern().hasHit (0, 0) && m.pattern().getHit (3, 47) == 2);
            m.song.resize (m.clip, 40, 48, false);                        // and shorter from both ends changes nothing in it
            expect (m.pattern().bars == 5 && m.get().offset == 24 && m.get().length == 8);
        }

        beginTest ("Extending melodies and curves");
        {
            auto m = makeClip (Kind::notes, 0, 160);
            m.pattern().bars = 4;
            m.pattern().notes = { { 60, 0, 4, 80 }, { 62, 60, 4, 80 } };
            m.song.resize (m.clip, 0, 200, false);                        // it repeated two and a half times
            expectEquals (m.pattern().bars, 13);
            expectEquals ((int) m.pattern().notes.size(), 5);
            auto c = makeClip (Kind::automation, 16, 64);
            c.pattern().bars = 4;
            c.pattern().curve.points = { { 0.0f, 0.2f }, { 1.0f, 0.8f } };
            c.pattern().curve.smooth = false;
            c.song.resize (c.clip, 0, 144, false);
            const auto& curve = c.pattern().curve;
            expectEquals (c.pattern().bars, 9);
            expectWithinAbsoluteError (curve.at (0.5f / 9.0f), 0.2f, 1.0e-4f);
            expectWithinAbsoluteError (curve.at (3.0f / 9.0f), 0.5f, 1.0e-4f);
            expectWithinAbsoluteError (curve.at (8.0f / 9.0f), 0.8f, 1.0e-4f);
        }

        beginTest ("A beat of several bars plays all of them, and is saved");
        {
            Project p = Project::fresh();
            auto& beat = p.song.patterns.empty() ? p.song.add (p.song.tracks[0]) : p.song.patterns[0];
            const auto id = beat.id;
            if (p.song.clips.empty())
                p.song.place (id, p.song.tracks[0].id, 0, 32);
            p.song.clips[0].length = 32;
            beat.setHit (0, 0, 1);
            p.song.setPatternBars (id, 2);
            expect (p.song.find (id)->hasHit (0, 16), "a longer beat starts out as the same one again");
            p.song.find (id)->setHit (0, 16, 0);
            p.song.find (id)->setHit (0, 20, 1);
            Project loaded;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expect (loaded.song.patterns[0].bars == 2 && loaded.song.patterns[0].rows == p.song.patterns[0].rows);

            Engine engine;
            engine.metronomeOn = false;
            engine.transport.setTempo (120.0);
            engine.setMixer ({});
            auto kit = std::make_shared<Kit>();
            kit->pads[0].sample = makeSound (0.01, [] (double) { return 0.5f; });
            engine.setKit (0, kit);
            engine.setSong (SongPlan::forSong (loaded.song));
            engine.prepare (48000.0);
            engine.transport.play();
            juce::AudioBuffer<float> out (2, 500);
            std::vector<int> hits;
            for (int i = 0; i < 192000 / 500; ++i)
            {
                engine.render (nullptr, 0, out.getArrayOfWritePointers(), 2, 500);
                if (out.getMagnitude (0, 0, 500) > 0.1f && (hits.empty() || i * 500 - hits.back() > 2000))
                    hits.push_back (i * 500);
            }
            expect (hits == std::vector<int> { 0, 20 * 6000 });
        }

        beginTest ("A recording can be cut from both ends and brought back, and never past the file");
        {
            auto m = makeClip (Kind::audio, 16, 32);
            m.pattern().audio.seconds = 4.0;                              // 32 steps at 120
            m.song.resizeSound (m.clip, 20.25, 40.5, 120.0);
            auto c = m.get();
            expect (c.start == 20 && c.offset == 4 && c.getEnd() == 41);
            expectWithinAbsoluteError (c.trimStart, 0.25, 1.0e-6);
            expectWithinAbsoluteError (c.trimEnd, 0.5, 1.0e-6);
            m.song.resizeSound (m.clip, 0.0, 400.0, 120.0);
            c = m.get();
            expect (c.start == 16 && c.offset == 0 && c.getEnd() == 48 && c.trimStart == 0.0 && c.trimEnd == 0.0);

            // Heard only between the cuts, and saved
            m.song.resizeSound (m.clip, 20.25, 40.5, 120.0);
            Project p, loaded;
            p.song = m.song;
            p.song.find (m.song.patterns[0].id)->audio.path = "made";
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expectWithinAbsoluteError (loaded.song.clips[0].trimStart, 0.25, 1.0e-6);
            const auto sound = makeSound (4.0, [] (double) { return 0.5f; });
            Engine engine;
            engine.metronomeOn = false;
            engine.transport.setTempo (120.0);
            engine.setMixer ({});
            engine.setSong (SongPlan::forSong (loaded.song, [&] (const AudioFile&) { return sound; }));
            engine.prepare (48000.0);
            engine.transport.play();
            juce::AudioBuffer<float> out (2, 288000);
            for (int at = 0; at < 288000; at += 480)
            {
                float* outs[] { out.getWritePointer (0, at), out.getWritePointer (1, at) };
                engine.render (nullptr, 0, outs, 2, 480);
            }
            const auto at = [&] (double step) { return out.getSample (0, (int) (step * 6000.0)); };
            expect (at (20.2) == 0.0f && at (20.35) > 0.49f && at (40.4) > 0.49f && at (40.6) == 0.0f, juce::String (at (20.2)) + " " + juce::String (at (20.35)) + " " + juce::String (at (40.4)) + " " + juce::String (at (40.6)));
        }

        beginTest ("Stretching keeps the pitch, the level and the timing");
        {
            for (const auto speed : { 0.7, 0.93, 1.15, 1.6 })
            {
                // A voice-like tone with a gap and a click in it
                const auto from = makeSound (3.0, [] (double t) { return t > 1.5 && t < 1.8 ? (t > 1.65 && t < 1.651 ? 0.9f : 0.0f) : 0.25f * (sine (196.0, t) + 0.6f * sine (392.0, t) + 0.3f * sine (588.0, t)); });
                const auto to = stretch (*from, speed);
                expectWithinAbsoluteError (to->getSeconds(), 3.0 / speed, 0.001);
                const auto kept = getTone (*to, 196.0, 0.2 / speed, 1.4 / speed) / 0.25;
                expect (kept > 0.93 && kept < 1.05, "the note at " + juce::String (speed) + ": " + juce::String (kept));
                expectWithinAbsoluteError (getLevel (*to, 0.2 / speed, 1.4 / speed), getLevel (*from, 0.2, 1.4), 0.6);
                auto loudest = 0;
                for (int i = (int) (1.56 / speed * 48000.0); i < (int) (1.74 / speed * 48000.0); ++i)
                    if (std::abs (to->audio.getSample (0, i)) > std::abs (to->audio.getSample (0, loudest)) || loudest == 0)
                        loudest = i;
                expectWithinAbsoluteError (loudest / 48000.0, 1.6505 / speed, 0.02);
            }
            const auto quiet = makeSound (0.01, [] (double) { return 0.0f; });
            expect (stretch (*quiet, 1.3) != nullptr && removeNoise (*quiet, 1.0, 0.0, 0.0) != nullptr);
            expect (stretch (*makeSound (3.0, [] (double) { return 0.1f; }), 1.3, [] { return true; }) == nullptr);
        }

        beginTest ("Locked to the tempo, a recording stays in time when that changes, and unlocked it doesn't move");
        {
            auto m = makeClip (Kind::audio, 0, 64);
            auto& audio = m.pattern().audio;
            audio.path = "made";
            audio.seconds = 8.0;
            audio.tempo = 120.0;
            const auto sound = makeSound (8.0, [] (double t) { return std::fmod (t, 0.5) < 0.004 ? 0.8f : 0.0f; });    // a click on every beat
            for (const auto bpm : { 100.0, 120.0, 150.0 })
            {
                const Treatment t (audio, bpm);
                expect (t.isNeeded() == (bpm != 120.0));
                const auto treated = t.apply (sound);
                expectEquals (m.pattern().getLength (bpm), 64);
                Engine engine;
                engine.metronomeOn = false;
                engine.transport.setTempo (bpm);
                engine.setMixer ({});
                engine.setSong (SongPlan::forSong (m.song, [&] (const AudioFile&) { return treated; }));
                engine.prepare (48000.0);
                engine.transport.play();
                juce::AudioBuffer<float> out (2, 480);
                const auto beat = 60.0 / bpm * 48000.0;
                auto worst = 0.0;
                auto wasLoud = false;
                int clicks = 0;
                for (int at = 0; at < (int) (beat * 16.0); at += 480)
                {
                    engine.render (nullptr, 0, out.getArrayOfWritePointers(), 2, 480);
                    for (int i = 0; i < 480; ++i)
                    {
                        const auto loud = std::abs (out.getSample (0, i)) > 0.4f;
                        if (loud && ! wasLoud)
                        {
                            const auto place = (at + i) / beat;
                            worst = juce::jmax (worst, std::abs (place - std::round (place)) * beat / 48.0);
                            ++clicks;
                        }
                        wasLoud = loud;
                    }
                }
                expect (clicks >= 15 && worst < 20.0, juce::String (bpm) + ": " + juce::String (clicks) + " clicks, up to " + juce::String (worst, 1) + " ms out");
            }
            audio.tempo = 0.0;
            expect (! Treatment (audio, 90.0).isNeeded());
        }

        beginTest ("Dragging the end of a recording to stretch it");
        {
            auto m = makeClip (Kind::audio, 16, 32);
            m.pattern().audio.seconds = 10.0;
            m.pattern().audio.tempo = 120.0;
            m.get().offset = 8;
            m.song.stretchSound (m.clip, 16, 64, 120.0);
            expectEquals (m.pattern().audio.stretch, 1.5);
            expectWithinAbsoluteError (m.pattern().audio.skip, 1.0, 1.0e-9);   // the same place in the file
            expect (m.get().length == 48 && m.get().offset == 0);
            m.song.stretchSound (m.clip, 16, 2000, 120.0);                      // further than it goes
            expectEquals (m.pattern().audio.stretch, 1.5);
            const auto before = m.song.clips.size();
            m.song.repeatSound (m.clip, 16 + 48 * 2 + 10);
            expect (m.song.clips.size() == before + 2 && m.song.clips.back().getEnd() == 16 + 48 * 2 + 10);
        }

        beginTest ("A stretched recording can still be cut, unstretched and put back as it was");
        {
            for (const auto tempo : { 120.0, 0.0 })
            {
                auto m = makeClip (Kind::audio, 32, 30);
                auto& audio = m.pattern().audio;
                audio.seconds = 4.0;
                audio.tempo = tempo;
                audio.skip = audio.firstSkip = 0.25;                       // 2 steps
                const auto heardFrom = [&] { const auto& c = m.get(); return m.pattern().audio.skip + m.pattern().audio.toSeconds (c.offset + c.trimStart, 120.0); };
                const auto heardTo = [&] { const auto& c = m.get(); return m.pattern().audio.skip + m.pattern().audio.toSeconds (c.offset + c.length - c.trimEnd, 120.0); };

                m.song.resizeSound (m.clip, 36.0, 60.0, 120.0);
                const auto from = heardFrom(), to = heardTo();
                for (const auto stretch : { 1.5, 0.77, 3.1, 0.5, 1.0 })
                {
                    m.song.setStretch (m.clip, stretch, 120.0);
                    expectWithinAbsoluteError (m.pattern().audio.stretch, stretch, 1.0e-9);
                    expect (m.get().start == 36 && std::abs (heardFrom() - from) < 1.0e-3 && std::abs (heardTo() - to) < 1.0e-3, juce::String (stretch));
                }
                expect (m.get().length == 24 && m.get().trimEnd < 1.0e-6);

                // Out of stretch mode, its ends show less and more of it as before
                m.song.setStretch (m.clip, 2.0, 120.0);
                expectEquals (m.get().length, 48);
                m.song.resizeSound (m.clip, 36.0, 60.0, 120.0);
                expect (m.get().length == 24 && m.pattern().audio.stretch == 2.0);
                m.song.resizeSound (m.clip, 36.0, 70.0, 120.0);
                expectEquals (m.get().length, 34);

                // Dragging a knob goes through hundreds of these, and must end up where it began
                m.song.setStretch (m.clip, 1.0, 120.0);
                const auto length = m.get().length - m.get().trimEnd;
                for (int i = 0; i <= 600; ++i)
                    m.song.setStretch (m.clip, 1.0 + std::sin (i * juce::MathConstants<double>::pi / 100.0) * 0.6, 120.0);
                m.song.setStretch (m.clip, 1.0, 120.0);
                expectWithinAbsoluteError (m.get().length - m.get().trimEnd, length, 0.01);

                m.song.setStretch (m.clip, 1.7, 120.0);
                m.pattern().audio.clean = 0.6;
                m.pattern().audio.gainDb = -6.0;
                m.song.revertSound (m.clip, 120.0);
                const auto& a = m.pattern().audio;
                expect (a.stretch == 1.0 && a.clean == 0.0 && a.gainDb == 0.0 && a.tempo == tempo);
                expect (m.get().start == 32 && m.get().length == 30 && std::abs (a.skip - 0.25) < 1.0e-6, juce::String (m.get().start) + "+" + juce::String (m.get().length) + " skipping " + juce::String (a.skip));
            }

            // Saved, and read from before stretching was kept apart
            Project p, loaded;
            p.bpm = 120.0;
            auto m = makeClip (Kind::audio, 0, 32);
            m.pattern().audio.path = "made";
            m.pattern().audio.seconds = 4.0;
            m.pattern().audio.tempo = 120.0;
            m.pattern().audio.stretch = 1.5;
            p.song = m.song;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expect (loaded.song.patterns[0].audio.stretch == 1.5 && loaded.song.patterns[0].audio.tempo == 120.0);
            auto root = juce::JSON::parse (p.toJson());
            root.getDynamicObject()->setProperty ("format", 10);
            auto& old = *root["song"]["patterns"][0].getDynamicObject();
            old.removeProperty ("stretch");
            old.removeProperty ("firstSkip");
            old.setProperty ("tempo", 180.0);
            expect (Project::fromJson (juce::JSON::toString (root), loaded).wasOk());
            const auto& audio = loaded.song.patterns[0].audio;
            expect (audio.stretch == 1.5 && audio.tempo == 120.0 && std::abs (audio.getSpeed (90.0) - 0.5) < 1.0e-9);
        }

        beginTest ("Removing noise takes out hiss and hum, and leaves the voice");
        {
            juce::Random random (3);
            const auto voice = [] (double t) { return std::fmod (t, 1.0) < 0.6 ? 0.2f * (sine (180.0, t) + 0.5f * sine (360.0, t) + 0.3f * sine (1440.0, t)) : 0.0f; };
            const auto noisy = makeSound (6.0, [&] (double t) { return voice (t) + 0.01f * (random.nextFloat() * 2.0f - 1.0f) + 0.01f * sine (60.0, t); });
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (const auto picked : { false, true })
            {
                const auto made = removeNoise (*noisy, 0.7, picked ? 0.65 : 0.0, picked ? 0.95 : 0.0);
                expectEquals (made->audio.getNumSamples(), noisy->audio.getNumSamples());
                const auto drop = getLevel (*noisy, 2.68, 2.92) - getLevel (*made, 2.68, 2.92);
                expect (drop > 18.0, "noise down by " + juce::String (drop, 1) + " dB");
                for (const auto hz : { 180.0, 360.0, 1440.0 })
                {
                    const auto kept = juce::Decibels::gainToDecibels (getTone (*made, hz, 3.1, 3.5) / getTone (*noisy, hz, 3.1, 3.5));
                    expect (std::abs (kept) < 0.7, juce::String (hz) + " Hz changed by " + juce::String (kept, 2) + " dB");
                }
                logMessage ("    gaps quieter by " + juce::String (drop, 1) + " dB" + (picked ? ", from a picked part" : ""));
            }
            logMessage ("    6 seconds cleaned twice in " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms");
            const auto same = removeNoise (*noisy, 0.05, 0.0, 0.0);
            expect (getLevel (*noisy, 2.68, 2.92) - getLevel (*same, 2.68, 2.92) < 4.0, "a little only does a little");
        }

        beginTest ("Copies go together into the first place with room, each with its own pattern");
        {
            Song s;
            const auto drums = *s.addTrack (Kind::drums), synth = *s.addTrack (Kind::notes);
            const auto a = s.place (s.add (drums).id, drums.id, 0, 16).id, b = s.place (s.add (synth).id, synth.id, 8, 16).id;
            s.place (s.add (synth).id, synth.id, 40, 8);
            const auto copied = s.copy ({ a, b });
            const auto made = s.paste (copied, 16);
            expect (made.size() == 2);
            const auto &first = *s.findClip (made[0]), &second = *s.findClip (made[1]);
            expect (first.start == 16 && second.start == 24, juce::String (first.start) + " " + juce::String (second.start));
            expect (first.pattern != s.findClip (a)->pattern && s.find (first.pattern) != nullptr);
            expect (s.paste (copied, Song::maxBars * stepsPerBar - 8).empty());
        }

        beginTest ("Consolidated clips sound the same through their channel's effects as they did before");
        {
            Project p;
            p.bpm = 120.0;
            p.song = {};
            p.synths.clear();
            p.mixer = {};
            const auto drums = *p.addTrack (Kind::drums), synth = *p.addTrack (Kind::notes), vocal = *p.addTrack (Kind::audio);
            p.synths[0] = {};
            for (auto& o : p.mixer.tracks)
                o.effects.clear();
            const auto place = [&] (const Track& t, int start, int length) -> Pattern&
            {
                auto& made = p.song.add (t);
                p.song.place (made.id, t.id, start, length);
                return made;
            };
            p.song.clips.clear();
            p.song.patterns.clear();
            place (drums, 16, 16).setHit (0, 4, 1);
            place (synth, 16, 16).notes = { { 60, 0, 4, 80 }, { 67, 8, 6, 100 } };
            for (const auto start : { 16, 28 })
            {
                auto& take = place (vocal, start, 8);
                take.audio.path = "made";
                take.audio.seconds = 3.0;
                take.audio.gainDb = start == 28 ? 6.0 : 0.0;
            }
            const auto sound = makeSound (3.0, [] (double t) { return 0.5f * sine (220.0, t); });
            for (const auto channel : { tracks::getChannel (drums), tracks::getChannel (synth), tracks::getChannel (vocal) })
            {
                p.mixer.tracks[(size_t) channel].gainDb = -9.0;
                p.mixer.tracks[(size_t) channel].effects.push_back (EffectSettings (EffectType::saturator));
            }
            std::array<KitPtr, maxDrums> kits;
            for (auto& k : kits)
            {
                auto kit = std::make_shared<Kit>();
                kit->pads[0].sample = makeSound (0.1, [] (double t) { return 0.7f * sine (90.0, t); });
                k = kit;
            }
            const auto render = [&] (ExportJob job, SamplePtr s, double* heard)
            {
                job.kits = kits;
                job.plan = SongPlan::forSong (job.project.song, [&] (const AudioFile&) { return s; });
                const juce::TemporaryFile file { ".wav" };
                expect (exportSong (job, file.getFile(), [] (double) { return true; }, heard).wasOk());
                juce::String error;
                return loadSample (file.getFile().getFullPathName(), error);
            };

            for (const auto& track : { drums, synth, vocal })
            {
                std::set<std::uint32_t> clips;
                for (const auto& c : p.song.clips)
                    if (c.track == track.id)
                        clips.insert (c.id);
                const auto channel = tracks::getChannel (track);
                const auto job = makePart (p, clips, channel);
                expectEquals (job.from, 16);
                auto seconds = 0.0;
                const auto part = render (job, sound, &seconds);
                expect (part != nullptr && seconds > 1.9);
                if (part == nullptr)
                    continue;

                ExportJob whole;
                whole.project = p;
                std::erase_if (whole.project.song.clips, [&] (const Clip& c) { return ! clips.contains (c.id); });
                const auto original = render (whole, sound, nullptr);
                Pattern joined;
                joined.kind = Kind::audio;
                joined.audio.path = "part";
                joined.audio.seconds = seconds;
                joined.audio.channel = channel;
                whole.project.song.clips.clear();
                whole.project.song.patterns = { joined };
                whole.project.song.place (joined.id, vocal.id, 16, joined.getLength (120.0));
                const auto again = render (whole, part, nullptr);
                auto worst = 0.0f, loudest = 0.0f;
                for (int i = 0; i < juce::jmin (original->audio.getNumSamples(), again->audio.getNumSamples()); ++i)
                {
                    worst = juce::jmax (worst, std::abs (original->audio.getSample (0, i) - again->audio.getSample (0, i)));
                    loudest = juce::jmax (loudest, std::abs (original->audio.getSample (0, i)));
                }
                expect (loudest > 0.02f && worst < 0.02f * loudest, track.name + ": " + juce::String (worst, 5) + " of " + juce::String (loudest, 3));
            }
        }
    }
};

} // namespace deadbeat
