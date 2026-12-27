#pragma once

#include "MixerTests.h"

namespace deadbeat
{

// How long this thread itself has had the processor for
double getThreadSeconds();

struct ShaperTests final : juce::UnitTest
{
    // In parts that can run at the same time
    explicit ShaperTests (int p) : UnitTest (p == 0 ? juce::String ("Shaper") : "Shaper" + juce::String (p + 1)), part (p) {}
    const int part;

    using K = ShaperKind;

    static ShaperWave wave (std::vector<ShaperWave::Point> points)    { ShaperWave w; w.points = std::move (points); return w; }
    static ShaperWave flat (float y)                                  { return wave ({ { 0.0f, y }, { 1.0f, y } }); }
    static ShaperSettings only (K kind, const ShaperWave& w, const char* length = "1 bar")
    {
        ShaperSettings s;
        auto& u = s.units.emplace_back (kind);
        for (auto& b : u.bands)
        {
            b.waves[0] = w;
            b.mix = 100.0f;
        }
        u.length = getLength (length);
        return s;
    }
    static int getLength (const juce::String& name)
    {
        for (size_t i = 0; i < shaperLengths().size(); ++i)
            if (name == shaperLengths()[i].name)
                return (int) i;
        jassertfalse;
        return 0;
    }

    // Through a new effect, from the start of the song unless it's stopped
    static std::shared_ptr<Effect> run (Stereo& s, const ShaperSettings& settings, int block = 441, bool playing = true, std::vector<int> kicks = {}, std::shared_ptr<Effect> effect = nullptr, size_t from = 0, size_t to = 0)
    {
        if (effect == nullptr)
            effect = Effect::create (EffectType::shaper, 48000.0);
        effect->makeRoom (settings);
        const EffectSettings usual (EffectType::shaper);
        to = to == 0 ? s.l.size() : to;
        for (size_t at = from; at < to; at += (size_t) block)
        {
            const auto count = (int) juce::jmin ((size_t) block, to - at);
            effect->shaper = &settings;
            for (const auto k : kicks)
                if (k >= (int) at && k < (int) at + count)
                    effect->hitKick (k - (int) at);
            effect->process (s.l.data() + at, s.r.data() + at, count, usual.values, true, 120.0, playing ? (double) at / 24000.0 : -1.0);
        }
        return effect;
    }

