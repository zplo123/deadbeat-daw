#pragma once

#include "engine/Engine.h"
#include "engine/Project.h"
#include <iostream>
#include <set>

namespace deadbeat
{

struct Stereo
{
    std::vector<float> l, r;
    Stereo (size_t n, float value = 0.0f) : l (n, value), r (n, value) {}

    static Stereo sine (size_t n, double hz, float level, double rate = 48000.0)
    {
        Stereo s (n);
        for (size_t i = 0; i < n; ++i)
            s.l[i] = s.r[i] = level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / rate);
        return s;
    }

    static Stereo noise (size_t n, float level, int seed = 1)
    {
        Stereo s (n);
        juce::Random random (seed);
        for (size_t i = 0; i < n; ++i)
        {
            s.l[i] = level * (random.nextFloat() * 2.0f - 1.0f);
            s.r[i] = level * (random.nextFloat() * 2.0f - 1.0f);
        }
        return s;
    }

    void run (Effect& effect, const EffectValues& values, bool on = true, double bpm = 120.0, size_t from = 0, size_t to = 0, int block = 441)
    {
        to = to == 0 ? l.size() : to;
        for (size_t at = from; at < to; at += (size_t) block)
            effect.process (l.data() + at, r.data() + at, (int) juce::jmin ((size_t) block, to - at), values, on, bpm);
    }

    // Level of one frequency, from a whole number of cycles
    double level (double hz, size_t from, size_t count, double rate = 48000.0) const
    {
        std::complex<double> sum;
        for (size_t i = 0; i < count; ++i)
            sum += (double) l[from + i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * (double) i / rate);
        return 2.0 * std::abs (sum) / (double) count;
    }

    double rms (size_t from, size_t count) const
    {
        double sum = 0.0;
        for (size_t i = from; i < from + count; ++i)
            sum += (double) l[i] * l[i];
        return std::sqrt (sum / (double) count);
    }

    float peak() const
    {
        float p = 0.0f;
        for (size_t i = 0; i < l.size(); ++i)
            p = juce::jmax (p, std::abs (l[i]), std::abs (r[i]));
        return p;
    }

    bool isFinite() const
    {
        const auto fine = [] (float x) { return std::isfinite (x); };
        return std::all_of (l.begin(), l.end(), fine) && std::all_of (r.begin(), r.end(), fine);
    }

    // Biggest jump between neighbouring samples
    float roughness (size_t from, size_t to) const
    {
        float p = 0.0f;
        for (size_t i = from + 1; i < to; ++i)
            p = juce::jmax (p, std::abs (l[i] - l[i - 1]));
        return p;
    }
};

inline double toDb (double gain)    { return 20.0 * std::log10 (juce::jmax (1.0e-12, gain)); }

struct EffectTests final : juce::UnitTest
{
    EffectTests() : UnitTest ("Effects") {}

    void runTest() override
    {
        using E = EffectType;

        beginTest ("EQ: flat changes nothing, and the sound matches the curve on screen");
        {
            const EffectSettings flat (E::eq);
            auto effect = Effect::create (E::eq, 48000.0);
            auto s = Stereo::noise (9600, 0.5f);
            const auto before = s;
            s.run (*effect, flat.values);
            for (size_t i = 0; i < s.l.size(); ++i)
                expectWithinAbsoluteError (s.l[i], before.l[i], 1.0e-5f);

            const EffectSettings busy (E::eq, { { eq::lowCut, 60.0f }, { eq::lowGain, 5.0f }, { eq::freq1, 500.0f }, { eq::gain1, -9.0f }, { eq::q1, 3.0f },
                                                { eq::freq2, 3000.0f }, { eq::gain2, 6.0f }, { eq::highGain, -4.0f }, { eq::highCut, 12000.0f } });
            const auto curve = designEq (busy.values, 48000.0);
            for (const auto hz : { 30.0, 100.0, 500.0, 1000.0, 3000.0, 9000.0, 15000.0 })
            {
                double expected = 1.0;
                for (const auto& f : curve)
                    expected *= f.getMagnitude (hz, 48000.0);
                effect = Effect::create (E::eq, 48000.0);
                auto tone = Stereo::sine (96000, hz, 0.25f);
                tone.run (*effect, busy.values);
                expectWithinAbsoluteError (toDb (tone.level (hz, 48000, 48000) / 0.25), toDb (expected), 0.05);
            }

            const EffectSettings bell (E::eq, { { eq::freq2, 1000.0f }, { eq::gain2, 6.0f } });
            expectWithinAbsoluteError (toDb (designEq (bell.values, 48000.0)[4].getMagnitude (1000.0, 48000.0)), 6.0, 0.001);
            const EffectSettings shelves (E::eq, { { eq::lowGain, 7.0f }, { eq::highGain, -5.0f } });
            const auto f = designEq (shelves.values, 48000.0);
            expectWithinAbsoluteError (toDb (f[2].getMagnitude (1.0, 48000.0)), 7.0, 0.01);
            expectWithinAbsoluteError (toDb (f[5].getMagnitude (23900.0, 48000.0)), -5.0, 0.01);
        }

        beginTest ("Compressor: 12 dB over at 4:1 loses 9 dB, and quiet sound passes untouched");
        {
            const EffectSettings c (E::compressor, { { 4, 0.0f } });
            auto effect = Effect::create (E::compressor, 48000.0);
            Stereo s (48000, juce::Decibels::decibelsToGain (-6.0f));
            s.run (*effect, c.values);
            expectWithinAbsoluteError (toDb (s.l.back()), -15.0, 0.05);
            expectWithinAbsoluteError ((double) effect->reduction.take(), 9.0, 0.05);
            effect = Effect::create (E::compressor, 48000.0);
            Stereo quiet (9600, 0.05f);
            quiet.run (*effect, c.values);
            expectWithinAbsoluteError (quiet.l.back(), 0.05f, 1.0e-6f);
        }

        beginTest ("Limiter: nothing passes the ceiling, and sound under it only arrives later");
        for (const auto gain : { 0.0f, 24.0f })
        {
            const EffectSettings lim (E::limiter, { { 0, gain }, { 1, -1.0f }, { 2, 10.0f } });
            auto effect = Effect::create (E::limiter, 48000.0);
            auto s = Stereo::noise (96000, gain > 0.0f ? 1.0f : 0.5f);
            s.l[5000] = gain > 0.0f ? 4.0f : 0.5f;
            const auto before = s;
            s.run (*effect, lim.values);
            const auto top = juce::Decibels::decibelsToGain (-1.0f);
            std::fill_n (s.l.begin(), 600, 0.0f);   // it fades in over the first 10 ms
            std::fill_n (s.r.begin(), 600, 0.0f);
            expect (s.peak() <= top + 1.0e-6f, "reached " + juce::String (s.peak()));
            if (gain > 0.0f)
                expect (s.rms (48000, 48000) > 0.4 * top, "limiting too hard");
            else
                for (size_t i = 2000; i < s.l.size(); ++i)
                    expectWithinAbsoluteError (s.l[i], before.l[i - (size_t) effect->getLatency()], 1.0e-6f);
        }

        beginTest ("Delay: echoes land on the beat, each quieter by the feedback");
        {
            const EffectSettings d (E::delay, { { 0, 3.0f }, { 1, 50.0f }, { 2, 20.0f }, { 3, 20000.0f }, { 4, 100.0f } });
            auto effect = Effect::create (E::delay, 48000.0);
            Stereo s (48000);
            s.l[600] = 1.0f;   // once it has faded in
            s.run (*effect, d.values, true, 120.0);
            const auto loudestAt = [&] (size_t from, size_t to) { return std::distance (s.l.begin(), std::max_element (s.l.begin() + (int) from, s.l.begin() + (int) to)); };
            expectEquals ((int) loudestAt (700, 20000), 600 + 12000);
            expectEquals ((int) loudestAt (20000, 30000), 600 + 24000);
            expect (s.l[24600] < 0.55f * s.l[12600] && s.l[24600] > 0.3f * s.l[12600]);
        }

        beginTest ("Reverb: dies away in the time it says, in stereo, at a sensible level");
        for (const auto seconds : { 0.8f, 3.0f })
        {
            const EffectSettings rv (E::reverb, { { 0, seconds }, { 4, 20000.0f }, { 6, 100.0f } });
            auto effect = Effect::create (E::reverb, 48000.0);
            const auto second = (size_t) 48000;
            Stereo s (second * 5);
            const auto burst = Stereo::noise (second, 0.5f);
            std::copy (burst.l.begin(), burst.l.end(), s.l.begin());
            std::copy (burst.r.begin(), burst.r.end(), s.r.begin());
            s.run (*effect, rv.values);
            const auto early = toDb (s.rms (second + 9600, 4800)), late = toDb (s.rms (second + 9600 + (size_t) (seconds * 24000.0f), 4800));
            logMessage ("    " + juce::String (seconds, 1) + " s: level " + juce::String (toDb (s.rms (second / 2, second / 2) / burst.rms (0, second)), 1)
                        + " dB against the dry sound, lost " + juce::String (early - late, 1) + " dB in half the decay time (30 expected)");
            expectWithinAbsoluteError (early - late, 30.0, 5.0);
            double difference = 0.0;
            for (size_t i = 0; i < second; ++i)
                difference += std::abs (s.l[i] - s.r[i]);
            expect (difference > 100.0);
        }

        beginTest ("Saturator: clean when quiet, no offset, and little aliasing when driven hard");
        {
            const EffectSettings gentle (E::saturator, { { 0, 0.0f } });
            auto effect = Effect::create (E::saturator, 48000.0);
            auto quiet = Stereo::sine (48000, 1000.0, 0.01f);
            quiet.run (*effect, gentle.values);
            expectWithinAbsoluteError (toDb (quiet.level (1000.0, 24000, 24000) / 0.01), 0.0, 0.05);

            for (int style = 0; style < 4; ++style)
            {
                const EffectSettings hot (E::saturator, { { 0, 18.0f }, { 1, (float) style } });
                effect = Effect::create (E::saturator, 48000.0);
                auto s = Stereo::sine (96000, 5000.0, 0.5f);
                s.run (*effect, hot.values);
                double sum = 0.0;
                for (size_t i = 48000; i < 96000; ++i)
                    sum += s.l[i];
                expectWithinAbsoluteError (sum / 48000.0, 0.0, 0.002);
                // The 9th harmonic, 45 kHz, would fold back to 3 kHz
                const auto alias = toDb (s.level (3000.0, 48000, 48000) / s.level (5000.0, 48000, 48000));
                logMessage ("    style " + juce::String (style) + ": folded harmonic at " + juce::String (alias, 1) + " dB");
                expect (alias < -50.0);
            }
        }

        beginTest ("Every effect: no dry change at 0% mix, clickless on and off, sane at any setting and block size");
        for (int t = 0; t < numEffectTypes; ++t)
        {
            const auto type = (E) t;
            const auto& info = EffectInfo::get (type);
            const EffectSettings settings (type);

            if (info.mixParam >= 0)
            {
                auto dry = settings.values;
                dry[(size_t) info.mixParam] = 0.0f;
                auto effect = Effect::create (type, 48000.0);
                auto s = Stereo::noise (9600, 0.5f);
                const auto before = s;
                s.run (*effect, dry);
                const auto late = (size_t) effect->getLatency();
                expect (late < 4800, juce::String (info.name) + " is " + juce::String (late) + " samples late");
                for (size_t i = juce::jmax ((size_t) 1000, late); i < s.l.size(); ++i)
                    expectEquals (s.l[i], before.l[i - late]);
            }

            auto effect = Effect::create (type, 48000.0);
            auto tone = Stereo::sine (96000, 100.0, 0.4f);
            const auto natural = tone.roughness (0, 96000);
            tone.run (*effect, settings.values, true, 120.0, 0, 30000);
            tone.run (*effect, settings.values, false, 120.0, 30000, 60000);
            expect (effect->isIdle());
            tone.run (*effect, settings.values, true, 120.0, 60000, 96000);
            // Some effects are rough by nature, so switching must be no worse than leaving them on
            auto steady = Stereo::sine (96000, 100.0, 0.4f);
            steady.run (*Effect::create (type, 48000.0), settings.values);
            expect (tone.roughness (2000, 96000) < 3.0f * juce::jmax (natural, steady.roughness (2000, 96000)), juce::String (info.name) + " clicks");

            juce::Random random (t + 7);
            for (const auto rate : { 44100.0, 192000.0 })
            {
                effect = Effect::create (type, rate);
                auto s = Stereo::noise (200000, 0.5f, t);
                auto values = settings.values;
                for (size_t at = 0; at < s.l.size();)
                {
                    for (size_t p = 0; p < info.params.size(); ++p)
                        if (random.nextInt (4) == 0)
                            values[p] = juce::jmap (random.nextFloat(), info.params[p].low, info.params[p].high);
                    const auto to = juce::jmin (s.l.size(), at + 1 + (size_t) random.nextInt (4000));
                    s.run (*effect, values, random.nextInt (5) > 0, 60.0 + random.nextInt (120), at, to, 1 + random.nextInt (700));
                    at = to;
                }
                const auto peak = s.peak();
                expect (std::isfinite (peak) && peak < 200.0f, juce::String (info.name) + " reached " + juce::String (peak));
            }
        }

        beginTest ("A broken value never silences an effect for good");
        for (int t = 0; t < numEffectTypes; ++t)
            for (const auto bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1.0e30f })
            {
                auto effect = Effect::create ((E) t, 48000.0), same = Effect::create ((E) t, 48000.0);
                const EffectSettings settings ((E) t);
                auto broken = Stereo::noise (48000, 0.2f), fine = broken;
                broken.l[9000] = bad;
                broken.run (*effect, settings.values);
                fine.run (*same, settings.values);
                expect (broken.isFinite(), EffectInfo::get ((E) t).name);
                expect (broken.rms (36000, 12000) > 0.5f * fine.rms (36000, 12000), juce::String (EffectInfo::get ((E) t).name) + " went quiet");
            }

