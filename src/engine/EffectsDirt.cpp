#include "EffectParts.h"

namespace deadbeat::parts
{

namespace
{
    // Runs a curve at a multiple of the sample rate, so the harmonics it adds don't fold back as harsh noise
    struct Bender
    {
        explicit Bender (size_t doublings) : oversampling (2, doublings, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true) {}
        juce::dsp::Oversampling<float> oversampling;

        int allocate (int most)    { oversampling.initProcessing ((size_t) most); return juce::roundToInt (oversampling.getLatencyInSamples()); }
        void clear()               { oversampling.reset(); }

        template <typename Curve>
        void run (float* left, float* right, int count, Curve&& curve)
        {
            float* sides[] { left, right };
            juce::dsp::AudioBlock<float> block (sides, 2, (size_t) count);
            auto up = oversampling.processSamplesUp (block);
            for (size_t side = 0; side < 2; ++side)
            {
                auto* data = up.getChannelPointer (side);
                for (size_t i = 0; i < up.getNumSamples(); ++i)
                    data[i] = curve (data[i]);
            }
            oversampling.processSamplesDown (block);
        }
    };

    class Distortion final : public Effect
    {
    public:
        Distortion() : Effect (EffectType::distortion) {}

    private:
        enum { kind, drive, bite, tone, output };

        void allocate() override    { latency = bender.allocate (sliceSize); }

        void clear() override
        {
            bender.clear();
            before = {};
            after = {};
            blockers = {};
            gain = {};
            back = {};
        }

        void update() override
        {
            // Tightens the bottom going in, and rolls the fizz off coming out
            shape = makeShelf (false, 700.0, values[bite] * 0.15, rate);
            tight = makeCut (true, 60.0, 0.7071, rate);
            soften = makeCut (false, values[tone], 0.7071, rate);
        }

        void run (float* left, float* right, int count) override
        {
            const auto wanted = decibels (values[drive]), wantedBack = decibels (values[output] - values[drive] * 0.25f);
            if (gain.value == 0.0f)
            {
                gain.value = wanted;
                back.value = wantedBack;
            }
            gain.aim (wanted, count);
            back.aim (wantedBack, count);

            for (int i = 0; i < count; ++i)
            {
                const auto g = gain.next();
                left[i] = g * before[0][1].next (shape, before[0][0].next (tight, left[i]));
                right[i] = g * before[1][1].next (shape, before[1][0].next (tight, right[i]));
            }

            switch (juce::roundToInt (values[kind]))
            {
                case 0:  bender.run (left, right, count, [] (float x) { return x / std::sqrt (1.0f + x * x); }); break;
                case 1:  bender.run (left, right, count, [] (float x) { return x > 0.0f ? 0.8f * std::tanh (3.6f * x) : 0.6f * std::tanh (3.0f * x); }); break;
                case 2:  bender.run (left, right, count, [] (float x) { return x > 0.0f ? juce::jmin (0.75f, x) : std::tanh (0.6f * x); }); break;
                default: bender.run (left, right, count, [] (float x) { return std::tanh (std::abs (x) * 1.4f) - 0.5f * std::tanh (x); }); break;
            }

            const auto keep = Blocker::keepFor (rate);
            for (int i = 0; i < count; ++i)
            {
                const auto g = back.next();
                left[i] = g * after[0].next (soften, blockers[0].next (left[i], keep));
                right[i] = g * after[1].next (soften, blockers[1].next (right[i], keep));
            }
        }

        Bender bender { 3 };
        Biquad shape, tight, soften;
        std::array<std::array<BiquadState, 2>, 2> before {};
        std::array<BiquadState, 2> after {};
        std::array<Blocker, 2> blockers {};
        Ramp gain, back;
    };

    //==========================================================================
    class Bitcrusher final : public Effect
    {
    public:
        Bitcrusher() : Effect (EffectType::bitcrusher) {}

    private:
        void clear() override    { held = {}; along = 1.0; }

        void run (float* left, float* right, int count) override
        {
            const auto steps = std::exp2 (values[0] - 1.0f);
            const auto speed = juce::jmin (1.0, values[1] / rate);
            for (int i = 0; i < count; ++i)
            {
                if ((along += speed) >= 1.0)
                {
                    along -= std::floor (along);
                    held = { std::round (left[i] * steps) / steps, std::round (right[i] * steps) / steps };
                }
                left[i] = held.first;
                right[i] = held.second;
            }
        }

        std::pair<float, float> held;
        double along = 1.0;
    };

    //==========================================================================
    class Tape final : public Effect
    {
    public:
        Tape() : Effect (EffectType::tape) {}