    void runTest() override
    {
        if (part > 0)
            return keepsWell();

        beginTest ("Curves: bends, soft points and steps, and turning them round");
        {
            auto w = wave ({ { 0.0f, 0.0f }, { 1.0f, 1.0f } });
            expectWithinAbsoluteError (w.at (0.25), 0.25, 1.0e-6);
            w.points[0].bend = 0.6f;
            expect (w.at (0.5) < 0.25 && w.at (0.0) == 0.0 && w.at (1.0) == 1.0);
            w.points[0].bend = -0.6f;
            expect (w.at (0.5) > 0.75);
            const auto step = wave ({ { 0.0f, 1.0f }, { 0.5f, 1.0f }, { 0.5f, 0.0f }, { 1.0f, 0.0f } });
            expect (step.at (0.499) == 1.0 && step.at (0.5) == 0.0 && step.at (1.0) == 0.0);

            juce::Random random (3);
            for (int k = 0; k < numShaperKinds; ++k)
                for (const auto& shape : ShaperInfo::get ((K) k).shapes)
                {
                    const auto& s = shape.wave;
                    expect (s.points.front().x == 0.0f && s.points.back().x == 1.0f && s.points.size() >= 2, shape.name);
                    auto sorted = s;
                    sorted.sort();
                    expect (sorted == s, juce::String (ShaperInfo::get ((K) k).name) + " " + shape.name + " isn't in order");

                    auto back = s, over = s, twice = s;
                    back.flipAcross();
                    over.flipOver();
                    twice.faster();
                    for (int i = 0; i < 60; ++i)
                    {
                        const auto x = random.nextDouble();
                        const auto near = [&] (double at) { return std::any_of (s.points.begin(), s.points.end(), [=] (const auto& p) { return std::abs (p.x - at) < 1.0e-4; }); };
                        if (near (x) || near (juce::jmin (1.0, x * 2.0 - std::floor (x * 2.0))))
                            continue;
                        expectWithinAbsoluteError (back.at (1.0 - x), s.at (x), 1.0e-3, shape.name);
                        expectWithinAbsoluteError (over.at (x), 1.0 - s.at (x), 1.0e-5, shape.name);
                        expectWithinAbsoluteError (twice.at (x), s.at (x * 2.0 - std::floor (x * 2.0)), 1.0e-3, shape.name);
                    }
                }

            auto stamped = wave ({ { 0.0f, 0.2f }, { 1.0f, 0.2f } });
            stamped.stamp (0.25f, 0.5f, { { 0.0f, 1.0f }, { 1.0f, 1.0f } });
            stamped.stamp (0.5f, 0.75f, { { 0.0f, 0.6f }, { 1.0f, 0.0f } });
            stamped.stamp (0.25f, 0.5f, { { 0.0f, 0.9f }, { 1.0f, 0.9f } });
            for (const auto& [x, y] : { std::pair (0.1, 0.2), { 0.24, 0.2 }, { 0.26, 0.9 }, { 0.49, 0.9 }, { 0.625, 0.3 }, { 0.76, 0.2 }, { 1.0, 0.2 } })
                expectWithinAbsoluteError (stamped.at (x), y, 0.02, "drawn at " + juce::String (x));
            stamped.stamp (0.0f, 1.0f, { { 0.0f, 0.5f }, { 1.0f, 0.5f } });
            expect (stamped.points.size() == 2 && stamped.getMiddle() == 0.5f);

            auto turned = wave ({ { 0.0f, 0.0f }, { 0.25f, 1.0f }, { 1.0f, 0.0f } });
            const auto before = turned;
            for (int i = 1; i <= 16; ++i)
            {
                turned.turn (0.0625f);
                for (const auto x : { 0.03, 0.31, 0.52, 0.78, 0.97 })
                    expectWithinAbsoluteError (turned.at (x), before.at (x - i / 16.0 - std::floor (x - i / 16.0)), 1.0e-3, juce::String (i));
            }
        }

        beginTest ("Everything is saved and read back, and damage does no harm");
        {
            for (const auto& group : ShaperSettings::presets())
            for (const auto& preset : group.presets)
            {
                const auto s = ShaperSettings::fromPreset (preset.name);
                expect (! s.units.empty(), preset.name);
                expect (ShaperSettings::fromVar (juce::JSON::parse (juce::JSON::toString (s.toVar()))) == s, juce::String (preset.name) + " changed when saved");
            }
            ShaperSettings all;
            for (int k = 0; k < numShaperKinds; ++k)
                all.units.emplace_back ((K) k);
            all.units[2].lowSplit = 200.0f;
            all.units[2].bands[1].follow = -40.0f;
            Project p, loaded;
            p.mixer.tracks[tracks::master].effects.emplace_back (EffectType::shaper);
            p.mixer.tracks[tracks::master].effects.back().rack.set (all);
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expect (loaded.mixer.tracks[tracks::master].effects.back().rack.get() == all);

            for (const auto* text : { "[]", "[5,null,\"x\"]", "{}", R"([{"kind":"volume","length":"no","bands":[{"waves":[[[9,9,9,9],["a"]]],"mix":-5,"knobs":7},3],"low":1e9,"high":-4,"solo":77}])", R"([{"kind":"time"},{"kind":"time"},{"kind":"what"}])" })
            {
                const auto s = ShaperSettings::fromVar (juce::JSON::parse (text));
                auto noise = Stereo::noise (9600, 0.3f);
                run (noise, s);
                expect (noise.isFinite() && s.units.size() <= 1, text);
            }
        }

        beginTest ("At rest, each shaper leaves the sound alone, in one band or three");
        for (int k = 0; k < numShaperKinds; ++k)
        {
            const auto kind = (K) k;
            const auto& info = ShaperInfo::get (kind);
            if (kind == K::filter || kind == K::swirl || kind == K::reverb)
                continue;                                         // these always do something
            for (const auto split : { false, true })
            {
                auto s = only (kind, flat (info.lanes[0].rest));
                if (split)
                {
                    s.units[0].lowSplit = 200.0f;
                    s.units[0].highSplit = 3000.0f;
                }
                for (const auto hz : { 50.0, 200.0, 1000.0, 3000.0, 10000.0 })
                {
                    auto tone = Stereo::sine (96000, hz, 0.25f);
                    const auto before = tone;
                    run (tone, s);
                    expectWithinAbsoluteError (toDb (tone.level (hz, 48000, 48000) / 0.25), 0.0, split ? 0.1 : 0.01, juce::String (info.name) + (split ? " split at " : " at ") + juce::String (hz));
                    if (! split && kind != K::drive)
                        for (size_t i = 100; i < 96000; i += 97)
                            expectWithinAbsoluteError (tone.l[i], before.l[i], 1.0e-4f, info.name);
                }
            }
        }

        beginTest ("Volume follows its curve in time with the song, at any block size");
        {
            auto s = ShaperSettings::fromPreset ("Sidechain");
            std::vector<float> first;
            for (const auto block : { 32, 441, 1000 })
            {
                Stereo steady (96000, 0.5f);
                run (steady, s, block);
                for (const auto beat : { 1, 2, 3 })
                {
                    expect (steady.l[(size_t) beat * 24000 + 900] < 0.01f, "quiet on the beat");
                    expectWithinAbsoluteError (steady.l[(size_t) beat * 24000 + 20000], 0.5f, 1.0e-3f);
                }
                if (first.empty())
                    first = steady.l;
                for (size_t i = 1000; i < first.size(); i += 53)                // it fades in to begin with
                    expectWithinAbsoluteError (steady.l[i], first[i], 1.0e-4f, juce::String (block) + " at " + juce::String ((int) i));
                expect (steady.roughness (0, 96000) < 0.03f, "clicks: " + juce::String (steady.roughness (0, 96000)));
            }

            // Half the curve's height is 6 dB down, and the mix is how deep it goes
            auto half = only (K::volume, flat (0.5f));
            Stereo steady (9600, 0.5f);
            run (steady, half);
            expectWithinAbsoluteError (steady.l[9000], 0.25f, 1.0e-4f);
            half.units[0].bands[1].mix = 50.0f;
            Stereo mixed (9600, 0.5f);
            run (mixed, half);
            expectWithinAbsoluteError (mixed.l[9000], 0.375f, 1.0e-4f);
        }

        beginTest ("Restarting on kicks and on hits, once each");
        {
            auto s = ShaperSettings::fromPreset ("Kick ducking");
            Stereo steady (96000, 0.5f);
            run (steady, s, 441, true, { 30011, 60007 });
            expect (steady.l[20000] > 0.499f && steady.l[30000] > 0.499f, "waits for the first");
            expect (steady.l[30011 + 700] < 0.01f && steady.l[30011 + 23500] > 0.49f && steady.l[59000] > 0.499f);
            expect (steady.l[60007 + 700] < 0.01f && steady.l[95000] > 0.499f);

            s.units[0].restart = ShaperUnit::onHits;
            auto drums = Stereo::sine (96000, 200.0, 1.0f);
            for (size_t i = 0; i < drums.l.size(); ++i)
                drums.l[i] = drums.r[i] *= 0.6f * (float) std::exp (-(double) (i % 32000) / 9000.0);
            const auto before = drums;
            run (drums, s);
            for (const size_t hit : { 32000, 64000 })
            {
                expect (drums.rms (hit + 300, 1000) < 0.1 * before.rms (hit + 300, 1000), "ducks at each hit");
                expect (drums.rms (hit + 26000, 4000) > 0.9 * before.rms (hit + 26000, 4000), "and only there");
            }
        }

        beginTest ("Time: half speed, repeats and reverse play exactly the right part");
        {
            // A sound whose value says when it was made
            const auto ramp = [] { Stereo s (192000); for (size_t i = 0; i < s.l.size(); ++i) s.l[i] = s.r[i] = (float) i * 1.0e-5f; return s; };
            const auto when = [] (const Stereo& s, double beat) { return s.l[(size_t) (beat * 24000.0)] * 1.0e5 / 24000.0; };
            const auto shape = [] (const char* called) { for (const auto& s : ShaperInfo::get (K::time).shapes) if (juce::String (s.name) == called) return s.wave; return ShaperWave(); };

            auto s = ramp();
            run (s, only (K::time, shape ("Half-time")));
            for (const auto beat : { 0.5, 1.5, 3.9, 4.5, 6.0 })
                expectWithinAbsoluteError (when (s, beat), beat < 4.0 ? beat * 0.5 : 4.0 + (beat - 4.0) * 0.5, 0.002, "half-time at " + juce::String (beat));

            s = ramp();
            run (s, only (K::time, shape ("Repeat four")));
            for (const auto beat : { 0.5, 1.5, 2.5, 3.5, 4.5, 5.5 })
                expectWithinAbsoluteError (when (s, beat), std::floor (beat / 4.0) * 4.0 + 0.5, 0.002, "repeat at " + juce::String (beat));

            s = ramp();
            run (s, only (K::time, shape ("Reverse")));
            expectWithinAbsoluteError (when (s, 5.0), 3.0, 0.002);          // the last two beats, backwards
            expectWithinAbsoluteError (when (s, 3.0), 1.0, 0.002);

            s = ramp();
            run (s, only (K::time, shape ("Tape stop")));
            expect (when (s, 3.99) - when (s, 3.9) < 0.01 && when (s, 1.5) > 1.499, "stops");

            auto tone = Stereo::sine (192000, 200.0, 0.4f);
            run (tone, only (K::time, shape ("Repeat eight")));
            expect (tone.roughness (1000, 192000) < 0.05f, "jumps click: " + juce::String (tone.roughness (1000, 192000)));
        }

        beginTest ("The others move the sound the way their curves say");
        {
            const auto gain = [] (const ShaperSettings& s, double hz, float level = 0.1f)
            {
                auto tone = Stereo::sine (96000, hz, level);
                run (tone, s);
                return toDb (tone.level (hz, 48000, 48000) / level);
            };
            auto f = only (K::filter, flat (0.5f));                 // 640 Hz
            expect (gain (f, 100.0) > -1.0 && gain (f, 6400.0) < -40.0, "low pass");
            for (auto& b : f.units[0].bands)
                b.knobs[0] = 3.0f;
            expect (gain (f, 6400.0) > -1.5 && gain (f, 64.0) < -60.0, "high pass");

            const auto drive = [] (int style, float y)
            {
                auto s = only (K::drive, flat (y));
                for (auto& b : s.units[0].bands)
                    b.knobs[0] = (float) style;
                auto tone = Stereo::sine (96000, 1000.0, 0.25f);
                run (tone, s);
                return tone;
            };
            for (int style = 0; style < 6; ++style)
            {
                const auto s = drive (style, 0.6f);
                const auto extra = std::sqrt (juce::jmax (0.0, 2.0 * s.rms (48000, 48000) * s.rms (48000, 48000) - std::pow (s.level (1000.0, 48000, 48000), 2.0)));
                expect (toDb (extra / 0.25) > -26.0, "style " + juce::String (style) + " adds overtones: " + juce::String (toDb (extra / 0.25)));
                const auto change = toDb (s.rms (48000, 48000) / (0.25 / std::sqrt (2.0)));
                logMessage ("    drive " + juce::String (style) + " changes the level by " + juce::String (change, 1) + " dB");
                expect (std::abs (change) < 9.0);
            }
            auto high = only (K::drive, flat (0.6f));
            auto alias = Stereo::sine (96000, 5000.0, 0.25f);
            run (alias, high);
            logMessage ("    folded overtone " + juce::String (toDb (alias.level (3000.0, 48000, 48000) / alias.level (5000.0, 48000, 48000)), 1) + " dB");
            expect (alias.level (3000.0, 48000, 48000) < 0.03 * alias.level (5000.0, 48000, 48000), "folds back");

            auto crushed = Stereo::sine (48000, 440.0, 0.9f);
            run (crushed, only (K::crush, flat (1.0f / 15.0f)));           // 2 bits
            std::set<int> levels;
            for (size_t i = 5000; i < 48000; ++i)
                levels.insert (juce::roundToInt (crushed.l[i] * 1000.0f));
            expectEquals ((int) levels.size(), 5);

            auto octave = Stereo::sine (96000, 320.0, 0.3f);
            run (octave, only (K::pitch, flat (0.75f)));
            expect (octave.level (640.0, 48000, 48000) > 0.2 && octave.level (320.0, 48000, 48000) < 0.05, "an octave up");

            auto left = Stereo::sine (48000, 300.0, 0.3f);
            run (left, only (K::pan, flat (1.0f)));
            expect (left.level (300.0, 24000, 24000) > 0.4 && std::abs (left.r[40000]) < 1.0e-5f, "all the way left, with both sides in it");

            auto sides = Stereo::noise (48000, 0.3f);
            run (sides, only (K::width, flat (0.0f)));
            for (size_t i = 5000; i < 48000; i += 101)
                expectWithinAbsoluteError (sides.l[i], sides.r[i], 1.0e-6f);

            Stereo quiet (96000, 0.0001f);
            run (quiet, only (K::noise, flat (1.0f)));
            expect (quiet.rms (48000, 48000) > 0.02, "noise");

            auto wash = Stereo::noise (96000, 0.3f);
            std::fill (wash.l.begin() + 24000, wash.l.end(), 0.0f);
            std::fill (wash.r.begin() + 24000, wash.r.end(), 0.0f);
            run (wash, only (K::reverb, flat (1.0f)));
            expect (wash.rms (36000, 12000) > 0.005, "reverb");

            // Louder sound pushes the curve
            auto follow = only (K::volume, flat (0.2f));
            for (auto& b : follow.units[0].bands)
                b.follow = 100.0f;
            Stereo loud (48000, 1.0f), soft (48000, 0.001f);
            run (loud, follow);
            run (soft, follow);
            expect (loud.l[40000] > 0.9f && std::abs (soft.l[40000] - 0.0002f) < 1.0e-5f);

            // A band by itself
            auto split = only (K::volume, flat (1.0f));
            split.units[0].lowSplit = 200.0f;
            split.units[0].bands[ShaperUnit::low].waves[0] = flat (0.0f);
            expect (gain (split, 40.0) < -30.0 && gain (split, 2000.0) > -0.2, "only the lows");
            split.units[0].solo = ShaperUnit::low;
            split.units[0].bands[ShaperUnit::low].waves[0] = flat (1.0f);
            expect (gain (split, 40.0) > -0.5 && gain (split, 2000.0) < -60.0, "solo");
        }

    }