        beginTest ("A silent effect goes to sleep and wakes up unchanged");
        {
            auto effect = Effect::create (E::compressor, 48000.0);
            const EffectSettings c (E::compressor);
            Stereo s (48000 * 3);
            s.run (*effect, c.values);
            Stereo loud (9600, 0.05f);
            loud.run (*effect, c.values);
            expectWithinAbsoluteError (loud.l[5], 0.05f, 1.0e-4f);
        }
    }
};

// Plays a chord into each effect, then nothing, and checks that what's left dies away
struct RingingTests final : juce::UnitTest
{
    RingingTests (int p, int n) : UnitTest ("Ringing" + juce::String (p + 1)), part (p), parts (n) {}
    const int part, parts;

    void runTest() override
    {
        beginTest ("Every effect falls silent after the sound stops, at any settings");
        for (int t = part; t < numEffectTypes; t += parts)
        {
            const auto type = (EffectType) t;
            const auto& info = EffectInfo::get (type);
            if (type == EffectType::vinyl)
                continue;                                         // crackles by itself, on purpose
            juce::Random random (t + 1);
            for (int trial = 0; trial < 6; ++trial)
            {
                auto values = EffectSettings (type).values;
                for (size_t p = 0; trial > 0 && p < info.params.size(); ++p)
                    values[p] = trial == 1 ? info.params[p].high : juce::jmap (random.nextFloat(), info.params[p].low, info.params[p].high);

                auto effect = Effect::create (type, 48000.0);
                constexpr size_t second = 48000;
                Stereo s (second * 32);
                for (const auto hz : { 220.0, 261.6, 330.0 })
                    for (size_t i = 0; i < second * 2; ++i)
                        s.r[i] = s.l[i] += 0.15f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / 48000.0);
                s.run (*effect, values, true, 120.0, 0, 0, 512);
                const auto early = toDb (s.rms (second * 6, second * 4)), late = toDb (s.rms (second * 28, second * 4));
                juce::String knobs;
                for (size_t p = 0; p < info.params.size(); ++p)
                    knobs << " " << info.params[p].key << "=" << juce::String (values[p], 1);
                expect (late < -80.0 || late < early - 3.0, juce::String (info.name) + " rings on at " + juce::String (late, 1) + " dB, from " + juce::String (early, 1) + ":" + knobs);
            }
        }
    }
};

struct MoreEffectTests final : juce::UnitTest
{
    // In two halves that can run at the same time
    explicit MoreEffectTests (bool second) : UnitTest (second ? "Effects3" : "Effects2"), secondHalf (second) {}
    const bool secondHalf;

