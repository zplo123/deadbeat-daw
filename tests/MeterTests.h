#pragma once

#include "MixerTests.h"
#include "engine/DynamicEq.h"
#include "engine/Loudness.h"
#include "engine/TonalBalance.h"

namespace deadbeat
{

struct MeterTests final : juce::UnitTest
{
    MeterTests() : UnitTest ("Meters") {}

    using Parts = std::vector<std::pair<double, double>>;     // dBFS of a 1 kHz sine in both sides, and for how long

    static LoudnessMeter::Reading measure (const Parts& parts, double rate = 48000.0, double hz = 1000.0, double phase = 0.0)
    {
        LoudnessMeter meter;
        meter.prepare (rate);
        std::vector<float> block (4801);
        std::int64_t at = 0;
        for (const auto& [db, seconds] : parts)
        {
            const auto level = std::pow (10.0, db * 0.05);
            for (auto left = (std::int64_t) (seconds * rate); left > 0;)
            {
                const auto n = (int) juce::jmin (left, (std::int64_t) block.size());
                for (int i = 0; i < n; ++i, ++at)
                    block[(size_t) i] = (float) (level * std::sin (juce::MathConstants<double>::twoPi * hz * (double) at / rate + phase));
                meter.add (block.data(), block.data(), n);
                left -= n;
            }
        }
        return meter.get();
    }

    static std::vector<float> pink (size_t n, int seed = 1)
    {
        // Paul Kellet's filter
        juce::Random random (seed);
        std::array<double, 7> b {};
        std::vector<float> out (n);
        for (auto& x : out)
        {
            const auto w = random.nextDouble() * 2.0 - 1.0;
            b[0] = 0.99886 * b[0] + w * 0.0555179;  b[1] = 0.99332 * b[1] + w * 0.0750759;  b[2] = 0.96900 * b[2] + w * 0.1538520;
            b[3] = 0.86650 * b[3] + w * 0.3104856;  b[4] = 0.55000 * b[4] + w * 0.5329522;  b[5] = -0.7616 * b[5] - w * 0.0168980;
            x = (float) ((b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362) * 0.05);
            b[6] = w * 0.115926;
        }
        return out;
    }

    void runTest() override
    {
        const auto near = [this] (double found, double wanted, double by, const juce::String& what) { expect (std::abs (found - wanted) <= by, what + ": " + juce::String (found, 2) + ", not " + juce::String (wanted, 2)); };

        beginTest ("Loudness: the test signals from EBU Tech 3341");
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        {
            const auto one = measure ({ { -23, 20 } }, rate);
            near (one.integrated, -23.0, 0.1, "1, integrated");
            near (one.shortTerm, -23.0, 0.1, "1, short-term");
            near (one.momentary, -23.0, 0.1, "1, momentary");
        }
        near (measure ({ { -33, 20 } }).integrated, -33.0, 0.1, "2");
        near (measure ({ { -36, 10 }, { -23, 60 }, { -36, 10 } }).integrated, -23.0, 0.1, "3");
        near (measure ({ { -72, 10 }, { -36, 10 }, { -23, 60 }, { -36, 10 }, { -72, 10 } }).integrated, -23.0, 0.1, "4");
        near (measure ({ { -26, 20 }, { -20, 20.1 }, { -26, 20 } }).integrated, -23.0, 0.1, "5");

        beginTest ("Loudness range: the ones from EBU Tech 3342");
        near (measure ({ { -20, 20 }, { -30, 20 } }).range, 10.0, 1.0, "1");
        near (measure ({ { -20, 20 }, { -15, 20 } }).range, 5.0, 1.0, "2");
        near (measure ({ { -40, 20 }, { -20, 20 } }).range, 20.0, 1.0, "3");
        near (measure ({ { -50, 20 }, { -35, 20 }, { -20, 20 }, { -35, 20 }, { -50, 20 } }).range, 15.0, 1.0, "4");

        beginTest ("True peak finds what's between the samples");
        for (const auto& [part, degrees] : { std::pair (4.0, 0.0), { 4.0, 45.0 }, { 6.0, 60.0 }, { 8.0, 67.5 } })
        {
            TruePeak meter;                                        // once it's going, as a sudden start really does overshoot
            auto most = 0.0f;
            for (int i = 0; i < 4800; ++i)
                if (const auto peak = meter.next ((float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * i / part + degrees * juce::MathConstants<double>::pi / 180.0))); i > 100)
                    most = juce::jmax (most, peak);
            const auto db = juce::Decibels::gainToDecibels (most);
            expect (db < -5.8f && db > -6.4f, juce::String (db, 2));      // as near as the standard asks
        }