    void changesQuietly()
    {
        beginTest ("Adding, moving, switching and splitting shapers while it plays never clicks");
        {
            juce::Random random (11);
            auto tone = Stereo::sine (480000, 150.0, 0.3f);
            ShaperSettings s;
            std::shared_ptr<Effect> effect;
            for (size_t at = 0; at < tone.l.size(); at += 9600)
            {
                const auto kind = std::array { K::volume, K::pan, K::width, K::drive } [(size_t) random.nextInt (4)];
                if (s.find (kind) == nullptr)
                    s.units.push_back (only (kind, flat (kind == K::drive ? 0.1f : 0.6f)).units[0]);
                else if (random.nextInt (3) == 0)
                    std::reverse (s.units.begin(), s.units.end());
                else if (random.nextBool())
                    s.find (kind)->on = ! s.find (kind)->on;
                else if (random.nextBool())
                    s.find (kind)->lowSplit = s.find (kind)->hasLow() ? ShaperUnit::noLow : 300.0f;
                else
                    s.units.erase (s.units.begin());
                effect = run (tone, s, 480, true, {}, effect, at, at + 9600);
                if (const auto rough = tone.roughness (at > 0 ? at - 1 : 0, at + 9600); rough > 0.05f)
                {
                    juce::String now;
                    for (const auto& u : s.units)
                        now << " " << ShaperInfo::get (u.kind).key << (u.on ? "" : " off") << (u.hasLow() ? " split" : "");
                    for (size_t i = at + 1; i < at + 9600; ++i)
                        if (std::abs (tone.l[i] - tone.l[i - 1]) > 0.05f)
                            now << " @" << (int) (i - at) << ":" << juce::String (tone.l[i - 1], 3) << ">" << juce::String (tone.l[i], 3);
                    logMessage ("    " + juce::String ((int) (at / 9600)) + " jumps by " + juce::String (rough, 3) + ":" + now);
                }
            }
            expect (tone.roughness (0, 480000) < 0.05f, juce::String (tone.roughness (0, 480000)));
        }
    }