    private:
        enum { drive, wow, flutter, age, hiss };

        void allocate() override
        {
            latency = juce::roundToInt (0.006 * rate);
            for (auto& line : lines)
                line.allocate (2.0 * latency + 8.0);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            state = {};
            hissTone = {};
            company = {};
            offset = 0.0f;
        }

        void update() override
        {
            const auto worn = values[age] * 0.01;
            filters = { makeCut (false, juce::jmin (rate * 0.45, 18000.0 * std::pow (0.2, worn)), 0.7071, rate), makeBell (90.0, 1.0 + 2.0 * worn, 0.9, rate), makeCut (true, 25.0 + 60.0 * worn, 0.7071, rate) };
            for (auto& h : hissTone)
                h.setFrequency (6000.0, rate);
        }

        void run (float* left, float* right, int count) override
        {
            // Slow drift and quick shivers in the speed
            slow = wrap (slow + 0.7 * count / rate);
            slower = wrap (slower + 0.23 * count / rate);
            quick = wrap (quick + 9.3 * count / rate);
            const auto sway = 0.7 * std::sin (2.0 * pi * slow) + 0.3 * std::sin (2.0 * pi * slower);
            const auto target = (float) (rate * (0.0035 * values[wow] * 0.01 * sway + 0.00016 * values[flutter] * 0.01 * std::sin (2.0 * pi * quick)));
            Ramp drift { offset };
            drift.aim (target, count);

            const auto gain = decibels (values[drive]), back = 1.0f / std::pow (gain, 0.7f);
            const auto noise = juce::square (values[hiss] * 0.01f) * 0.02f;
            for (int i = 0; i < count; ++i)
            {
                const auto loud = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                const auto at = (float) latency + drift.next();
                const auto here = noise > 0.0f ? company.next (loud, rate) : 0.0f;
                for (size_t side = 0; side < 2; ++side)
                {
                    auto& data = (side == 0 ? left : right)[i];
                    lines[side].write (data);
                    const auto x = gain * lines[side].at (at + 1.0f);
                    auto y = back * x / std::sqrt (1.0f + x * x);
                    for (size_t f = 0; f < filters.size(); ++f)
                        y = state[side][f].next (filters[f], y);
                    if (noise > 0.0f)
                        y += here * noise * hissTone[side].high (random.next());
                    data = y;
                }
            }
            offset = drift.value;
        }

        std::array<SmoothLine, 2> lines;
        std::array<Biquad, 3> filters;
        std::array<std::array<BiquadState, 3>, 2> state {};
        std::array<OnePole, 2> hissTone;
        Presence company;
        Noise random;
        double slow = 0.0, slower = 0.3, quick = 0.0;
        float offset = 0.0f;
    };

    //==========================================================================
    class Clipper final : public Effect
    {
    public:
        Clipper() : Effect (EffectType::clipper) {}

    private:
        void allocate() override    { latency = bender.allocate (sliceSize); }
        void clear() override       { bender.clear(); }

        void run (float* left, float* right, int count) override
        {
            const auto top = decibels (values[1]), gain = decibels (values[0]) / top;
            const auto knee = 1.0f - 0.7f * values[2] * 0.01f;      // straight below this, then bends towards 1

            float loudest = 0.0f;
            for (int i = 0; i < count; ++i)
                loudest = juce::jmax (loudest, std::abs (left[i]), std::abs (right[i]));
            reduction.push (juce::jmax (0.0f, 20.0f * std::log10 (juce::jmax (1.0e-6f, loudest * gain))));

            bender.run (left, right, count, [=] (float x)
            {
                x *= gain;
                const auto size = std::abs (x);
                if (size <= knee)
                    return x;
                const auto room = 1.0f - knee;
                return std::copysign (room < 1.0e-4f ? 1.0f : knee + room * std::tanh ((size - knee) / room), x);
            });

            // Coming back down can overshoot by a hair
            for (auto* data : { left, right })
                for (int i = 0; i < count; ++i)
                    data[i] = top * juce::jlimit (-1.0f, 1.0f, data[i]);
        }

        Bender bender { 2 };
    };
}

std::shared_ptr<Effect> makeDirt (EffectType type)
{
    switch (type)
    {
        case EffectType::distortion:  return std::make_shared<Distortion>();
        case EffectType::bitcrusher:  return std::make_shared<Bitcrusher>();
        case EffectType::tape:        return std::make_shared<Tape>();
        case EffectType::clipper:     return std::make_shared<Clipper>();
        default:                      return nullptr;
    }
}

} // namespace deadbeat::parts
