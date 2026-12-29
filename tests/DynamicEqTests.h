#pragma once

#include "MixerTests.h"
#include "engine/DynamicEq.h"
#include "engine/Loudness.h"

namespace deadbeat
{

struct DynamicEqTests final : juce::UnitTest
{
    DynamicEqTests() : UnitTest ("DynamicEq") {}

    using Changes = std::initializer_list<std::pair<int, float>>;

    static EffectSettings make (bool linear, Changes changes)
    {
        EffectSettings s (EffectType::dynamicEq, changes);
        s.values[dyn::linear] = linear ? 1.0f : 0.0f;
        return s;
    }

    static Stereo run (const EffectSettings& e, Stereo s, double rate = 48000.0)
    {
        s.run (*Effect::create (e, rate), e.values);
        return s;
    }

    static double gainAt (const EffectSettings& e, double hz, float level = 0.1f)
    {
        return toDb (run (e, Stereo::sine (144000, hz, level)).level (hz, 96000, 48000) / level);
    }

    void runTest() override
    {
        using namespace dyn;

        beginTest ("The Parametric EQ is still there, and still what it was");
        {
            const auto& tone = EffectGroup::all()[1].types;
            expect (std::find (tone.begin(), tone.end(), EffectType::eq) != tone.end() && std::find (tone.begin(), tone.end(), EffectType::dynamicEq) != tone.end());
            expect (EffectInfo::get (EffectType::eq).params.size() == 12 && *EffectInfo::fromKey ("eq") == EffectType::eq);
            std::set<juce::String> keys;
            for (const auto& p : EffectInfo::get (EffectType::dynamicEq).params)
                keys.insert (p.key);
            expectEquals ((int) keys.size(), (int) dyn::count);
        }

        beginTest ("Flat changes nothing but the time it takes");
        for (const auto linear : { false, true })
        {
            const auto e = make (linear, {});
            auto effect = Effect::create (e, 48000.0);
            const auto late = (size_t) effect->getLatency();
            expect (linear ? late == 5120 : late == 0);
            const auto before = Stereo::noise (48000, 0.5f);
            auto s = before;
            s.run (*effect, e.values);
            auto worst = 0.0f;
            for (size_t i = late + 2000; i < s.l.size(); ++i)
                worst = juce::jmax (worst, std::abs (s.l[i] - before.l[i - late]), std::abs (s.r[i] - before.r[i - late]));
            expect (worst < 2.0e-5f, "off by " + juce::String (worst, 7));
        }

        beginTest ("The sound matches the curve on screen");
        for (const auto linear : { false, true })
        {
            const auto e = make (linear, { { lowCut, 60.0f }, { lowSlope, 3.0f }, { highCut, 14000.0f }, { highSlope, 2.0f },
                                           { band (0, gain), 5.0f }, { band (0, freq), 200.0f }, { band (1, freq), 600.0f }, { band (1, gain), -9.0f }, { band (1, width), 2.0f },
                                           { band (2, freq), 3000.0f }, { band (2, gain), 6.0f }, { band (3, gain), -4.0f }, { band (4, on), 1.0f }, { band (4, gain), 12.0f }, { band (4, width), 5.0f } });
            auto worst = 0.0;
            for (const auto hz : { 40.0, 100.0, 250.0, 600.0, 1000.0, 3000.0, 9000.0, 15000.0 })
            {
                const auto off = std::abs (gainAt (e, hz) - getCurve (e.values, hz, 48000.0));
                worst = juce::jmax (worst, off);
                expect (off < (! linear ? 0.05 : hz < 90.0 ? 1.0 : 0.6), juce::String (hz) + " Hz is off by " + juce::String (off, 3));
            }
            logMessage (juce::String ("    ") + (linear ? "linear" : "quick") + ": off by at most " + juce::String (worst, 3) + " dB");
        }

        beginTest ("Every slope falls as steeply as it says, with no bump");
        for (const auto linear : { false, true })
            for (int s = 0; s < (int) slopes.size(); ++s)
            {
                const auto e = make (linear, { { lowCut, 1000.0f }, { lowSlope, (float) s } });
                expectWithinAbsoluteError (gainAt (e, 1000.0), -3.0, 0.4);
                expectWithinAbsoluteError (gainAt (e, 4000.0), getCuts (e.values, 4000.0, 48000.0), 0.1);
                if (slopes[(size_t) s] <= 48)
                    expectWithinAbsoluteError (gainAt (e, 500.0, 0.9f), -(double) slopes[(size_t) s], 1.4);
            }

        beginTest ("Linear phase: a click comes out the same forwards and backwards");
        {
            const auto e = make (true, { { band (1, gain), 9.0f }, { band (3, gain), -6.0f }, { lowCut, 90.0f } });
            Stereo click (48000);
            click.l[20000] = click.r[20000] = 1.0f;
            const auto s = run (e, click);
            const auto centre = (size_t) (20000 + 5120);
            auto lopsided = 0.0f;
            for (size_t i = 1; i < 3000; ++i)
                lopsided = juce::jmax (lopsided, std::abs (s.l[centre + i] - s.l[centre - i]));
            expect (s.l[centre] > 0.5f && lopsided < 0.001f, juce::String (lopsided, 5));
        }

        beginTest ("A band reacts to its own part of the sound");
        for (const auto linear : { false, true })
        {
            const auto level = juce::Decibels::decibelsToGain (-12.0f);
            const auto down = make (linear, { { band (1, moves), 1.0f }, { band (1, freq), 1000.0f }, { band (1, threshold), -24.0f }, { band (1, ratio), 4.0f } });
            expectWithinAbsoluteError (gainAt (down, 1000.0, level), -9.0, 0.7);            // 12 over at 4:1
            expectWithinAbsoluteError (gainAt (down, 1000.0, 0.03f), 0.0, 0.1);
            expectWithinAbsoluteError (gainAt (down, 8000.0, level), 0.0, 0.3);
            auto up = down;
            up.values[(size_t) band (1, when)] = 1.0f;
            up.values[(size_t) band (1, ratio)] = 2.0f;
            expectWithinAbsoluteError (gainAt (up, 1000.0, juce::Decibels::decibelsToGain (-36.0f)), 6.0, 0.7);
            expectWithinAbsoluteError (gainAt (up, 1000.0, level), 0.0, 0.1);
            const auto open = make (linear, { { band (1, moves), 1.0f }, { band (1, freq), 1000.0f }, { band (1, threshold), -24.0f }, { band (1, ratio), 0.5f }, { band (1, when), 1.0f } });
            expectWithinAbsoluteError (gainAt (open, 1000.0, juce::Decibels::decibelsToGain (-34.0f)), -10.0, 1.0);
        }

        beginTest ("The whole sound can be turned down too");
        expectWithinAbsoluteError (gainAt (make (false, { { wide, 1.0f }, { wideThreshold, -24.0f }, { wideRatio, 2.0f } }), 1000.0, juce::Decibels::decibelsToGain (-12.0f)), -6.0, 0.4);

        beginTest ("Working on the middle, the sides, or one side leaves the rest alone");
        for (const auto linear : { false, true })
            for (int c = 0; c < 5; ++c)
            {
                auto s = Stereo::sine (144000, 1000.0, 0.2f);
                const auto other = Stereo::sine (144000, 1500.0, 0.1f);
                for (size_t i = 0; i < s.l.size(); ++i)
                {
                    s.l[i] += other.l[i];                                                  // 1000 in the middle, 1500 at the sides
                    s.r[i] -= other.l[i];
                }
                const auto e = make (linear, { { band (1, freq), 1200.0f }, { band (1, gain), 12.0f }, { band (1, width), 0.3f }, { channels, (float) c } });
                const auto out = run (e, s);
                const auto raised = [&] (const std::vector<float>& side, double hz, double level)
                {
                    Stereo one (0);
                    one.l = side;
                    return toDb (one.level (hz, 96000, 48000) / level) > 6.0;
                };
                expect (raised (out.l, 1000.0, 0.2) == (c == stereo || c == middle || c == left), "middle " + juce::String (c));
                expect (raised (out.l, 1500.0, 0.1) == (c == stereo || c == sides || c == left), "sides " + juce::String (c));
                expect (raised (out.r, 1000.0, 0.2) == (c == stereo || c == middle || c == right), "right " + juce::String (c));
            }

        beginTest ("Match loudness, and listening to one band or only what changes");
        for (const auto linear : { false, true })
        {
            const auto noise = Stereo::noise (480000, 0.2f);
            const auto loudness = [] (const Stereo& s)
            {
                KWeight k;
                k.prepare (48000.0);
                return KWeight::toLufs (k.add (s.l.data() + 336000, s.r.data() + 336000, 144000) / 144000.0);
            };
            auto e = make (linear, { { band (3, gain), 12.0f } });
            const auto louder = loudness (run (e, noise)) - loudness (noise);
            e.values[match] = 1.0f;
            const auto matched = loudness (run (e, noise)) - loudness (noise);
            expect (louder > 6.0 && std::abs (matched) < 0.5, juce::String (louder, 2) + " then " + juce::String (matched, 2));

            const auto solo = make (linear, { { band (1, freq), 1000.0f }, { band (1, width), 4.0f }, { band (1, gain), -9.0f }, { listen, 2.0f } });
            expectWithinAbsoluteError (gainAt (solo, 1000.0), 0.0, 0.2);
            expect (gainAt (solo, 100.0) < -25.0 && gainAt (solo, 9000.0) < -20.0);
            const auto change = make (linear, { { band (1, freq), 1000.0f }, { band (1, gain), 6.0206f }, { listen, (float) listenToChange } });
            expectWithinAbsoluteError (gainAt (change, 1000.0), 0.0, 0.3);
            expect (gainAt (change, 30.0) < -25.0);
        }

        beginTest ("Nothing clicks when a band, shape, slope or anything else is switched");
        for (const auto linear : { false, true })
        {
            auto e = make (linear, { { band (0, gain), 9.0f }, { lowCut, 40.0f } });
            auto effect = Effect::create (e, 48000.0);
            auto s = Stereo::sine (240000, 150.0, 0.2f);
            const auto natural = s.roughness (0, 48000);
            size_t at = 0;
            for (const auto& [p, v] : Changes { { band (0, on), 0.0f }, { band (0, on), 1.0f }, { band (0, shape), 1.0f }, { band (0, shape), 2.0f }, { lowSlope, 6.0f }, { lowSlope, 0.0f }, { highCut, 300.0f }, { band (0, moves), 1.0f }, { wide, 1.0f }, { band (0, freq), 900.0f } })
            {
                s.run (*effect, e.values, true, 120.0, at, at + 20000);
                at += 20000;
                e.values[(size_t) p] = v;
            }
            for (size_t part = 1; part < 10; ++part)
            {
                const auto rough = s.roughness (part * 20000 - 10000, part * 20000 + 10000);
                expect (rough < natural * 4.0f, "change " + juce::String (part) + " is " + juce::String (rough / natural, 1) + " times as rough");
            }
        }

        beginTest ("Switching phase in the mixer makes a new one, and keeps everything in time");
        {
            MixerPlanner planner;
            Mixer mixer;
            planner.prepare (48000.0);
            mixer.prepare (48000.0);
            MixerSettings m;
            m.tracks[0].effects.push_back (make (false, {}));
            const auto id = m.tracks[0].effects[0].id;
            mixer.setPlan (planner.make (m));
            expectEquals (mixer.getLatency(), 0);
            const auto quick = planner.find (id);
            m.tracks[0].effects[0].values[band (0, gain)] = 3.0f;
            mixer.setPlan (planner.make (m));
            expect (planner.find (id) == quick);
            m.tracks[0].effects[0].values[linear] = 1.0f;
            mixer.setPlan (planner.make (m));
            expect (planner.find (id) != quick && planner.find (id) != nullptr && planner.getSound (id) != nullptr);
            expectEquals (mixer.getLatency(), 5120);
        }

        beginTest ("It costs little");
        const auto cost = [&] (const char* what, const EffectSettings& e)
        {
            auto effect = Effect::create (e, 48000.0);
            auto s = Stereo::noise (480000, 0.3f);
            const auto began = juce::Time::getMillisecondCounterHiRes();
            s.run (*effect, e.values, true, 120.0, 0, 0, 480);
            const auto percent = (juce::Time::getMillisecondCounterHiRes() - began) / 100.0;
            logMessage (juce::String ("    ") + what + ": " + juce::String (percent, 2) + "% of a core");
            return percent;
        };
        for (const auto linear : { false, true })
        {
            auto e = make (linear, {});
            for (int b = 0; b < numBands; ++b)
            {
                e.values[(size_t) band (b, on)] = 1.0f;
                e.values[(size_t) band (b, gain)] = 4.0f;
            }
            cost (linear ? "linear, six bands" : "quick, six bands", e);
            for (int b = 0; b < numBands; ++b)
                e.values[(size_t) band (b, moves)] = 1.0f;
            expect (cost (linear ? "linear, all moving" : "quick, all moving", e) < 25.0);
        }
    }
};

} // namespace deadbeat
