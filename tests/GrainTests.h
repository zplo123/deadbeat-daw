#pragma once

#include "SynthTests.h"
#include "engine/Comb.h"
#include "engine/Grains.h"

namespace deadbeat
{

struct GrainTests final : juce::UnitTest
{
    GrainTests() : UnitTest ("Grains") {}

    static double dbAt (const std::vector<double>& power, double binHz, double hz)
    {
        double most = 1.0e-30;
        for (auto i = (int) (hz / binHz) - 3; i <= (int) (hz / binHz) + 3; ++i)
            most = juce::jmax (most, power[(size_t) juce::jmax (0, i)]);
        return 10.0 * std::log10 (most);
    }

    // The strongest frequency between two others
    static double findPeak (const std::vector<double>& power, double binHz, double from, double to)
    {
        auto best = (size_t) (from / binHz);
        for (auto i = best; i <= (size_t) (to / binHz); ++i)
            if (power[i] > power[best])
                best = i;
        return (double) best * binHz;
    }

    static juce::String text (double x)    { return juce::String (x, 3); }

    void runTest() override
    {
        constexpr auto rate = 48000.0;
        beginTest ("Combs: every type rings in tune, however damped");
        for (int k = 0; k < Comb::numKinds; ++k)
            for (const auto hz : { 55.0f, 130.81f, 261.63f, 880.0f })
                for (const auto damping : { 0.0f, 0.3f, 0.7f })
                {
                    Comb comb;
                    comb.prepare (rate);
                    std::vector<float> l (48000 * 3), r (l.size());
                    juce::Random random (5);
                    for (size_t i = 0; i < l.size(); ++i)
                        l[i] = r[i] = 0.2f * (random.nextFloat() * 2.0f - 1.0f);
                    auto peak = 0.0f;
                    for (size_t at = 0; at < l.size(); at += 32)
                        comb.run ((Comb::Kind) k, hz, 0.9f, damping, l.data() + at, r.data() + at, 32);
                    for (const auto x : l)
                        peak = juce::jmax (peak, std::abs (x));
                    // A click has every frequency in it alike
                    l.assign (131072, 0.0f);
                    r = l;
                    l[0] = 1.0f;
                    comb.clear();
                    for (size_t at = 0; at < 65536; at += 32)
                        comb.run ((Comb::Kind) k, hz, 0.9f, damping, l.data() + at, r.data() + at, 32);
                    juce::dsp::FFT (16).performFrequencyOnlyForwardTransform (l.data());
                    const auto found = findPeak ({ l.begin(), l.begin() + 32768 }, rate / 65536.0, hz * 0.75, hz * 1.33);
                    // A high note that's damped a lot has such a broad peak that its lower side wins
                    expect (std::abs (found - hz) < juce::jmax (0.8, hz * (damping > 0.5f && hz > 500.0f ? 0.026 : 0.006)), juce::String (k) + " at " + text (hz) + ", damped " + text (damping) + ": " + text (found));
                    expect (peak < 6.0f && peak > 0.05f, "peak " + text (peak));
                }

        beginTest ("Combs: the picture is what's heard, and nothing runs away");
        for (int k = 0; k < Comb::numKinds; ++k)
        {
            Comb comb;
            comb.prepare (rate);
            std::vector<float> l (32768), r (l.size());
            l[0] = r[0] = 1.0f;
            for (size_t at = 0; at < l.size(); at += 32)
                comb.run ((Comb::Kind) k, 220.0f, 0.5f, 0.3f, l.data() + at, r.data() + at, 32);
            juce::dsp::FFT fft (15);
            l.resize (65536);
            fft.performFrequencyOnlyForwardTransform (l.data());
            auto worst = 0.0;
            for (const auto hz : { 60.0, 110.0, 220.0, 330.0, 441.0, 700.0, 1500.0, 4000.0 })
                worst = juce::jmax (worst, std::abs (juce::Decibels::gainToDecibels ((double) l[(size_t) std::lround (hz / rate * 32768.0)])
                                                     - Comb::getDb ((Comb::Kind) k, 220.0f, 0.5f, 0.3f, (float) (std::lround (hz / rate * 32768.0) * rate / 32768.0))));
            expect (worst < 1.0, juce::String (k) + ": " + text (worst) + " dB out");

            juce::Random random (k);
            comb.clear();
            auto peak = 0.0f;
            for (int i = 0; i < 4000; ++i)
            {
                float a[32], b[32];
                for (int n = 0; n < 32; ++n)
                    a[n] = b[n] = random.nextFloat() * 2.0f - 1.0f;
                comb.run ((Comb::Kind) k, 20.0f * std::pow (400.0f, random.nextFloat()), 1.0f, random.nextFloat(), a, b, 32);
                for (const auto x : a)
                    peak = std::isfinite (x) ? juce::jmax (peak, std::abs (x)) : 1.0e9f;
            }
            expect (peak < 12.0f, "wild: " + text (peak));
        }

        beginTest ("Graintables: the note, the tone and the speed have nothing to do with each other");
        {
            auto p = SynthTests::still();
            p.warp[0] = Warp::grain;
            p.table[0] = Wave::yoy;
            p.values[param::osc (0, param::pos)] = 0.3f;
            p.values[(size_t) param::grainMotion (0)] = 0.0f;
            const auto play = [&] (int pitch) { auto rig = std::make_unique<SynthRig> (p, rate); rig->synth.start (pitch, 100, 0, 1 << 30); rig->run (3.0); return rig; };
            double lowest = 100.0, highest = -100.0;
            for (const auto pitch : { 24, 36, 48, 60, 72 })
            {
                const auto played = play (pitch);
                const auto& rig = *played;
                const auto power = rig.spectrum();
                const auto hz = SynthTests::noteHz (pitch);
                double on = 0.0, off = 0.0;
                for (size_t i = 8; (double) i * rig.binHz() < 6000.0; ++i)
                {
                    const auto overtone = (double) i * rig.binHz() / hz;
                    (std::abs (overtone - std::round (overtone)) * hz / rig.binHz() < 4.0 ? on : off) += power[i];
                }
                if (pitch > 30)
                    expect (off < on * 0.001, "in tune at " + juce::String (pitch) + ": " + text (10.0 * std::log10 (off / on)));
                const auto loud = rig.loudness (0.3, 1.0);
                logMessage ("    at " + juce::String (pitch) + ": " + text (loud) + " dB, peak " + text (rig.peak()));
                lowest = juce::jmin (lowest, loud);
                highest = juce::jmax (highest, loud);
                expect (rig.peak() < 1.5f, "peak " + text (rig.peak()));
            }
            logMessage ("    loudness over four octaves: " + text (lowest) + " to " + text (highest));
            expect (highest - lowest < 8.0);

            // Shift moves the tone and leaves the note
            const auto centre = [&]
            {
                const auto played = play (36);
                const auto& rig = *played;
                const auto power = rig.spectrum();
                double sum = 0.0, total = 0.0;
                for (size_t i = 20; (double) i * rig.binHz() < 12000.0; ++i)
                {
                    sum += power[i] * std::log2 ((double) i * rig.binHz());
                    total += power[i];
                }
                return sum / total;
            };
            const auto usual = centre();
            p.values[(size_t) param::grainShift (0)] = 0.75f;
            const auto shifted = centre();
            logMessage ("    an octave of shift: " + text (shifted - usual));
            expect (shifted - usual > 0.5 && shifted - usual < 1.4);
            p.values[(size_t) param::grainShift (0)] = 0.5f;

            // Motion wanders through the table, and none stays put
            const auto change = [&] (float motion)
            {
                p.values[(size_t) param::grainMotion (0)] = motion;
                SynthRig rig (p, rate);
                rig.synth.start (48, 100, 0, 1 << 30);
                rig.run (0.3);
                const auto before = rig.synth.scope.values[(size_t) param::osc (0, param::pos)].load();
                rig.run (0.4);
                return std::abs (rig.synth.scope.values[(size_t) param::osc (0, param::pos)].load() - before);
            };
            expect (change (0.0f) < 1.0e-6f && change (0.6f) > 0.01f, text (change (0.0f)) + " " + text (change (0.6f)));
        }

        beginTest ("Graintables: switching, sliding and unison without clicks or breaking");
        {
            juce::Random random (9);
            for (int i = 0; i < 40; ++i)
            {
                auto p = SynthTests::still();
                p.mono = random.nextBool();
                for (int o = 0; o < 2; ++o)
                {
                    p.on[(size_t) o] = true;
                    p.warp[(size_t) o] = random.nextInt (4) == 0 ? Warp::none : Warp::grain;
                    p.table[(size_t) o] = random.nextInt (12);
                    for (int k = 0; k < param::perOsc; ++k)
                        p.values[(size_t) param::osc (o, k)] = random.nextFloat();
                    p.values[(size_t) param::grainMotion (o)] = random.nextFloat();
                    p.values[(size_t) param::grainShift (o)] = random.nextFloat();
                }
                p.on[SynthPatch::filter1] = true;
                p.filter[0] = FilterType::combPlus + random.nextInt (6);
                p.values[param::filter (0, param::reso)] = random.nextFloat();
                p.values[param::filter (0, param::cutoff)] = random.nextFloat();
                SynthRig rig (p, i % 2 == 0 ? 48000.0 : 44100.0);
                rig.synth.start (20 + random.nextInt (90), 100, 0, 20000);
                rig.run (0.3, 1 + random.nextInt (500));
                rig.synth.start (20 + random.nextInt (90), 100, 0, 20000);
                rig.run (0.5, 1 + random.nextInt (500));
                expect (rig.peak() < 12.0f, "trial " + juce::String (i) + ": " + text (rig.peak()));
            }
        }

        beginTest ("Any sound becomes a graintable, in tune");
        {
            for (const auto hz : { 55.0, 110.0, 187.3, 440.0 })
            {
                // A voice sliding up a little, whose tone gets brighter
                std::vector<float> sound (44100 * 2);
                auto phase = 0.0;
                for (size_t i = 0; i < sound.size(); ++i)
                {
                    const auto t = (double) i / (double) sound.size();
                    phase += hz * (1.0 + 0.04 * t) / 44100.0;
                    for (int h = 1; h < 12; ++h)
                        sound[i] += (float) (0.2 * std::pow (0.4 + 0.5 * t, h) * std::sin (juce::MathConstants<double>::twoPi * h * phase));
                }
                const auto table = makeGrains (sound.data(), (int) sound.size(), 44100.0);
                expect (table != nullptr);
                if (table == nullptr)
                    continue;
                expect (std::abs (table->getGrainHz() / hz - 1.02) < 0.025, "found " + text (table->getGrainHz()) + " for " + text (hz));
                expect (std::abs (table->getSeconds() - 2.0) < 0.1 && table->getNumFrames() > 40);

                // Each frame follows on from the last, instead of jumping about
                auto worst = 1.0;
                for (int f = 1; f < table->getNumFrames(); ++f)
                {
                    double both = 0.0, a = 1.0e-9, b = 1.0e-9;
                    for (int i = 0; i < Wavetable::size; ++i)
                    {
                        const auto x = (double) table->frame (f - 1, 0)[i], y = (double) table->frame (f, 0)[i];
                        both += x * y;
                        a += x * x;
                        b += y * y;
                    }
                    worst = juce::jmin (worst, both / std::sqrt (a * b));
                }
                expect (worst > 0.9, "lined up: " + text (worst));
            }

            auto noise = MeterTests::pink (44100, 3);
            const auto table = makeGrains (noise.data(), (int) noise.size(), 44100.0);
            expect (table != nullptr && table->getNumFrames() > 20);
            const std::vector<float> silence (44100);
            expect (makeGrains (silence.data(), 44100, 44100.0) == nullptr && makeGrains (noise.data(), 300, 44100.0) == nullptr);
        }

        beginTest ("A synth's own effects are heard before its track's, follow the note, and are saved");
        {
            Project p;
            p.synths[1].effects = { EffectSettings (EffectType::comb), EffectSettings (EffectType::distortion) };
            p.synths[1].effectsOn = false;
            p.mixer.tracks[tracks::firstSynth + 1].effects = { EffectSettings (EffectType::reverb) };
            const auto played = p.getPlayedMixer().tracks[tracks::firstSynth + 1].effects;
            expect (played.size() == 3 && played[0].type == EffectType::comb && ! played[0].on && played[2].type == EffectType::reverb && played[2].on);
            Project loaded;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expectEquals (loaded.synths[1].toVar()["effects"].size(), 2);
            expect (! loaded.synths[1].effectsOn);
            expectEquals (loaded.toJson(), p.toJson());
            const auto* copy = p.duplicateTrack (p.song.tracks[2].id, false);
            expect (copy != nullptr && p.synths[(size_t) copy->slot].effects.size() == 2 && p.synths[(size_t) copy->slot].effects[0].id != p.synths[1].effects[0].id);

            // White noise through a comb that follows two notes
            for (const auto pitch : { 48, 55 })
            {
                Engine engine;
                engine.prepare (rate);
                engine.metronomeOn = false;
                Project q;
                auto noise = SynthTests::still();
                noise.on = { false, false, false, true, false, false };
                noise.values[param::noise] = 1.0f;
                noise.values[param::noise + 1] = 0.5f;
                noise.effects = { EffectSettings (EffectType::comb, { { 2, 90.0f } }) };
                q.synths[0] = noise;
                engine.setMixer (q.getPlayedMixer());
                engine.setSynth (0, noise);
                std::vector<float> l (480), r (480);
                float* outs[] { l.data(), r.data() };
                engine.holdKey (0, pitch, 100);
                SynthRig rig (noise, rate);
                rig.left.clear();
                for (int i = 0; i < 400; ++i)
                {
                    engine.render (nullptr, 0, outs, 2, 480);
                    if (i > 50)
                        rig.left.insert (rig.left.end(), l.begin(), l.end());
                }
                const auto hz = SynthTests::noteHz (pitch), found = findPeak (rig.spectrum(), rig.binHz(), hz * 0.8, hz * 1.25);
                expect (std::abs (found - hz) < 3.0, "follows " + text (hz) + ": " + text (found));
            }
        }

        beginTest ("What graintables and combs cost");
        for (const auto grains : { false, true })
        {
            auto p = SynthTests::still();
            p.table[0] = Wave::growl;
            p.warp[0] = grains ? Warp::grain : Warp::none;
            p.values[param::osc (0, param::unison)] = 6.0f / 15.0f;
            SynthRig rig (p, rate);
            for (const auto pitch : { 36, 40, 43, 48 })
                rig.synth.start (pitch, 100, 0, 1 << 30);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            rig.run (4.0);
            logMessage ("    " + juce::String (grains ? "grains" : "plain") + ", 4 notes of 7: " + juce::String ((juce::Time::getMillisecondCounterHiRes() - start) / 40.0, 2) + "% of a core");
        }
    }
};

} // namespace deadbeat
