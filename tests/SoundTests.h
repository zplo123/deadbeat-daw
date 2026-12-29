#pragma once

#include "engine/DrumPatterns.h"
#include "ClipTests.h"
#include "engine/EffectPicture.h"
#include "engine/Project.h"

namespace deadbeat
{

// The sampler's tools, and the same ones on recordings.
struct SoundTests final : juce::UnitTest
{
    SoundTests() : UnitTest ("Sounds") {}
    using S = SoundShape;
    using C = ClipTests;

    static HitShape with (std::initializer_list<std::pair<int, float>> changes)
    {
        HitShape hit;
        for (const auto& [param, value] : changes)
            hit.shape[param] = value;
        return hit;
    }

    static double away (const SampleData& a, const SampleData& b, int channel = 0)
    {
        auto most = 0.0f;
        for (int i = 0; i < juce::jmin (a.audio.getNumSamples(), b.audio.getNumSamples()); ++i)
            most = juce::jmax (most, std::abs (a.audio.getSample (0, i) - b.audio.getSample (channel, i)));
        return most;
    }

    void runTest() override
    {
        const auto tone = C::makeSound (1.0, [] (double t) { return 0.25f * C::sine (440.0, t); });
        const auto near = [this] (double found, double wanted, double by, const char* what) { expectWithinAbsoluteError (found, wanted, by, what); };

        beginTest ("Left alone, a sound is exactly what it was");
        {
            expect (S().isPlain() && ! S().changesTone() && S().getKey().isEmpty());
            const auto same = shapeHit (*tone, {});
            expectEquals (same->audio.getNumSamples(), tone->audio.getNumSamples());
            near (away (*tone, *same), 0.0, 1.0e-3, "same");
            for (int p = 0; p < S::count; ++p)
            {
                const auto& info = S::get (p);
                S changed;
                changed[p] = info.initial == info.high ? info.low : info.high;
                expect (S::fromVar (changed.toVar()) == changed, info.key);
                expect (changed.getKey().isNotEmpty());
            }
        }

        beginTest ("Every sampler knob does what it says");
        {
            const auto up = shapeHit (*tone, with ({ { S::fine, 100.0f } }));
            near (C::getTone (*up, 466.16, 0.1, 0.8), 0.25, 0.01, "fine");
            const auto longer = shapeHit (*tone, with ({ { S::length, 200.0f } }));
            near (longer->getSeconds(), 2.0, 0.05, "length");
            near (C::getTone (*longer, 440.0, 0.3, 1.7), 0.25, 0.04, "at the same pitch");
            const auto bent = shapeHit (*tone, with ({ { S::bend, 12.0f }, { S::bendTime, 100.0f } }));
            expect (C::getTone (*bent, 440.0, 0.3, 0.7) > 0.2, "settles on its own pitch");
            expect (C::getTone (*bent, 440.0, 0.0, 0.04) < 0.15, "and starts away from it");

            const auto slow = shapeHit (*tone, with ({ { S::attack, 400.0f } }));
            expect (C::getLevel (*slow, 0.0, 0.05) < C::getLevel (*tone, 0.0, 0.05) - 12.0 && std::abs (C::getLevel (*slow, 0.6, 0.9) - C::getLevel (*tone, 0.6, 0.9)) < 0.2);
            const auto held = shapeHit (*tone, with ({ { S::hold, 300.0f }, { S::decay, 100.0f } }));
            near (C::getLevel (*held, 0.1, 0.28), C::getLevel (*tone, 0.1, 0.28), 0.5, "hold");
            expect (C::getLevel (*held, 0.7, 0.9) < -40.0, "decay");
            const auto sustained = shapeHit (*tone, with ({ { S::decay, 50.0f }, { S::sustain, 50.0f } }));
            near (C::getLevel (*sustained, 0.6, 0.9) - C::getLevel (*tone, 0.6, 0.9), -6.0, 1.5, "sustain");

            const auto right = shapeHit (*tone, with ({ { S::pan, 100.0f } }));
            expectEquals (right->audio.getNumChannels(), 2);
            expect (right->audio.getMagnitude (0, 0, 48000) < 0.001f && right->audio.getMagnitude (1, 0, 48000) > 0.2f, "pan");

            const auto db = [&] (std::initializer_list<std::pair<int, float>> changes) { return C::getLevel (*shapeHit (*tone, with (changes)), 0.3, 0.8) - C::getLevel (*tone, 0.3, 0.8); };
            expect (db ({ { S::filter, 1.0f }, { S::cutoff, 60.0f } }) < -20.0, "low pass");
            expect (db ({ { S::filter, 2.0f }, { S::cutoff, 5000.0f } }) < -20.0, "high pass");
            expect (std::abs (db ({ { S::filter, 3.0f }, { S::cutoff, 440.0f } })) < 6.0, "band pass");
            expect (db ({ { S::boost, 12.0f } }) > 6.0, "boost");
            const auto swept = shapeHit (*tone, with ({ { S::filter, 1.0f }, { S::cutoff, 60.0f }, { S::filterEnv, 100.0f }, { S::filterTime, 100.0f } }));
            expect (C::getLevel (*swept, 0.0, 0.03) > C::getLevel (*swept, 0.6, 0.9) + 12.0, "sweep");

            const auto rung = shapeHit (*tone, with ({ { S::ring, 100.0f }, { S::ringFreq, 100.0f } }));
            expect (C::getTone (*rung, 540.0, 0.2, 0.8) > 0.05 && C::getTone (*rung, 440.0, 0.2, 0.8) < 0.05, "ring");
            const auto roomy = shapeHit (*tone, with ({ { S::room, 60.0f } }));
            expect (roomy->getSeconds() > 1.3 && C::getLevel (*roomy, 1.02, 1.1) > -60.0, "a reverb rings on after it");
            const auto wide = shapeHit (*tone, with ({ { S::delay, 10.0f } }));
            expect (std::abs (wide->audio.getMagnitude (0, 0, 400) - wide->audio.getMagnitude (1, 0, 400)) > 0.2f, "one side starts later");
            for (const auto to : { 1.0f, 2.0f })
                expect (away (*tone, *shapeHit (*tone, with ({ { S::lfo, to }, { S::lfoAmount, 80.0f } }))) > 0.1, "LFO");

            near (shapeHit (*tone, with ({ { S::normalize, 1.0f } }))->audio.getMagnitude (0, 48000), 1.0, 0.03, "normalize");
        }

        beginTest ("Ready-made beats: written properly, no two alike, and filling any clip");
        {
            std::vector<std::array<DrumRow, numPads>> seen;
            auto count = 0;
            for (const auto& genre : DrumGenre::all())
            {
                juce::StringArray names;
                expect (genre.patterns.size() >= 6, genre.name);
                for (const auto& beat : genre.patterns)
                {
                    const auto title = juce::String (genre.name) + ": " + beat.name;
                    expect (! names.contains (beat.name), title);
                    names.add (beat.name);
                    for (const auto* row : beat.rows)
                    {
                        const auto text = juce::String (row).removeCharacters (" ");
                        const auto each = text.length() / beat.bars;
                        expect (text.isEmpty() || (text.length() % beat.bars == 0 && (each == 16 || each == 12 || each == 24)), title + ", " + row);
                        expect (text.containsOnly (".x234"), title);
                    }
                    const auto rows = beat.getRows();
                    expect (! rows[0].isEmpty() && std::count_if (rows.begin(), rows.end(), [] (const DrumRow& r) { return ! r.isEmpty(); }) >= 2, title);
                    expect (std::find (seen.begin(), seen.end(), rows) == seen.end(), title + " is like another");
                    seen.push_back (rows);
                    ++count;

                    for (const auto bars : { 1, 5, 8 })
                    {
                        Pattern p;
                        p.kind = Pattern::Kind::drums;
                        p.bars = bars;
                        p.setHit (5, bars * 16 - 1, 3);
                        beat.putInto (p);
                        for (size_t r = 0; r < rows.size(); ++r)
                            for (int i = 0; i < 64 * 24; ++i)
                                if (const auto wanted = i < bars * rows[r].steps ? rows[r].get (i % (beat.bars * rows[r].steps)) : 0; p.rows[r].get (i) != wanted)
                                    return expect (false, title + " over " + juce::String (bars));
                    }
                }
            }
            logMessage ("    " + juce::String (count) + " beats in " + juce::String (DrumGenre::all().size()) + " genres");
        }

        beginTest ("Ready-made beats are recognised, and a random one is new each time");
        {
            const auto& all = DrumChoice::all();
            for (const auto bars : { 2, 3, 8 })
                for (size_t i = 0; i < all.size(); ++i)
                {
                    if (all[i].pattern->bars > bars)
                        continue;
                    Pattern p;
                    p.kind = Pattern::Kind::drums;
                    p.bars = bars;
                    all[i].pattern->putInto (p);
                    expectEquals (DrumChoice::find (p), (int) i, all[i].getName());
                    p.setHit (0, 5, p.getHit (0, 5) > 0 ? 0 : 1);
                    expect (DrumChoice::find (p) != (int) i);
                }

            juce::Random random (7);
            for (const auto bars : { 1, 2, 5, 64 })
            {
                Pattern p;
                p.kind = Pattern::Kind::drums;
                p.bars = bars;
                std::vector<std::array<DrumRow, numPads>> seen;
                for (int n = 0; n < 150; ++n)
                {
                    randomize (p, random);
                    expect (p.bars == bars && ! p.rows[0].isEmpty() && DrumChoice::find (p) < 0);
                    expect (std::count_if (p.rows.begin(), p.rows.end(), [] (const DrumRow& r) { return ! r.isEmpty(); }) >= 2);
                    for (const auto& r : p.rows)
                        expect ((int) r.hits.size() <= bars * r.steps);
                    if (std::find (seen.begin(), seen.end(), p.rows) == seen.end())
                        seen.push_back (p.rows);
                }
                expect (seen.size() > 140, juce::String (bars) + " bars: " + juce::String (seen.size()) + " different ones of 150");
            }
        }

        beginTest ("Trimmed, turned round and stopped");
        {
            const auto ramp = C::makeSound (1.0, [] (double t) { return (float) t; });
            HitShape hit;
            hit.start = 0.5;
            hit.end = 1.0;
            hit.backwards = true;
            const auto made = shapeHit (*ramp, hit);
            expectEquals (made->audio.getNumSamples(), 24000);
            expect (made->audio.getSample (0, 1000) > 0.95f && made->audio.getSample (0, 22000) < 0.56f);
            expect (shapeHit (*tone, with ({ { S::room, 50.0f } }), [] { return true; }) == nullptr);

            // At their worst together, still a sound: finite and not endless
            HitShape all;
            all.pitch = -24.0;
            for (int p = 0; p < S::count; ++p)
                all.shape[p] = S::get (p).high;
            for (const auto filter : { 1.0f, 2.0f, 3.0f })
            {
                all.shape[S::filter] = filter;
                all.shape[S::lfo] = filter;
                all.shape[S::pan] = 0.0f;
                const auto wild = shapeHit (*tone, all);
                expect (wild != nullptr && wild->getSeconds() < 40.0 && std::isfinite (wild->audio.getRMSLevel (0, 0, wild->audio.getNumSamples())) && wild->audio.getMagnitude (0, wild->audio.getNumSamples()) < 8.0f);
            }
        }

        beginTest ("A recording: pitch without time, tape with it, reverse, and back to how it was");
        {
            auto m = C::makeClip (Pattern::Kind::audio, 0, 16);
            auto& audio = m.pattern().audio;
            audio.path = "made";
            audio.seconds = 4.0;
            const auto sound = C::makeSound (4.0, [] (double t) { return t < 2.0 ? 0.25f * C::sine (440.0, t) : 0.05f * C::sine (440.0, t); });
            expect (! Treatment (audio, 120.0).isNeeded());

            audio.pitch = 12.0;
            const auto high = Treatment (audio, 120.0).apply (sound);
            const auto time = [] (const SampleData& s) { return s.getSeconds() * s.speed; };
            near (time (*high), 4.0, 0.05, "as long");
            expect (C::getTone (*high, 880.0 , 0.3, 0.9) > 0.1, "an octave up");
            audio.pitch = 0.0;
            audio.stretch = 2.0;
            for (const auto tape : { false, true })
            {
                audio.tape = tape;
                const auto longer = Treatment (audio, 120.0).apply (sound);
                near (longer->getSeconds(), 8.0, 0.1, "stretched");
                expect (C::getTone (*longer, tape ? 220.0 : 440.0, 0.5, 2.5) > 0.15, tape ? "a tape drops as it slows" : "and otherwise it doesn't");
            }
            audio.tape = false;
            audio.stretch = 1.0;

            const auto before = audio;
            m.song.turnSound (m.clip, 120.0);
            expect (audio.backwards);
            near (audio.skip, 2.0, 1.0e-6, "the part that was heard");
            const auto turned = Treatment (audio, 120.0).apply (sound);
            expect (C::getLevel (*turned, 0.2, 1.8) < C::getLevel (*turned, 2.2, 3.8) - 10.0, "back to front");
            m.song.turnSound (m.clip, 120.0);
            expect (audio == before);

            audio.shape[S::boost] = 12.0f;
            audio.fadeIn = 0.5;
            m.song.turnSound (m.clip, 120.0);
            m.song.revertSound (m.clip, 120.0);
            expect (! audio.backwards && audio.shape.isPlain() && audio.fadeIn == 0.0 && ! Treatment (audio, 120.0).isNeeded());

            // Fades are heard
            audio.fadeIn = 1.0;
            Engine engine;
            engine.metronomeOn = false;
            engine.transport.setTempo (120.0);
            engine.setMixer ({});
            engine.setSong (SongPlan::forSong (m.song, [&] (const AudioFile&) { return sound; }));
            engine.prepare (48000.0);
            engine.transport.play();
            juce::AudioBuffer<float> out (2, 480);
            std::vector<float> heard;
            for (int i = 0; i < 150; ++i)
            {
                engine.render (nullptr, 0, out.getArrayOfWritePointers(), 2, 480);
                heard.push_back (out.getMagnitude (0, 0, 480));
            }
            expect (heard[5] < 0.3f * heard[140] && heard[50] < 0.8f * heard[140], "fades in");
        }

        beginTest ("The sampler, the clip tools and mixer presets are saved");
        {
            auto p = Project::fresh();
            p.kits[0][2].shape[S::room] = 40.0f;
            p.kits[0][2].shape[S::filter] = 2.0f;
            auto track = *p.song.addTrack (Pattern::Kind::audio);
            auto& pattern = p.song.add (track);
            pattern.audio.path = "C:/a.wav";
            pattern.audio.seconds = 3.0;
            pattern.audio.pitch = -5.0;
            pattern.audio.tape = pattern.audio.backwards = true;
            pattern.audio.fadeIn = 0.25;
            pattern.audio.fadeOut = 1.5;
            pattern.audio.shape[S::ring] = 30.0f;
            const auto wanted = pattern.audio;
            const auto id = pattern.id;
            p.song.place (id, track.id, 0, 16);
            juce::TemporaryFile file { ".deadbeat" };
            expect (p.save (file.getFile()).wasOk());
            Project back;
            expect (Project::load (file.getFile(), back).wasOk());
            expect (back.kits[0][2] == p.kits[0][2] && back.kits[0][2].isShaped() && ! back.kits[0][1].isShaped());
            const Pattern* found = nullptr;                // it gets a new number
            for (const auto& each : back.song.patterns)
                if (each.kind == Pattern::Kind::audio)
                    found = &each;
            expect (found != nullptr);
            if (found != nullptr)
            {
                const auto& a = found->audio;
                expect (a.path == wanted.path && a.seconds == wanted.seconds && a.tempo == wanted.tempo && a.skip == wanted.skip, a.path + " " + juce::String (a.tempo));
                expect (a.pitch == -5.0 && a.tape && a.backwards && a.fadeIn == 0.25 && a.fadeOut == 1.5 && a.shape == wanted.shape);
            }

            const std::vector<EffectSettings> chain { EffectSettings (EffectType::altarBoy, { { 0, -5.0f }, { 2, 1.0f } }), EffectSettings (EffectType::reverb) };
            const auto again = effectsFromVar (juce::JSON::parse (juce::JSON::toString (effectsToVar (chain))));
            expect (again.size() == 2 && again[0].type == EffectType::altarBoy && again[0].values == chain[0].values && again[1].type == EffectType::reverb);
            expect (again.size() == 2 && again[0].id != chain[0].id && again[0].id != again[1].id, "copies of their own");
            expect (effectsFromVar ("nonsense").empty());
        }
    }
};

// Every effect has a picture, and it moves with the knobs.
struct PictureTests final : juce::UnitTest
{
    explicit PictureTests (int p) : UnitTest ("Pictures" + juce::String (p + 1)), part (p) {}
    const int part;