        beginTest ("The loudness meter only listens, and starts over with the song");
        {
            const EffectSettings e (EffectType::loudness);
            auto effect = Effect::create (e, 48000.0);
            auto s = Stereo::sine (48000 * 6, 1000.0, 0.1f);
            const auto before = s;
            for (size_t at = 0; at < s.l.size(); at += 480)
                effect->process (s.l.data() + at, s.r.data() + at, 480, e.values, true, 120.0, -1.0);
            expect (s.l == before.l && s.r == before.r);
            const auto* scope = effect->getLoudness();
            near (scope->get().integrated, -20.0, 0.1, "integrated");
            expect (scope->count.load() == 60);
            for (size_t at = 0; at < 48000; at += 480)
                effect->process (s.l.data() + at, s.r.data() + at, 480, e.values, true, 120.0, (double) at / 24000.0);
            expect (scope->count.load() == 10, "over again when it plays: " + juce::String (scope->count.load()));
            scope->wantsReset = true;
            effect->process (s.l.data(), s.r.data(), 480, e.values, true, 120.0, 4.0);
            expect (scope->count.load() == 0 && scope->get().integrated == LoudnessMeter::nothing);
            expect (loud::getTarget (EffectSettings (EffectType::loudness, { { loud::target, 9.0f }, { loud::level, -7.5f } }).values).level == -7.5f);
            expect (loud::getTarget (e.values).level == -14.0f);
        }

        beginTest ("Tonal balance: pink noise is level, white rises, and only the shape counts");
        const auto noise = pink (48000 * 20);
        TonalMeter level;
        level.prepare (48000.0);
        level.add (noise.data(), (int) noise.size(), 30.0);
        const auto curve = level.getCurve();
        const auto [low, high] = std::minmax_element (curve.db.begin() + 6, curve.db.begin() + 56);
        expect (*high - *low < 3.0f, juce::String (*high - *low, 2));
        {
            const auto white = Stereo::noise (48000 * 10, 0.3f);
            TonalMeter m;
            m.prepare (48000.0);
            m.add (white.l.data(), (int) white.l.size(), 30.0);
            near (m.getCurve().db[48] - m.getCurve().db[24], 12.0, 1.0, "four octaves of white noise");
            auto quiet = noise;
            for (auto& x : quiet)
                x *= 0.1f;
            TonalMeter q;
            q.prepare (48000.0);
            q.add (quiet.data(), (int) quiet.size(), 30.0);
            const auto a = TonalMeter::line (curve, TonalTarget::usual()[0]), b = TonalMeter::line (q.getCurve(), TonalTarget::usual()[0]);
            for (size_t i = 6; i < 56; ++i)
                expectWithinAbsoluteError (a.db[i], b.db[i], 0.05f);
            std::vector<float> silence (48000 * 3);
            const auto before = q.getCurve();
            q.add (silence.data(), (int) silence.size(), 3.0);
            expect (q.isQuiet());
            for (size_t i = 6; i < 56; ++i)
                expectWithinAbsoluteError (q.getCurve().db[i], before.db[i], 1.0f);
            const auto tone = Stereo::sine (48000 * 5, 60.0, 0.5f);
            TonalMeter t;
            t.prepare (48000.0);
            t.add (tone.l.data(), (int) tone.l.size(), 10.0);
            near (t.getCrest(), 3.01, 0.3, "a sine's crest");
        }

