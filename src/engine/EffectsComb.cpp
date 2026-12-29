#include "EffectParts.h"
#include "Comb.h"

namespace deadbeat
{

namespace
{
    using namespace parts;

    // Two combs, one after the other or side by side, which can move in time with the song and follow the note a synth is playing
    class CombFilter final : public Effect
    {
    public:
        CombFilter() : Effect (EffectType::comb) {}

    private:
        enum { type1, tune1, ring1, damp1, type2, tune2, ring2, damp2, route, driven, speed, motion, shape, spread, follow };

        // One comb for each side, so they can be tuned apart
        struct Pair
        {
            std::array<Comb, 2> sides;
            int kind = -1;                        // what's running now, or -1 for nothing
            float volume = 0.0f;
        };

        void allocate() override
        {
            for (auto& pair : pairs)
                for (auto& side : pair.sides)
                    side.prepare (rate);
            latency = bender.allocate (sliceSize);
        }

        void clear() override
        {
            for (auto& pair : pairs)
            {
                for (auto& side : pair.sides)
                    side.clear();
                pair.kind = -1;
                pair.volume = 0.0f;
            }
            bender.clear();
            moved = -1.0f;
            push = 0.0f;
        }

        void rest (int numSamples, double beatsPerSample) override    { freeBeat += numSamples * beatsPerSample; }

        // Where the motion is, from 0 to 1
        float getMotion (double at) const
        {
            const auto along = (float) wrap (at);
            switch (juce::roundToInt (values[shape]))
            {
                case 1:     return 1.0f - along;
                case 2:     return along;
                case 3:     return std::array { 0.0f, 1.0f, 0.35f, 0.75f, 0.15f, 0.9f, 0.5f, 0.6f }[(size_t) (along * 7.999f)];
                default:    return 0.5f - 0.5f * std::cos (along * juce::MathConstants<float>::twoPi);
            }
        }

        void run (float* left, float* right, int count) override
        {
            const auto beatsPerSample = tempo / 60.0 / rate;
            freeBeat = songBeat >= 0.0 ? songBeat : freeBeat;
            const auto wanted = getMotion (freeBeat / syncBeats[(size_t) juce::roundToInt (values[speed])]);
            moved = moved < 0.0f ? wanted : wanted + (moved - wanted) * std::exp (-(float) count / (0.003f * (float) rate));     // so a jump doesn't click
            freeBeat += count * beatsPerSample;

            // The drive goes first, as a comb rings out whatever overtones it's given
            const auto from = push, slope = (values[driven] * 0.01f - push) / (float) (count * 2);
            push = values[driven] * 0.01f;
            auto n = 0;                               // the left side comes first, then the right
            bender.run (left, right, count, [&] (float x)
            {
                const auto amount = from + slope * (float) (n++ % (count * 2) + 1);
                const auto gain = 1.0f + 15.0f * amount * amount;
                return x + juce::jmin (1.0f, amount * 5.0f) * (std::tanh (gain * x) / (1.0f + 1.6f * amount) - x);
            });

            const auto isParallel = values[route] > 0.5f && juce::roundToInt (values[type2]) > 0;
            float dry[2][sliceSize];
            std::copy_n (left, count, dry[0]);
            std::copy_n (right, count, dry[1]);
            runPair (pairs[0], juce::roundToInt (values[type1]), tune1, left, right, count);
            if (isParallel)
                runPair (pairs[1], juce::roundToInt (values[type2]) - 1, tune2, dry[0], dry[1], count);
            else
                return runPair (pairs[1], juce::roundToInt (values[type2]) - 1, tune2, left, right, count);
            for (int i = 0; i < count; ++i)
            {
                left[i] = 0.7f * (left[i] + dry[0][i]);
                right[i] = 0.7f * (right[i] + dry[1][i]);
            }
        }

        void runPair (Pair& pair, int kind, int tune, float* left, float* right, int count)
        {
            // Another type fades in once the last has faded out, over 4 ms each
            const auto before = pair.volume;
            const auto step = (float) count / (0.004f * (float) rate);
            if (pair.kind != kind && pair.volume <= 0.0f)
            {
                pair.kind = kind;
                for (auto& side : pair.sides)
                    side.clear();
            }
            pair.volume = juce::jlimit (0.0f, 1.0f, pair.volume + (pair.kind == kind && kind >= 0 ? step : -step));
            if (pair.kind < 0)
                return;

            const auto base = values[(size_t) tune] + (values[follow] > 0.5f && playedNote >= 0.0f ? playedNote - 60.0f : 0.0f) + values[motion] * moved;
            float* sides[] { left, right };
            for (size_t s = 0; s < 2; ++s)
            {
                const auto apart = (s == 0 ? -0.5f : 0.5f) * juce::square (values[spread] * 0.01f) * 2.0f;
                const auto hz = juce::jlimit (20.0f, juce::jmin (12000.0f, (float) rate * 0.3f), 440.0f * std::exp2 ((base + apart - 69.0f) / 12.0f));
                float made[sliceSize], unused[sliceSize] {};
                std::copy_n (sides[s], count, made);
                pair.sides[s].run ((Comb::Kind) pair.kind, hz, values[(size_t) tune + 1] * 0.01f, values[(size_t) tune + 2] * 0.01f, made, unused, count);
                Ramp volume { before };
                volume.aim (pair.volume, count);
                for (int i = 0; i < count; ++i)
                    sides[s][i] += volume.next() * (made[i] - sides[s][i]);
            }
        }

        std::array<Pair, 2> pairs;
        Bender bender { 1 };
        double freeBeat = 0.0;
        float moved = -1.0f, push = 0.0f;
    };
}

std::shared_ptr<Effect> parts::makeComb()    { return std::make_shared<CombFilter>(); }

} // namespace deadbeat