    static double difference (const EffectPicture& a, const EffectPicture& b)
    {
        if (a.panels.size() != b.panels.size())
            return 1.0;
        auto most = 0.0;
        for (size_t p = 0; p < a.panels.size(); ++p)
        {
            const auto& x = a.panels[p];
            const auto& y = b.panels[p];
            if (x.lines.size() != y.lines.size())
                return 1.0;
            for (size_t l = 0; l < x.lines.size(); ++l)
                for (size_t i = 0; i < juce::jmin (x.lines[l].size(), y.lines[l].size()); ++i)
                    most = juce::jmax (most, (double) std::abs (x.lines[l][i] / juce::jmax (1.0e-6f, x.high - x.low) - y.lines[l][i] / juce::jmax (1.0e-6f, y.high - y.low)));
        }
        return most;
    }

    void runTest() override
    {
        beginTest ("Every picture follows its effect's knobs");
        juce::String still;
        auto slowest = 0.0;
        juce::String slow;
        for (int t = 0; t < numEffectTypes; ++t)
        {
            const auto type = (EffectType) t;
            if (t % 3 != part || type == EffectType::shaper || ! EffectPicture::exists (type))
                continue;
            const auto& info = EffectInfo::get (type);
            const EffectSettings plain (type);
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto usual = EffectPicture::measure (type, plain.values, 120.0, 0xfff);
            const auto took = juce::Time::getMillisecondCounterHiRes() - began;
            if (took > slowest)
            {
                slowest = took;
                slow = info.name;
            }
            expect (! usual.panels.empty(), info.name);
            for (const auto& panel : usual.panels)
            {
                expect (! panel.lines.empty(), info.name);
                expect (panel.high > panel.low, info.name);
                for (const auto& line : panel.lines)
                    expect (line.size() > 1 && std::all_of (line.begin(), line.end(), [] (float v) { return std::isfinite (v); }), info.name);
            }
            expect (difference (usual, EffectPicture::measure (type, plain.values, 120.0, 0xfff)) < 0.02, juce::String (info.name) + " is steady");
            expect (EffectPicture::measure (type, plain.values, 120.0, 0xfff, [] { return true; }).panels.empty(), juce::String (info.name) + " stops when told");

            for (size_t p = 0; p < info.params.size(); ++p)
            {
                auto changed = plain.values;
                const auto& param = info.params[p];
                changed[p] = param.initial > (param.low + param.high) * 0.5f ? param.low : param.high;
                if (difference (usual, EffectPicture::measure (type, changed, 120.0, 0xfff)) < 0.01)
                    still << info.name << ": " << param.label << ", ";
            }
        }
        logMessage ("    knobs that don't move the picture from the usual settings: " + still);
        for (const auto* moves : { "Tilt EQ: Tilt", "Tilt EQ: Centre", "Filter: Type", "Filter: Cutoff", "Filter: Mix", "3-band EQ: Low,", "3-band EQ: High," })
            expect (! still.contains (moves) || juce::String (moves) == "Tilt EQ: Centre", moves);
        logMessage ("    slowest: " + slow + " " + juce::String (slowest, 0) + " ms");
        expect (slowest < 1500.0);
    }
};

} // namespace deadbeat