    void runTest() override
    {
        using E = EffectType;

        if (! secondHalf)
        {
            beginTest ("The other tone and dynamics effects do what their knobs say");
            const auto gainAt = [] (E type, std::initializer_list<std::pair<int, float>> changes, double hz, float level = 0.1f)
            {
                auto tone = Stereo::sine (96000, hz, level);
                tone.run (*Effect::create (type, 48000.0), EffectSettings (type, changes).values);
                return toDb (tone.level (hz, 48000, 48000) / level);
            };
            const auto near = [this] (double found, double wanted, double by, const char* what) { expectWithinAbsoluteError (found, wanted, by, what); };
            near (gainAt (E::threeBand, { { 0, -24.0f } }, 40.0), -24.0, 1.5, "low");
            near (gainAt (E::threeBand, { { 0, -24.0f } }, 12000.0), 0.0, 0.5, "high untouched");
            near (gainAt (E::threeBand, { { 1, 9.0f } }, 1000.0), 9.0, 0.3, "mid");
            near (gainAt (E::tilt, { { 0, 8.0f } }, 30.0), -4.0, 0.4, "tilt low");
            near (gainAt (E::tilt, { { 0, 8.0f } }, 15000.0), 4.0, 0.4, "tilt high");
            near (gainAt (E::tilt, { { 0, 8.0f } }, 900.0), 0.0, 0.4, "tilt centre");
            near (gainAt (E::filter, { { 1, 500.0f }, { 2, 0.0f } }, 100.0), 0.0, 0.7, "low pass keeps lows");
            expect (gainAt (E::filter, { { 1, 500.0f }, { 2, 0.0f } }, 5000.0) < -35.0);
            expect (gainAt (E::filter, { { 0, 1.0f }, { 1, 2000.0f }, { 2, 0.0f } }, 100.0) < -45.0);
            expect (gainAt (E::filter, { { 1, 1000.0f }, { 2, 80.0f } }, 1000.0) > 12.0, "resonance");
            expect (gainAt (E::filter, { { 0, 3.0f }, { 1, 1000.0f } }, 1000.0) < -25.0, "notch");

            auto high = Stereo::sine (96000, 5000.0, 0.2f);
            high.run (*Effect::create (E::exciter, 48000.0), EffectSettings (E::exciter, { { 2, 100.0f } }).values);
            expect (toDb (high.level (10000.0, 48000, 48000) / 0.2) > -35.0, "the exciter adds overtones");
            near (gainAt (E::exciter, { { 2, 100.0f } }, 100.0), 0.0, 0.1, "and leaves lows alone");

            // With nothing to turn up or down, the three bands add back up
            for (const auto hz : { 60.0, 120.0, 500.0, 2500.0, 9000.0 })
                near (gainAt (E::multiband, { { 0, 0.0f }, { 1, 0.0f }, { 8, 100.0f } }, hz), 0.0, 0.1, "multiband is flat");
            expect (gainAt (E::multiband, { { 0, 100.0f }, { 1, 0.0f }, { 8, 100.0f } }, 700.0, 0.7f) < -10.0);
            expect (gainAt (E::multiband, { { 0, 0.0f }, { 1, 100.0f }, { 8, 100.0f } }, 700.0, 0.01f) > 1.5);

            near (gainAt (E::gate, { { 0, -30.0f } }, 200.0, 0.1f), 0.0, 0.05, "gate open");
            near (gainAt (E::gate, { { 0, -30.0f }, { 4, 40.0f } }, 200.0, 0.01f), -40.0, 0.5, "gate shut");

            // A burst every half second
            const auto bursts = [] (float attack, float sustain)
            {
                auto s = Stereo::sine (96000, 300.0, 1.0f);
                for (size_t i = 0; i < s.l.size(); ++i)
                    s.l[i] = s.r[i] *= 0.5f * (float) std::exp (-(double) (i % 24000) / 4800.0);
                s.run (*Effect::create (E::transient, 48000.0), EffectSettings (E::transient, { { 0, attack }, { 1, sustain } }).values);
                return std::pair (s.rms (72000, 480), s.rms (72000 + 9600, 4800));
            };
            const auto plain = bursts (0.0f, 0.0f), punchy = bursts (100.0f, 0.0f), dry = bursts (0.0f, -100.0f), long_ = bursts (0.0f, 100.0f);
            expect (punchy.first > plain.first * 1.8 && punchy.second < plain.second * 1.3, "attack");
            expect (dry.second < plain.second * 0.6 && long_.second > plain.second * 1.6 && dry.first > plain.first * 0.8, "sustain");
        }

        if (! secondHalf)
        {
            beginTest ("The other dirt effects");
            for (int kind = 0; kind < 4; ++kind)
            {
                auto s = Stereo::sine (96000, 5000.0, 0.5f);
                s.run (*Effect::create (E::distortion, 48000.0), EffectSettings (E::distortion, { { 0, (float) kind }, { 1, 30.0f }, { 3, 20000.0f } }).values);
                const auto alias = toDb (s.level (3000.0, 48000, 48000) / juce::jmax (s.level (5000.0, 48000, 48000), s.level (10000.0, 48000, 48000)));
                logMessage ("    distortion " + juce::String (kind) + ": folded harmonic at " + juce::String (alias, 1) + " dB, loudness " + juce::String (toDb (s.rms (48000, 48000)), 1));
                expect (alias < -45.0 && s.rms (48000, 48000) > 0.05);
            }

            auto crushed = Stereo::sine (9600, 440.0, 0.9f);
            crushed.run (*Effect::create (E::bitcrusher, 48000.0), EffectSettings (E::bitcrusher, { { 0, 2.0f }, { 1, 48000.0f } }).values);
            std::set<int> levels;
            for (size_t i = 1000; i < 9600; ++i)
                levels.insert (juce::roundToInt (crushed.l[i] * 1000.0f));
            expectEquals ((int) levels.size(), 5);    // -1, -0.5, 0, 0.5 and 1

            auto loud = Stereo::noise (48000, 1.0f);
            loud.run (*Effect::create (E::clipper, 48000.0), EffectSettings (E::clipper, { { 0, 18.0f }, { 1, -6.0f } }).values, true, 120.0, 0, 48000);
            float top = 0.0f;
            for (size_t i = 2000; i < 48000; ++i)
                top = juce::jmax (top, std::abs (loud.l[i]));
            expect (top <= 0.50119f && loud.rms (2000, 40000) > 0.35);

            auto tape = Stereo::sine (96000, 1000.0, 0.1f);
            tape.run (*Effect::create (E::tape, 48000.0), EffectSettings (E::tape, { { 1, 0.0f }, { 2, 0.0f } }).values);
            expectWithinAbsoluteError (toDb (tape.level (1000.0, 48000, 48000) / 0.1), 1.0, 2.0);
        }

        if (secondHalf)
        {
            beginTest ("The other echoes and spaces");
            const EffectSettings p (E::pingPong, { { 0, 3.0f }, { 1, 50.0f }, { 3, 20.0f }, { 4, 20000.0f }, { 5, 100.0f } });
            Stereo s (48000);
            s.l[600] = s.r[600] = 1.0f;
            s.run (*Effect::create (E::pingPong, 48000.0), p.values);
            expect (s.l[12600] > 0.5f && std::abs (s.r[12600]) < 1.0e-4f && s.r[24600] > 0.4f && std::abs (s.l[24600]) < 1.0e-4f, "left, then right");
            expect (s.l[36600] > 0.2f && s.l[36600] < 0.7f * s.l[12600]);

            for (int space = 0; space < 8; ++space)
            {
                const EffectSettings c (E::convolver, { { 0, (float) space }, { 2, 20.0f }, { 3, 20000.0f }, { 4, 100.0f } });
                auto effect = Effect::create (E::convolver, 48000.0);
                Stereo room (48000 * 3);
                const auto burst = Stereo::noise (48000, 0.3f, 3);
                std::copy (burst.l.begin(), burst.l.end(), room.l.begin());
                std::copy (burst.r.begin(), burst.r.end(), room.r.begin());
                room.run (*effect, c.values);
                const auto level = toDb (room.rms (24000, 24000) / burst.rms (0, 48000)), tail = toDb (room.rms (48000 + 512 + 14400, 4800) / room.rms (24000, 24000));
                logMessage ("    " + EffectInfo::get (E::convolver).params[0].choices[space] + ": level " + juce::String (level, 1) + " dB, " + juce::String (tail, 1) + " dB after 0.3 s");
                expect (level > -9.0 && level < 6.0);
                expect (space == 2 || space == 3 ? tail > -25.0 : space >= 5 ? tail < -40.0 : tail < -6.0);
            }

            // One octave of shimmer on a steady note
            auto note = Stereo::sine (48000 * 4, 440.0, 0.2f);
            note.run (*Effect::create (E::shimmer, 48000.0), EffectSettings (E::shimmer, { { 1, 80.0f }, { 6, 100.0f } }).values);
            const auto octave = toDb (note.level (880.0, 48000 * 3, 48000) / note.level (440.0, 48000 * 3, 48000));
            logMessage ("    shimmer: the octave is " + juce::String (octave, 1) + " dB against the note");
            expect (octave > -30.0 && note.peak() < 2.0f);
        }

        if (secondHalf)
        {
            beginTest ("The motion effects move in time");
            // At 120 bpm an eighth note is 12000 samples, and the song starts on a peak
            const auto swing = [] (E type, float shape)
            {
                Stereo s (48000, 0.5f);
                const EffectSettings e (type, { { 0, 3.0f }, { 1, 100.0f }, { 2, shape } });
                auto effect = Effect::create (type, 48000.0);
                for (size_t at = 0; at < 48000; at += 480)
                    effect->process (s.l.data() + at, s.r.data() + at, 480, e.values, true, 120.0, (double) at / 24000.0);
                return s;
            };
            const auto sine = swing (E::tremolo, 0.0f), square = swing (E::tremolo, 2.0f), pan = swing (E::autoPan, 0.0f);
            expect (sine.l[24000] > 0.49f && sine.l[30000] < 0.01f && sine.l[36000] > 0.49f);
            expect (square.l[26000] > 0.49f && square.l[32000] < 0.01f);
            expect (pan.l[24000] > 0.49f && pan.r[24000] < 0.01f && pan.l[30000] < 0.01f && pan.r[30000] > 0.49f);

            for (const auto type : { E::chorus, E::flanger, E::phaser })
            {
                auto s = Stereo::noise (96000, 0.3f);
                const auto before = s;
                s.run (*Effect::create (type, 48000.0), EffectSettings (type).values);
                const auto level = toDb (s.rms (48000, 48000) / before.rms (48000, 48000));
                logMessage ("    " + juce::String (EffectInfo::get (type).name) + ": " + juce::String (level, 1) + " dB");
                expect (std::abs (level) < 5.0);
            }
        }

        if (secondHalf)
        {
            beginTest ("Smash squeezes three bands from both sides, by measured amounts");
            enum { depth, time, inGain, outGain, up, down, clean, gains, thresholds = gains + 3 };
            const auto change = [] (double hz, double level, int band, std::initializer_list<std::pair<int, float>> more)
            {
                EffectSettings e (E::ott, more);
                for (int b = 0; b < 3; ++b)
                    if (b != band)
                        e.values[(size_t) (gains + b)] = -60.0f;
                auto s = Stereo::sine (72000, hz, (float) std::pow (10.0, level / 20.0));
                s.run (*Effect::create (E::ott, 48000.0), e.values);
                return toDb (s.level (hz, 48000, 24000)) - level;
            };
            struct Measured { double hz, level; int band; std::initializer_list<std::pair<int, float>> more; double found; };
            for (const auto& m : { Measured { 40, -60, 0, {}, 25.35 },   Measured { 40, -39, 0, {}, 13.58 },  Measured { 40, -12, 0, {}, -11.70 },
                                   Measured { 500, -60, 1, {}, 20.23 },  Measured { 500, -39, 1, {}, 9.31 },  Measured { 500, -12, 1, {}, -12.31 },
                                   Measured { 8000, -60, 2, {}, 25.60 }, Measured { 8000, -42, 2, {}, 13.88 }, Measured { 8000, -12, 2, {}, -12.93 },
                                   Measured { 40, -93, 0, {}, 49.58 },   Measured { 500, -63, 1, { { up, 200.0f } }, 35.66 }, Measured { 500, -12, 1, { { down, 50.0f } }, -1.50 },
                                   Measured { 500, -12, 1, { { down, 200.0f } }, -12.31 }, Measured { 500, -30, 1, { { depth, 50.0f } }, 4.20 }, Measured { 8000, -60, 2, { { depth, 50.0f } }, 15.01 },
                                   Measured { 500, -30, 1, { { thresholds + 1, 50.0f } }, -6.37 }, Measured { 500, -30, 1, { { thresholds + 1, 200.0f } }, 15.73 },
                                   Measured { 40, 0, 0, { { thresholds, 50.0f } }, -26.42 }, Measured { 500, -48, 1, { { inGain, 8.3f } }, 17.61 } })
                expectWithinAbsoluteError (change (m.hz, m.level, m.band, m.more), m.found, 0.08, juce::String (m.hz) + " Hz at " + juce::String (m.level) + " dB");

            // How fast it lets go in a twentieth of a second, from the original at three settings of Time. The first moments are the filters ringing.
            for (const auto& [percent, wanted] : { std::pair (100.0f, 6.705), std::pair (50.0f, 13.41), std::pair (550.0f, 1.22) })
            {
                Stereo s (72000);
                for (size_t i = 0; i < s.l.size(); ++i)
                {
                    const auto level = i < 36000 ? 0.31623 : 0.0056234, p = juce::MathConstants<double>::twoPi * 600.0 * (double) i / 48000.0;
                    s.l[i] = (float) (level * std::sin (p));
                    s.r[i] = (float) (level * std::cos (p));
                }
                auto e = EffectSettings (E::ott, { { up, 0.0f }, { time, percent }, { gains, -60.0f }, { gains + 2, -60.0f }, { thresholds + 1, 50.0f } });
                s.run (*Effect::create (E::ott, 48000.0), e.values);
                const auto size = [&] (size_t i) { return toDb (std::hypot (s.l[i], s.r[i])); };
                const auto settledThen = size (37440), after = size (37440 + 2400);
                expectWithinAbsoluteError ((after - settledThen) / 0.99, wanted, 0.12, juce::String (percent) + "%");
            }
        }

        if (secondHalf)
        {
            beginTest ("Voice Shifter: pitch and formant move apart or together, and each mode lands on its notes");
            // A voice: evenly spaced pushes through a throat that rings at two pitches
            const auto sing = [] (size_t n, double rate, std::function<double (double)> hzAt)
            {
                Stereo v (n);
                auto phase = 0.0;
                for (size_t i = 0; i < n; ++i)
                {
                    const auto hz = hzAt ((double) i / rate);
                    phase += hz / rate;
                    auto x = 0.0;
                    for (int h = 1; h * hz < 6000.0; ++h)
                    {
                        const auto f = h * hz;
                        const auto shape = std::exp (-juce::square ((f - 700.0) / 220.0)) + 0.5 * std::exp (-juce::square ((f - 2400.0) / 350.0)) + 0.02;
                        x += shape * std::sin (juce::MathConstants<double>::twoPi * h * phase);
                    }
                    v.l[i] = v.r[i] = (float) (0.12 * x);
                }
                return v;
            };
            const auto pitchOf = [] (const Stereo& v, size_t from, double rate, double near)
            {
                const auto around = rate / near;
                const auto n = (size_t) (0.05 * rate);
                const auto off = [&] (size_t lag) { auto d = 0.0; for (size_t i = 0; i < n; ++i) d += juce::square ((double) v.l[from + i] - v.l[from + i + lag]); return d; };
                auto best = (size_t) (around * 0.75);
                for (auto lag = best; lag <= (size_t) (around * 1.35); ++lag)
                    if (off (lag) < off (best))
                        best = lag;
                const auto a = off (best - 1), b = off (best), c = off (best + 1);
                return rate / ((double) best + 0.5 * (a - c) / (a - 2.0 * b + c));
            };
            // Where the throat rings: the middle of the energy around the lower of the two
            const auto throat = [] (const Stereo& v, size_t from, double hz, double rate)
            {
                auto sum = 0.0, all = 0.0;
                for (int h = 1; h * hz < 1300.0; ++h)
                    if (h * hz > 250.0)
                    {
                        const auto e = juce::square (v.level (h * hz, from, (size_t) (rate * 0.3), rate));
                        sum += e * h * hz;
                        all += e;
                    }
                return sum / all;
            };
            const auto play = [] (Stereo v, std::initializer_list<std::pair<int, float>> changes, double rate = 48000.0, bool live = false)
            {
                v.run (*Effect::create (E::altarBoy, rate, live), EffectSettings (E::altarBoy, changes).values);
                return v;
            };
            const auto cents = [] (double a, double b) { return 1200.0 * std::log2 (a / b); };

            for (const auto rate : { 44100.0, 48000.0, 96000.0 })
                for (const auto live : { false, true })
                    for (const auto hz : { 98.0, 147.0, 233.0, 392.0 })
                        for (const auto st : { -12.0f, -5.0f, 0.0f, 4.0f, 7.0f, 12.0f })
                        {
                            const auto v = play (sing ((size_t) rate, rate, [=] (double) { return hz; }), { { 0, st } }, rate, live);
                            const auto wanted = hz * std::exp2 (st / 12.0);
                            const auto found = pitchOf (v, (size_t) (rate * 0.6), rate, wanted);
                            expect (std::abs (cents (found, wanted)) < 6.0, juce::String (hz) + " Hz moved " + juce::String (st) + " came out " + juce::String (found, 1) + (live ? " live" : ""));
                        }

            const auto voice = sing (48000 * 2, 48000.0, [] (double) { return 120.0; });
            const auto was = throat (voice, 48000, 120.0, 48000.0);
            const auto moved = [&] (std::initializer_list<std::pair<int, float>> changes, double hz) { return 12.0 * std::log2 (throat (play (voice, changes), 48000, hz, 48000.0) / was); };
            const auto kept = moved ({ { 0, 7.0f } }, 120.0 * std::exp2 (7.0 / 12.0)), linked = moved ({ { 0, 5.0f }, { 2, 1.0f } }, 120.0 * std::exp2 (5.0 / 12.0));
            const auto deeper = moved ({ { 1, -4.0f } }, 120.0), higher = moved ({ { 1, 4.0f } }, 120.0);
            logMessage ("    the throat moves " + juce::String (kept, 1) + " st with pitch +7, " + juce::String (linked, 1) + " with pitch +5 linked, " + juce::String (deeper, 1) + " with formant -4, " + juce::String (higher, 1) + " with formant +4");
            expect (std::abs (kept) < 1.6, "pitch leaves the character alone");
            expect (std::abs (linked - 5.0) < 1.6, "linked moves both");
            expect (std::abs (deeper + 4.0) < 1.6 && std::abs (higher - 4.0) < 1.6, "formant moves the character");
            expect (std::abs (cents (pitchOf (play (voice, { { 1, -4.0f } }), 48000, 48000.0, 120.0), 120.0)) < 6.0, "and not the pitch");

            // Loudness stays close, and nothing at all is close to the voice itself
            const auto plain = play (voice, {});
            for (const auto st : { -12.0f, -5.0f, 5.0f, 12.0f })
            {
                const auto change = toDb (play (voice, { { 0, st } }).rms (48000, 24000) / voice.rms (48000, 24000));
                logMessage ("    pitch " + juce::String (st) + ": " + juce::String (change, 1) + " dB");
                expect (std::abs (change) < 4.0);
            }
            expect (std::abs (toDb (plain.rms (48000, 24000) / voice.rms (48000, 24000))) < 0.5);

            // Quantize sits on the nearest semitone however the voice moves, and Robot on one note
            const auto wobbly = sing (48000 * 3, 48000.0, [] (double t) { return 220.0 * std::exp2 ((0.05 + 0.35 * std::sin (juce::MathConstants<double>::twoPi * 5.0 * t)) / 12.0); });
            const auto flat = play (wobbly, { { 3, 1.0f } }), up = play (wobbly, { { 0, 3.0f }, { 3, 1.0f } });
            const auto slide = sing (48000 * 3, 48000.0, [] (double t) { return 110.0 * std::exp2 (t / 3.0); });
            const auto robot = play (slide, { { 3, 2.0f } }), low = play (slide, { { 0, -12.0f }, { 3, 2.0f } });
            auto worst = 0.0, worstUp = 0.0, worstRobot = 0.0, worstLow = 0.0;
            for (size_t at = 30000; at < 120000; at += 3000)
            {
                worst = juce::jmax (worst, std::abs (cents (pitchOf (flat, at, 48000.0, 220.0), 220.0)));
                worstUp = juce::jmax (worstUp, std::abs (cents (pitchOf (up, at, 48000.0, 261.63), 261.63)));
                worstRobot = juce::jmax (worstRobot, std::abs (cents (pitchOf (robot, at, 48000.0, 523.25), 523.25)));
                worstLow = juce::jmax (worstLow, std::abs (cents (pitchOf (low, at, 48000.0, 261.63), 261.63)));
            }
            logMessage ("    furthest off: quantize " + juce::String (worst, 1) + " cents, up three " + juce::String (worstUp, 1) + ", robot " + juce::String (worstRobot, 1) + ", an octave down " + juce::String (worstLow, 1));
            expect (worst < 12.0 && worstUp < 12.0 && worstRobot < 12.0 && worstLow < 12.0);

            // Drive adds overtones without getting much louder
            const auto overtone = [&] (float drive)
            {
                auto s = Stereo::sine (96000, 200.0, 0.25f);
                s.run (*Effect::create (E::altarBoy, 48000.0), EffectSettings (E::altarBoy, { { 4, drive } }).values);
                return std::pair (toDb (s.level (600.0, 48000, 48000) / s.level (200.0, 48000, 48000)), toDb (s.rms (48000, 48000) / (0.25 * 0.70711)));
            };
            const auto clean = overtone (0.0f), some = overtone (4.0f), most = overtone (10.0f);
            logMessage ("    drive: third overtone " + juce::String (clean.first, 1) + ", " + juce::String (some.first, 1) + ", " + juce::String (most.first, 1) + " dB, loudness " + juce::String (some.second, 1) + ", " + juce::String (most.second, 1));
            expect (clean.first < -50.0 && some.first > clean.first + 10.0 && most.first > some.first + 6.0);
            expect (std::abs (some.second) < 5.0 && std::abs (most.second) < 9.0);

            // Speech that leaps about and breaks off never clicks out or breaks
            for (const auto live : { true, false })
                for (int seed = 1; seed <= 8; ++seed)
                {
                    juce::Random random (seed);
                    std::vector<double> hz (150);
                    for (auto& h : hz)
                        h = 75.0 * std::exp2 (random.nextDouble() * 3.0);
                    auto v = sing (48000 * 5, 48000.0, [&] (double t) { return hz[(size_t) (t / 0.05) % hz.size()]; });
                    for (size_t i = 0; i < v.l.size(); ++i)
                        if ((i / 6000) % 5 == 4)
                            v.l[i] = v.r[i] = 0.02f * (random.nextFloat() - 0.5f);
                    const auto loudest = v.peak();
                    const auto done = play (v, { { 0, random.nextFloat() * 24.0f - 12.0f }, { 1, random.nextFloat() * 24.0f - 12.0f }, { 3, (float) (seed % 3) } }, 48000.0, live);
                    expect (done.isFinite() && done.peak() < 3.0f * loudest, juce::String (done.peak() / loudest) + " times as loud, seed " + juce::String (seed));
                }
        }

        if (secondHalf)
        {
            beginTest ("Auto-tune: at full it locks every note to the key, and turned down it lets the voice move");
            {
                // Like a voice: a pitch that moves, with overtones that fade as they go up
                const auto sing = [] (size_t n, double rate, std::function<double (double)> hzAt)
                {
                    Stereo v (n);
                    auto phase = 0.0;
                    for (size_t i = 0; i < n; ++i)
                    {
                        const auto hz = hzAt ((double) i / rate);
                        phase += hz / rate;
                        auto x = 0.0;
                        for (int h = 1; h <= 12 && h * hz < rate * 0.4; ++h)
                            x += std::sin (juce::MathConstants<double>::twoPi * h * phase) / std::pow ((double) h, 1.2);
                        v.l[i] = v.r[i] = (float) (0.2 * x);
                    }
                    return v;
                };
                // The pitch of a short piece, as a fractional MIDI note
                const auto noteAt = [] (const Stereo& v, size_t from, double rate, double near)
                {
                    const auto around = rate / (440.0 * std::exp2 ((near - 69.0) / 12.0));
                    const auto n = (size_t) (0.03 * rate);
                    const auto off = [&] (size_t lag) { auto d = 0.0; for (size_t i = 0; i < n; ++i) d += juce::square ((double) v.l[from + i] - v.l[from + i + lag]); return d; };
                    auto best = (size_t) (around * 0.84);
                    for (auto lag = best; lag <= (size_t) (around * 1.19); ++lag)
                        if (off (lag) < off (best))
                            best = lag;
                    const auto a = off (best - 1), b = off (best), c = off (best + 1);
                    return 69.0 + 12.0 * std::log2 (rate / ((double) best + 0.5 * (a - c) / (a - 2.0 * b + c)) / 440.0);
                };
                const auto tune = [] (Stereo v, double rate, std::initializer_list<std::pair<int, float>> changes, int notes)
                {
                    auto effect = Effect::create (E::autoTune, rate);
                    effect->songKey = notes;
                    v.run (*effect, EffectSettings (E::autoTune, changes).values);
                    return v;
                };
                constexpr int cMinor = 0b010110101101;
                const auto inKey = [] (double note) { return ((cMinor >> (juce::roundToInt (note) % 12)) & 1) != 0; };

                // Steady notes from low to high, 40 cents sharp or flat, land where they should
                for (const auto rate : { 44100.0, 48000.0, 96000.0 })
                    for (const auto note : { 43, 48, 55, 60, 67, 72, 79 })
                        for (const auto wrong : { -0.4, 0.4 })
                        {
                            const auto v = tune (sing ((size_t) rate, rate, [=] (double) { return 440.0 * std::exp2 ((note + wrong - 69.0) / 12.0); }), rate, {}, cMinor);
                            expectWithinAbsoluteError (noteAt (v, (size_t) (rate * 0.6), rate, note), (double) note, 0.03, "note " + juce::String (note) + " at " + juce::String (rate));
                        }

                // The quick kind, for hearing yourself: on the note, no clicks, and never more than a cycle or so behind
                for (const auto note : { 43, 55, 60, 67, 75 })
                    for (const auto wrong : { -0.4, 0.4 })
                    {
                        const auto hz = 440.0 * std::exp2 ((note + wrong - 69.0) / 12.0);
                        auto effect = Effect::create (E::autoTune, 48000.0, true);
                        effect->songKey = cMinor;
                        auto v = sing (48000, 48000.0, [=] (double) { return hz; });
                        std::fill (v.l.begin(), v.l.begin() + 4800, 0.0f);
                        std::fill (v.r.begin(), v.r.begin() + 4800, 0.0f);
                        const auto sung = v;
                        v.run (*effect, EffectSettings (E::autoTune).values);
                        expectWithinAbsoluteError (noteAt (v, 30000, 48000.0, note), (double) note, 0.05, "live note " + juce::String (note));
                        expect (v.roughness (9600, 47000) < 2.0f * sung.roughness (9600, 47000), "clicks at " + juce::String (note));
                        size_t first = 4800;
                        while (first < v.l.size() - 1 && std::abs (v.l[first]) < 0.02f)
                            ++first;
                        expect (first < 4800 + 300, juce::String ((int) first - 4800) + " samples late");
                    }

                // A voice that leaps about, breaks off and comes back, at every buffer size, never breaks it
                for (const auto rate : { 44100.0, 48000.0 })
                    for (const auto live : { true, false })
                        for (std::uint32_t seed = 1; seed <= 12; ++seed)
                        {
                            juce::Random random ((int) seed);
                            std::vector<double> hz (200);
                            for (auto& h : hz)
                                h = 75.0 * std::exp2 (random.nextDouble() * 3.5);
                            auto v = sing ((size_t) (rate * 6.0), rate, [&] (double t) { return hz[(size_t) (t / 0.04) % hz.size()]; });
                            for (size_t i = 0; i < v.l.size(); ++i)
                                if ((i / (size_t) (rate * 0.13)) % 5 == 4)
                                    v.l[i] = v.r[i] = 0.02f * (random.nextFloat() - 0.5f);
                            auto effect = Effect::create (E::autoTune, rate, live);
                            effect->songKey = cMinor;
                            const auto loudest = v.peak();
                            v.run (*effect, EffectSettings (E::autoTune).values);
                            expect (v.isFinite() && v.peak() < 1.6f * loudest, juce::String (v.peak() / loudest) + " times as loud, seed " + juce::String (seed) + (live ? " live" : ""));
                        }

                // Wide vibrato goes completely flat at full speed, and stays at the slowest
                const auto wobbly = sing (96000 * 2, 48000.0, [] (double t) { return 440.0 * std::exp2 ((67.05 - 69.0 + 0.45 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t)) / 12.0); });
                const auto wander = [&] (const Stereo& v)
                {
                    auto low = 200.0, high = 0.0;
                    for (size_t at = 48000; at < 96000; at += 480)
                    {
                        const auto n = noteAt (v, at, 48000.0, 67.0);
                        low = juce::jmin (low, n);
                        high = juce::jmax (high, n);
                    }
                    return std::pair (low, high);
                };
                const auto natural = wander (wobbly), hard = wander (tune (wobbly, 48000.0, {}, cMinor)), slowly = wander (tune (wobbly, 48000.0, { { 1, 0.0f } }, cMinor)), off = wander (tune (wobbly, 48000.0, { { 0, 0.0f } }, cMinor));
                logMessage ("    vibrato: " + juce::String (natural.second - natural.first, 2) + " semitones sung, " + juce::String (hard.second - hard.first, 2) + " at full, " + juce::String (slowly.second - slowly.first, 2) + " at the slowest");
                expect (hard.first > 66.85 && hard.second < 67.15, "flat, and on the note");
                expect (slowly.second - slowly.first > 0.7 * (natural.second - natural.first));
                expectWithinAbsoluteError (off.second, natural.second, 0.05);

                // A slide becomes steps, each a note of the key, without clicks
                const auto slide = sing (48000 * 5, 48000.0, [] (double t) { return 200.0 * std::exp2 (t / 4.0); });
                const auto steps = tune (slide, 48000.0, {}, cMinor);
                auto locked = 0, sungInKey = 0, all = 0;
                std::set<int> found;
                for (size_t at = 9600; at < 48000 * 4; at += 480, ++all)
                {
                    const auto sung = 69.0 + 12.0 * std::log2 (200.0 * std::exp2 (((double) at / 48000.0 - 0.005) / 4.0) / 440.0);
                    const auto heard = noteAt (steps, at, 48000.0, sung);
                    const auto isOn = [&] (double n) { return inKey (n) && std::abs (n - std::round (n)) < 0.12; };
                    locked += isOn (heard);
                    sungInKey += isOn (sung);
                    if (isOn (heard))
                        found.insert (juce::roundToInt (heard));
                }
                logMessage ("    a slide: on a note of the key " + juce::String (100 * sungInKey / all) + "% of the time before, " + juce::String (100 * locked / all) + "% after, over " + juce::String (found.size()) + " notes");
                expect (locked > all * 80 / 100 && found.size() >= 6);
                expect (steps.roughness (9600, 48000 * 4) < 1.5f * slide.roughness (9600, 48000 * 4), "clicks");

                // Its own key instead of the song's, breath left alone, and as loud as it was
                const auto a = tune (sing (48000, 48000.0, [] (double) { return 448.0; }), 48000.0, { { 2, 14.0f } }, cMinor);
                expectWithinAbsoluteError (noteAt (a, 28800, 48000.0, 69.0), 69.0, 0.03, "C major has an A");
                const auto g = tune (sing (48000, 48000.0, [] (double) { return 436.0; }), 48000.0, {}, cMinor);
                expect (inKey (noteAt (g, 28800, 48000.0, 69.0)), "C minor doesn't");
                const auto breath = Stereo::noise (96000, 0.2f);
                expectWithinAbsoluteError (toDb (tune (breath, 48000.0, {}, cMinor).rms (48000, 40000) / breath.rms (48000, 40000)), 0.0, 1.0);
                expectWithinAbsoluteError (toDb (steps.rms (48000, 96000) / slide.rms (48000, 96000)), 0.0, 1.0);

                const auto start = juce::Time::getMillisecondCounterHiRes();
                tune (slide, 48000.0, {}, cMinor);
                logMessage ("    5 seconds took " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms");
            }

            beginTest ("The weird ones");
            for (const auto semitones : { -12.0f, 7.0f, 12.0f })
            {
                auto s = Stereo::sine (96000, 440.0, 0.3f);
                s.run (*Effect::create (E::pitchShift, 48000.0), EffectSettings (E::pitchShift, { { 0, semitones } }).values);
                // It wobbles slightly, so look for the strongest pitch nearby
                double best = 0.0, at = 0.0;
                for (double hz = 200.0; hz < 1000.0; hz += 2.0)
                    if (const auto l = s.level (hz, 48000, 24000); l > best)
                    {
                        best = l;
                        at = hz;
                    }
                expectWithinAbsoluteError (at, 440.0 * std::exp2 (semitones / 12.0), 20.0);
                expect (best > 0.1);
            }

            auto ring = Stereo::sine (96000, 1000.0, 0.4f);
            ring.run (*Effect::create (E::ringMod, 48000.0), EffectSettings (E::ringMod, { { 0, 200.0f }, { 3, 100.0f } }).values);
            expectWithinAbsoluteError (ring.level (800.0, 48000, 48000), 0.2, 0.01);
            expectWithinAbsoluteError (ring.level (1200.0, 48000, 48000), 0.2, 0.01);
            expect (ring.level (1000.0, 48000, 48000) < 0.01);

            // The last beat of each bar repeats its first sixteenth
            auto song = Stereo::noise (192000, 0.3f);
            const auto before = song;
            const EffectSettings st (E::stutter);
            auto effect = Effect::create (E::stutter, 48000.0);
            for (size_t at = 0; at < 192000; at += 480)
                effect->process (song.l.data() + at, song.r.data() + at, 480, st.values, true, 120.0, (double) at / 24000.0);
            for (const auto i : { 30000, 71000, 73000, 100000, 145000 })
                expectWithinAbsoluteError (song.l[(size_t) i], before.l[(size_t) i], 1.0e-6f, "untouched outside the stutter");
            for (const auto i : { 72000 + 6000 + 3000, 72000 + 12000 + 3000, 72000 + 18000 + 3000 })
                expectWithinAbsoluteError (song.l[(size_t) i], before.l[72000 + 3000], 1.0e-6f, "repeats the slice");

            // Crackle plays with the music and stops after it
            auto record = Stereo::sine (48000 * 5, 200.0, 0.2f);
            std::fill (record.l.begin() + 48000, record.l.end(), 0.0f);
            std::fill (record.r.begin() + 48000, record.r.end(), 0.0f);
            auto vinyl = Effect::create (E::vinyl, 48000.0);
            record.run (*vinyl, EffectSettings (E::vinyl, { { 0, 100.0f } }).values);
            expect (record.rms (60000, 20000) > 1.0e-4 && record.rms (48000 * 4, 48000) < 1.0e-6);

            // A warped record bends the pitch enough to hear, and more the further it's turned
            const auto getBend = [] (float warp)
            {
                auto tone = Stereo::sine (48000 * 4, 1000.0, 0.3f);
                tone.run (*Effect::create (E::vinyl, 48000.0), EffectSettings (E::vinyl, { { 0, 0.0f }, { 1, 0.0f }, { 2, warp } }).values);
                std::vector<double> crossings;
                for (size_t i = 24000; i + 1 < tone.l.size(); ++i)
                    if (tone.l[i] < 0.0f && tone.l[i + 1] >= 0.0f)
                        crossings.push_back ((double) i + tone.l[i] / (tone.l[i] - tone.l[i + 1]));
                auto low = 1.0e9, high = 0.0;
                for (size_t i = 0; i + 40 < crossings.size(); ++i)
                {
                    const auto hz = 40.0 * 48000.0 / (crossings[i + 40] - crossings[i]);
                    low = juce::jmin (low, hz);
                    high = juce::jmax (high, hz);
                }
                return 1200.0 * std::log2 (high / low);
            };
            const auto flat = getBend (0.0f), some = getBend (25.0f), most = getBend (100.0f);
            logMessage ("    warp: " + juce::String (flat, 1) + ", " + juce::String (some, 1) + ", " + juce::String (most, 1) + " cents from lowest to highest");
            expect (flat < 1.0 && some > 25.0 && most > 100.0 && most < 300.0);

            // Shaped by the voice: silent without one, and at the chosen note with one
            auto voice = Stereo::noise (96000, 0.3f);
            voice.run (*Effect::create (E::vocoder, 48000.0), EffectSettings (E::vocoder, { { 0, 48.0f }, { 1, 0.0f }, { 2, 0.0f } }).values);
            const auto onNote = voice.level (261.3, 48000, 48000);
            logMessage ("    vocoder: " + juce::String (toDb (voice.rms (48000, 48000)), 1) + " dB from noise at -15 dB");
            expect (onNote > 4.0 * voice.level (300.0, 48000, 48000) && voice.rms (48000, 48000) > 0.02 && voice.peak() < 2.0f);

            // Low sounds stay low and high ones high, it's as loud for a quiet voice as it's useful to be, and it fills both sides
            for (const auto [in, other] : { std::pair (400.0, 3000.0), { 3000.0, 400.0 } })
            {
                auto tone = Stereo::sine (96000, in, 0.2f);
                tone.run (*Effect::create (E::vocoder, 48000.0), EffectSettings (E::vocoder, { { 1, 2.0f }, { 2, 0.0f } }).values);
                const auto near = [&] (double hz) { auto sum = 0.0; for (int k = -12; k <= 12; ++k) sum += juce::square (tone.level (hz * std::exp2 (k / 48.0), 48000, 48000)); return std::sqrt (sum); };
                expect (near (in) > 8.0 * near (other), "a voice at " + juce::String (in));
            }
            auto loud = Stereo::noise (96000, 0.3f), quiet = Stereo::noise (96000, 0.03f), none = Stereo::noise (96000, 0.0f);
            for (auto* s : { &loud, &quiet, &none })
                s->run (*Effect::create (E::vocoder, 48000.0), EffectSettings (E::vocoder).values);
            expect (toDb (loud.rms (48000, 48000) / quiet.rms (48000, 48000)) < 14.0 && none.rms (0, 96000) < 1.0e-4);
            auto apart = 0.0;
            for (size_t i = 48000; i < 96000; ++i)
                apart += juce::square (loud.l[i] - loud.r[i]);
            expect (std::sqrt (apart / 48000.0) > 0.1 * loud.rms (48000, 48000), "wide");
        }
    }
};