    void keepsWell()
    {
        if (part == 1)
            changesQuietly();

        beginTest ("Every shaper at any setting stays sane, and dies away when the sound stops");
        {
            juce::Random random (21 + part);
            for (int trial = part; trial < 45; trial += 3)
            {
                ShaperSettings s;
                for (int i = 1 + random.nextInt (3); i > 0; --i)
                {
                    const auto kind = (K) ((trial + i) % numShaperKinds);
                    if (s.find (kind) != nullptr)
                        continue;
                    auto& u = s.units.emplace_back (kind);
                    const auto& info = ShaperInfo::get (kind);
                    u.length = random.nextInt (14);
                    u.restart = random.nextInt (3);
                    u.once = random.nextInt (4) == 0;
                    u.smooth = random.nextBool() ? 0.0f : random.nextFloat() * 100.0f;
                    u.lowSplit = random.nextBool() ? ShaperUnit::noLow : 30.0f + 500.0f * random.nextFloat();
                    u.highSplit = random.nextBool() ? ShaperUnit::noHigh : 1000.0f + 15000.0f * random.nextFloat();
                    for (auto& b : u.bands)
                    {
                        for (auto& w : b.waves)
                        {
                            w.points.clear();
                            for (int p = 2 + random.nextInt (12); p > 0; --p)
                                w.points.push_back ({ random.nextFloat(), random.nextFloat(), random.nextFloat() * 1.8f - 0.9f, random.nextBool() });
                            w.sort();
                        }
                        for (size_t k = 0; k < info.knobs.size(); ++k)
                            b.knobs[k] = juce::jmap (random.nextFloat(), info.knobs[k].low, info.knobs[k].high);
                        b.follow = random.nextFloat() * 200.0f - 100.0f;
                    }
                }
                auto noise = Stereo::noise (48000 * 24, 0.4f, trial + 1);
                std::fill (noise.l.begin() + 48000 * 2, noise.l.end(), 0.0f);
                std::fill (noise.r.begin() + 48000 * 2, noise.r.end(), 0.0f);
                run (noise, s, 512, random.nextBool(), { 5000, 40000 });
                juce::String what;
                for (const auto& u : s.units)
                    what << " " << ShaperInfo::get (u.kind).name << " " << shaperLengths()[(size_t) u.length].name;
                expect (noise.isFinite() && noise.peak() < 100.0f, "reached " + juce::String (noise.peak()) + ":" + what);
                expect (noise.rms (48000 * 21, 48000 * 3) < 0.002, "still at " + juce::String (toDb (noise.rms (48000 * 21, 48000 * 3))) + " dB:" + what);
            }
        }

        beginTest ("The picture behind the curve shows what comes in and goes out");
        {
            Stereo steady (96000, 0.5f);
            const auto effect = run (steady, ShaperSettings::fromPreset ("Sidechain"));
            const auto& unit = effect->getScope()->units[(size_t) K::volume];
            expectWithinAbsoluteError (unit.in[100].load(), 0.5f, 1.0e-3f);
            expect (unit.out[8].load() < 0.02f && unit.out[230].load() > 0.49f);
            expect (unit.place.load() > 0.9f);
            Stereo silence (48000 * 6);
            run (silence, ShaperSettings::fromPreset ("Sidechain"), 441, true, {}, effect);
            expect (unit.place.load() < 0.0f, "it stops pointing at the curve once there's been no sound for a while");
        }

        beginTest ("In the mixer: your kick restarts it, and one on the master stays with the sound");
        {
            MixerSettings settings;
            auto& synth = settings.tracks[tracks::firstSynth].effects;
            synth.emplace_back (EffectType::shaper);
            synth.back().rack.set (ShaperSettings::fromPreset ("Kick ducking"));
            MixerPlanner planner;
            Mixer mixer;
            planner.prepare (48000.0);
            mixer.prepare (48000.0);
            mixer.setPlan (planner.make (settings));
            expect (planner.getScope (synth.back().id) != nullptr);
            std::vector<float> out;
            for (int at = 0; at < 48000; at += 480)
            {
                mixer.clear (480);
                auto& track = mixer.getTrack (tracks::firstSynth);
                for (int i = 0; i < 480; ++i)
                {
                    track.setSample (0, i, 0.2f);
                    track.setSample (1, i, 0.2f);
                }
                if (at == 9600)
                    mixer.hitKick (0, 100);
                mixer.process (480, 120.0, at / 24000.0);
                for (int i = 0; i < 480; ++i)
                    out.push_back (mixer.getTrack (tracks::master).getSample (0, i));
            }
            const auto usual = out[9000];
            expect (usual > 0.05f && out[9600 + 100 + 600] < 0.02f * usual && out[47000] > 0.98f * usual);
        }

        beginTest ("Speed");
        {
            // This thread's own processor time, so other programs and tests running beside it don't count
            const auto measure = [&] (const juce::String& what, const ShaperSettings& s)
            {
                auto noise = Stereo::noise (48000 * 10, 0.3f);
                const auto from = getThreadSeconds();
                run (noise, s, 256);
                const auto percent = (getThreadSeconds() - from) * 10.0;
                logMessage ("    " + what + ": " + juce::String (percent, 2) + "% of one core");
                return percent;
            };
            ShaperSettings all;
            for (int k = 0; k < numShaperKinds; ++k)
            {
                auto one = only ((K) k, ShaperInfo::get ((K) k).shapes[0].wave);
                measure (ShaperInfo::get ((K) k).name, one);
                all.units.push_back (one.units[0]);
            }
            for (auto& u : all.units)
            {
                u.lowSplit = 200.0f;
                u.highSplit = 3000.0f;
            }
            expect (measure ("All eleven in three bands", all) < 60.0);
        }
    }
};

} // namespace deadbeat