        beginTest ("The built-in targets make sense, and every band can be inside them");
        for (const auto& t : TonalTarget::usual())
        {
            const auto on = TonalMeter::line (t.middle, t);
            for (size_t i = 0; i < on.db.size(); ++i)
                expect (std::abs (on.db[i] - t.middle.db[i]) < 0.01f && t.reach.db[i] > 1.0f, t.name);
            expect (t.crestHigh > t.crestLow + 2.0f && TonalTarget::find (t.name).middle == t.middle);
        }
        expect (TonalTarget::find ("not there").name == TonalTarget::usual().front().name);

        beginTest ("A target made from songs");
        {
            const juce::TemporaryFile temp;
            const auto folder = temp.getFile().getSiblingFile (temp.getFile().getFileNameWithoutExtension() + "-tonal");
            expect (folder.createDirectory().wasOk());
            juce::Array<juce::File> songs;
            for (int n = 0; n < 2; ++n)
            {
                const auto file = folder.getChildFile ("song" + juce::String (n) + ".wav");
                std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
                const auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
                const auto part = pink (44100 * 8, n + 3);
                const float* data[] { part.data() };
                writer->writeFromFloatArrays (data, 1, (int) part.size());
                songs.add (file);
            }
            songs.add (folder.getChildFile ("missing.wav"));
            const auto made = TonalTarget::fromSongs ("Mine", songs);
            expect (made.has_value());
            if (made.has_value())
            {
                const auto [least, most] = std::minmax_element (made->middle.db.begin() + 6, made->middle.db.begin() + 56);
                expect (*most - *least < 4.0f);
                expect (made->save (folder));
                const auto loaded = TonalTarget::load (folder.getChildFile ("Mine.tonal"));
                expect (loaded.has_value() && loaded->name == "Mine" && std::abs (loaded->middle.db[20] - made->middle.db[20]) < 0.001f);
            }
            expect (! TonalTarget::fromSongs ("None", { folder.getChildFile ("missing.wav") }).has_value());
            expect (! TonalTarget::fromSongs ("Stopped", songs, [] { return true; }).has_value());
            folder.getChildFile ("bad.tonal").replaceWithText ("{\"middle\":[1,2]}");
            expect (! TonalTarget::load (folder.getChildFile ("bad.tonal")).has_value());
            folder.deleteRecursively();
        }

        beginTest ("Tonal balance leaves the sound alone, and can play just one part of it");
        {
            const EffectSettings e (EffectType::tonal);
            auto s = Stereo::noise (48000, 0.3f);
            const auto before = s;
            s.run (*Effect::create (e, 48000.0), e.values);
            expect (s.l == before.l && s.r == before.r);
            const auto at = [] (int part, double hz)
            {
                auto tone = Stereo::sine (96000, hz, 0.2f);
                const EffectSettings solo (EffectType::tonal, { { tonal::listen, (float) part } });
                tone.run (*Effect::create (solo, 48000.0), solo.values);
                return toDb (tone.level (hz, 48000, 48000) / 0.2);
            };
            expect (at (1, 80.0) > -0.5 && at (1, 2000.0) < -60.0 && at (2, 700.0) > -0.5 && at (2, 60.0) < -40.0 && at (4, 15000.0) > -0.5 && at (4, 1000.0) < -60.0);
        }

        beginTest ("Both are saved with a project, target and all");
        {
            Project p;
            p.mixer.tracks[tracks::master].effects = { EffectSettings (EffectType::tonal), EffectSettings (EffectType::loudness, { { loud::target, 3.0f } }), EffectSettings (EffectType::dynamicEq, { { dyn::band (2, dyn::gain), 5.0f } }) };
            p.mixer.tracks[tracks::master].effects[0].text = "House";
            Project loaded;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expectEquals (loaded.toJson(), p.toJson());
            const auto& effects = loaded.mixer.tracks[tracks::master].effects;
            expect (effects.size() == 3 && effects[0].text == "House" && effects[1].values[loud::target] == 3.0f && effects[2].values[(size_t) dyn::band (2, dyn::gain)] == 5.0f);
        }
    }
};

} // namespace deadbeat