struct MixerTests final : juce::UnitTest
{
    MixerTests() : UnitTest ("Mixer") {}

    static constexpr int kick = 0, snare = 1;

    // Runs the mixer with a steady level on some tracks
    struct Rig
    {
        MixerSettings settings;
        MixerPlanner planner;
        Mixer mixer;
        std::array<float, tracks::count> feed {};

        Rig()    { planner.prepare (48000.0); mixer.prepare (48000.0); }

        std::pair<float, float> run (int blocks = 20)
        {
            mixer.setPlan (planner.make (settings));
            for (int b = 0; b < blocks; ++b)
            {
                mixer.clear (512);
                for (int t = 0; t < tracks::firstSend; ++t)
                    for (int side = 0; side < 2; ++side)
                        juce::FloatVectorOperations::fill (mixer.getTrack (t).getWritePointer (side), feed[(size_t) t], 512);
                mixer.process (512, 120.0);
            }
            const auto& out = mixer.getTrack (tracks::master);
            return { out.getSample (0, 511), out.getSample (1, 511) };
        }

        TrackSettings& track (int t)    { return settings.tracks[(size_t) t]; }
    };

    void expectPair (std::pair<float, float> found, float left, float right)
    {
        expectWithinAbsoluteError (found.first, left, 1.0e-4f);
        expectWithinAbsoluteError (found.second, right, 1.0e-4f);
    }

    void runTest() override
    {
        beginTest ("Sidechain: tracks dip when a kick is heard, by as much as they're told to");
        {
            constexpr auto synth = tracks::firstSynth, other = tracks::firstSynth + 1;
            // A steady level on one track, with a kick hit partway into the third block
            const auto listen = [] (Rig& rig, int track, int blocks = 60, bool impulse = false)
            {
                rig.mixer.setPlan (rig.planner.make (rig.settings));
                std::vector<float> out;
                for (int b = 0; b < blocks; ++b)
                {
                    rig.mixer.clear (512);
                    if (impulse && b == 20)
                        rig.mixer.getTrack (kick).setSample (0, 100, 0.5f);
                    if (! impulse)
                        for (int side = 0; side < 2; ++side)
                            juce::FloatVectorOperations::fill (rig.mixer.getTrack (track).getWritePointer (side), 0.5f, 512);
                    if (b == 20)
                        rig.mixer.hitKick (0, 100);
                    rig.mixer.process (512, 120.0);
                    const auto* l = rig.mixer.getTrack (tracks::master).getReadPointer (0);
                    out.insert (out.end(), l, l + 512);
                }
                return out;
            };
            constexpr size_t hit = 20 * 512 + 100;

            for (const auto amount : { 0.0, 0.5, 1.0 })
            {
                Rig rig;
                rig.track (synth).duck = amount;
                const auto out = listen (rig, synth);
                expectWithinAbsoluteError (out[hit - 1], 0.5f, 1.0e-4f, "steady until the kick");
                expectWithinAbsoluteError (out[hit + 150], 0.5f * (float) (1.0 - amount), 0.002f, "all the way down 3 ms later");
                expectWithinAbsoluteError (out[hit + 144 + 6000], 0.5f * (float) (1.0 - amount * 0.5), 0.002f, "halfway back after a quarter of a beat");
                expectWithinAbsoluteError (out[hit + 144 + 12001], 0.5f, 1.0e-4f, "and all the way after half a beat");
                auto jump = 0.0f;
                for (size_t i = hit - 100; i < out.size(); ++i)
                    jump = juce::jmax (jump, std::abs (out[i] - out[i - 1]));
                expect (jump < 0.005f, "no clicks");
            }
            {
                Rig rig;                                     // nothing else moves, drums least of all
                rig.track (synth).duck = 1.0;
                rig.track (snare).duck = 1.0;
                for (const auto t : { other, (int) snare })
                {
                    const auto out = listen (rig, t);
                    expectWithinAbsoluteError (*std::min_element (out.begin() + 5000, out.end()), 0.5f, 1.0e-4f);
                }
            }
            {
                Rig rig;                                     // a muted kick isn't heard, so nothing dips
                rig.track (synth).duck = 1.0;
                rig.track (kick).mute = true;
                auto out = listen (rig, synth);
                expectWithinAbsoluteError (*std::min_element (out.begin() + 5000, out.end()), 0.5f, 1.0e-4f);
                rig.track (kick).mute = false;
                rig.track (tracks::firstDrums).mute = true;
                out = listen (rig, synth);
                expectWithinAbsoluteError (*std::min_element (out.begin() + 5000, out.end()), 0.5f, 1.0e-4f);
                rig.track (tracks::firstDrums).mute = false;
                out = listen (rig, synth);
                expect (*std::min_element (out.begin() + 5000, out.end()) < 0.001f);
            }

            // Effects that take time hold everything else back, and the dip still lands on the kick
            for (const auto slow : { (int) kick, synth, other, tracks::firstDrums })
            {
                const auto run = [&] (bool impulse)
                {
                    Rig rig;
                    rig.track (synth).duck = 1.0;
                    rig.track (slow).effects.emplace_back (EffectType::limiter);
                    auto out = listen (rig, synth, 60, impulse);
                    expect (rig.mixer.getLatency() > 0);
                    return out;
                };
                const auto heard = run (true), dipped = run (false);
                const auto kickAt = std::distance (heard.begin(), std::max_element (heard.begin(), heard.end()));
                const auto dipAt = std::distance (dipped.begin(), std::find_if (dipped.begin() + 9000, dipped.end(), [] (float v) { return v < 0.4999f; }));
                expect (std::abs (kickAt - dipAt) <= 1, juce::String (kickAt) + " and " + juce::String (dipAt));
            }
        }

        beginTest ("Volume, pan, mute and solo");
        {
            Rig rig;
            rig.feed[kick] = 0.25f;
            rig.feed[snare] = 0.5f;
            expectPair (rig.run(), 0.75f, 0.75f);
            rig.track (snare).gainDb = -6.0206;
            expectPair (rig.run(), 0.5f, 0.5f);
            rig.track (snare).pan = 1.0;
            expectPair (rig.run(), 0.25f, 0.5f);
            rig.track (kick).mute = true;
            expectPair (rig.run(), 0.0f, 0.25f);
            rig.track (kick).mute = false;
            rig.track (kick).solo = true;
            expectPair (rig.run(), 0.25f, 0.25f);
            rig.track (tracks::master).gainDb = TrackSettings::minDb;
            expectPair (rig.run(), 0.0f, 0.0f);
        }

        beginTest ("Sends add a copy, follow the volume, and behave with solo and mute");
        {
            Rig rig;
            rig.feed[kick] = 0.25f;
            rig.feed[snare] = 0.5f;
            rig.track (kick).sendDb[0] = 0.0;
            expectPair (rig.run(), 1.0f, 1.0f);
            rig.track (kick).solo = true;                    // still with its send
            expectPair (rig.run(), 0.5f, 0.5f);
            rig.track (kick).solo = false;
            rig.track (tracks::firstSend).solo = true;       // only what reaches the send
            expectPair (rig.run(), 0.25f, 0.25f);
            rig.track (tracks::firstSend).solo = false;
            rig.track (kick).mute = true;
            expectPair (rig.run(), 0.5f, 0.5f);
        }

        beginTest ("Tracks stay lined up when an effect on one of them adds delay");
        {
            Rig rig;
            rig.track (kick).effects.push_back (EffectSettings (EffectType::limiter));
            rig.track (kick).effects.push_back (EffectSettings (EffectType::saturator, { { 0, 0.0f } }));
            rig.track (snare).sendDb[0] = 0.0;
            rig.track (tracks::firstSend).effects.push_back (EffectSettings (EffectType::limiter));
            rig.run();
            std::vector<float> out;
            for (int b = 0; b < 4; ++b)
            {
                rig.mixer.clear (512);
                if (b == 0)
                    for (const auto t : { kick, snare })
                        rig.mixer.getTrack (t).setSample (0, 100, 0.1f);
                rig.mixer.process (512, 120.0);
                const auto* l = rig.mixer.getTrack (tracks::master).getReadPointer (0);
                out.insert (out.end(), l, l + 512);
            }
            const auto at = (int) std::distance (out.begin(), std::max_element (out.begin(), out.end()));
            expectEquals (at, 100 + rig.mixer.getLatency());
            expect (out[(size_t) at] > 0.27f, "the three copies should add up on one sample, but reached " + juce::String (out[(size_t) at]));
        }

        beginTest ("Removing an effect fades it out, then frees it");
        {
            Rig rig;
            rig.feed[kick] = 0.5f;
            rig.track (kick).effects.push_back (EffectSettings (EffectType::eq, { { eq::lowGain, -18.0f } }));
            const auto cut = rig.run (100).first;
            expect (cut < 0.1f);
            std::weak_ptr<Effect> watch = rig.planner.make (rig.settings)->tracks[kick].slots[0].effect;
            rig.track (kick).effects.clear();
            const auto next = rig.run (1);
            expect (next.first > cut && ! watch.expired());
            float last = 0.0f, jump = 0.0f;
            for (int b = 0; b < 20; ++b)
            {
                if (auto plan = rig.planner.dropFinished())
                    rig.mixer.setPlan (plan);
                rig.mixer.clear (64);
                juce::FloatVectorOperations::fill (rig.mixer.getTrack (kick).getWritePointer (0), 0.5f, 64);
                rig.mixer.process (64, 120.0);
                const auto* l = rig.mixer.getTrack (tracks::master).getReadPointer (0);
                for (int i = 0; i < 64; ++i)
                {
                    if (b > 0 || i > 0)
                        jump = juce::jmax (jump, std::abs (l[i] - last));
                    last = l[i];
                }
            }
            expect (jump < 0.01f);
            rig.planner.collectGarbage();
            expect (watch.expired());
            expectWithinAbsoluteError (last, 0.5f, 1.0e-6f);
        }

        beginTest ("The metronome stays in time with delayed tracks, and skips the effects");
        {
            Engine engine;
            MixerSettings settings;
            settings.tracks[tracks::master].effects.push_back (EffectSettings (EffectType::limiter));
            engine.setMixer (settings);
            engine.prepare (48000.0);
            engine.transport.play();
            std::vector<float> l (4800), r (4800);
            float* outs[] { l.data(), r.data() };
            engine.render (nullptr, 0, outs, 2, 4800);
            const auto first = std::distance (l.begin(), std::find_if (l.begin(), l.end(), [] (float v) { return v != 0.0f; }));
            expectEquals ((int) first, 73);   // 72 samples of look-ahead, and a click starts from zero
        }

        beginTest ("Sends: made when wanted, and old projects keep only those they used");
        {
            Project p;
            expect (! p.mixer.sends[0] && ! p.mixer.sends[1]);
            const auto a = p.addSend (EffectType::reverb), b = p.addSend ({});
            expect (a == tracks::firstSend && b == a + 1 && p.addSend ({}) == -1);
            expect (p.mixer.tracks[(size_t) a].effects[0].values[6] == 100.0f && p.mixer.tracks[(size_t) b].effects.empty());
            Project loaded;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expect (loaded.mixer.sends[0] && loaded.mixer.sends[1]);

            // Automation of a send goes with it, and nothing else does
            for (const auto& target : { Target { Target::What::sendA, tracks::firstSynth }, Target { Target::What::volume, a }, Target { Target::What::sendB, 0 }, Target { Target::What::volume, 0 } })
            {
                const auto track = *p.addTrack (Pattern::Kind::automation);
                auto& pattern = p.song.add (track);
                pattern.target = target;
                p.song.place (pattern.id, track.id, 0, 16);
            }
            const auto before = p.song.tracks.size();
            p.removeSend (a);
            expectEquals ((int) p.song.tracks.size(), (int) before - 2);
            expect (! p.mixer.sends[0] && p.mixer.sends[1] && p.mixer.tracks[(size_t) a] == TrackSettings());
            expectEquals (p.addSend ({}), a);

            const auto open = [&] (const juce::String& strips)
            {
                Project old;
                expect (Project::fromJson (R"({"app":"Deadbeat","format":7,"mixer":[)" + strips + "]}", old).wasOk());
                return old.mixer;
            };
            const juce::String reverb (R"({"track":"sendA","gainDb":0,"effects":[{"type":"reverb","on":true,"mix":100}]})");
            const auto unused = open (reverb), used = open (reverb + R"(,{"track":"synth1","sendA":-12})"), changed = open (R"({"track":"sendB","gainDb":-3,"effects":[]})");
            expect (! unused.sends[0] && unused.tracks[(size_t) a].effects.empty());
            expect (used.sends[0] && ! used.sends[1] && used.tracks[(size_t) a].effects.size() == 1);
            expect (changed.sends[1] && ! changed.sends[0]);
        }

        beginTest ("The whole mixer survives a save and load");
        {
            Project saved;
            auto& t = saved.mixer.tracks[snare];
            t.gainDb = -4.5;
            t.pan = -0.3;
            t.sendDb = { -12.0, -20.0 };
            t.mute = true;
            t.effects.push_back (EffectSettings (EffectType::delay, { { 0, 2.0f } }));
            t.effects.push_back (EffectSettings (EffectType::saturator, { { 1, 3.0f } }));
            t.effects[0].on = false;
            saved.mixer.tracks[tracks::firstAudio].duck = 0.65;
            saved.mixer.sends = { true, true };
            Project loaded;
            expect (Project::fromJson (saved.toJson(), loaded).wasOk());
            expectEquals (loaded.toJson(), saved.toJson());
            expectEquals (loaded.mixer.tracks[tracks::firstAudio].duck, 0.65);
            const auto& u = loaded.mixer.tracks[snare];
            expect (u.effects.size() == 2 && u.effects[0].type == EffectType::delay && ! u.effects[0].on && u.effects[1].values[1] == 3.0f);
            expect (u.effects[0].id != t.effects[0].id);
            expectEquals ((int) loaded.mixer.tracks[tracks::master].effects.size(), 1);

            expect (Project::fromJson ("{\"app\":\"Deadbeat\",\"format\":2,\"masterDb\":-7.25}", loaded).wasOk());
            expectEquals (loaded.mixer.tracks[tracks::master].gainDb, -7.25);
            expect (loaded.mixer.tracks[tracks::master].effects.empty());   // an old song shouldn't sound different
        }
    }
};

// --bench: how much of one CPU core the mixer needs.
inline int bench()
{
    const juce::ScopedNoDenormals noDenormals;
    const auto measure = [] (const juce::String& name, const MixerSettings& settings)
    {
        MixerPlanner planner;
        Mixer mixer;
        planner.prepare (48000.0);
        mixer.prepare (48000.0);
        mixer.setPlan (planner.make (settings));
        auto noise = Stereo::noise (480, 0.3f);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < 200; ++b)   // two seconds of sound
        {
            mixer.clear (480);
            for (int t = 0; t < tracks::firstSend; ++t)
            {
                mixer.getTrack (t).copyFrom (0, 0, noise.l.data(), 480);
                mixer.getTrack (t).copyFrom (1, 0, noise.r.data(), 480);
            }
            mixer.process (480, 120.0);
        }
        std::cout << "  " << name << ": " << juce::String ((juce::Time::getMillisecondCounterHiRes() - started) / 20.0, 2) << "% of one core" << std::endl;
    };

    measure ("New project", MixerSettings::starter());
    MixerSettings everything;
    for (int t = 0; t < numEffectTypes; ++t)
    {
        MixerSettings one;
        one.tracks[0].effects.push_back (EffectSettings ((EffectType) t));
        measure (juce::String ("One ") + EffectInfo::get ((EffectType) t).name, one);
        for (auto& track : everything.tracks)
            track.effects.push_back (EffectSettings ((EffectType) t));
    }
    measure ("Every effect on all " + juce::String (tracks::count) + " tracks", everything);
    return 0;
}

} // namespace deadbeat
