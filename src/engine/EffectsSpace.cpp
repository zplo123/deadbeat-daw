#include "EffectParts.h"
#include <complex>
#include <mutex>

namespace deadbeat::parts
{

namespace
{
    // The sound of a clap in each of the Convolver's spaces, made here rather than recorded, and ready to multiply with.
    struct Spaces
    {
        static constexpr int block = 512, bins = block + 1, count = 8;

        struct Spectrum { std::array<float, bins> real, imaginary; };
        struct Space { std::array<std::vector<Spectrum>, 2> sides; };

        std::array<Space, count> all;
        double rate = 0.0;
        size_t longest = 0;

        static std::shared_ptr<const Spaces> get (double rate)
        {
            // Shared, as they're the same for every Convolver
            static std::mutex lock;
            static std::vector<std::weak_ptr<const Spaces>> made;
            const std::scoped_lock hold (lock);
            for (const auto& m : made)
                if (auto s = m.lock(); s != nullptr && s->rate == rate)
                    return s;

            const auto s = std::make_shared<const Spaces> (rate);
            std::erase_if (made, [] (const auto& m) { return m.expired(); });
            made.push_back (s);
            return s;
        }

        static void transform (juce::dsp::FFT& fft, const float* samples, int numSamples, Spectrum& result)
        {
            std::array<float, block * 4> data {};
            std::copy_n (samples, numSamples, data.begin());
            fft.performRealOnlyForwardTransform (data.data(), true);
            for (size_t i = 0; i < bins; ++i)
            {
                result.real[i] = data[i * 2];
                result.imaginary[i] = data[i * 2 + 1];
            }
        }

        explicit Spaces (double r) : rate (r)
        {
            juce::dsp::FFT fft (juce::roundToInt (std::log2 (block * 2)));
            for (int i = 0; i < count; ++i)
                for (int side = 0; side < 2; ++side)
                {
                    auto sound = make (i, side);
                    double energy = 0.0;
                    for (const auto x : sound)
                        energy += (double) x * x;
                    const auto scale = (float) (0.9 / std::sqrt (energy + 1.0e-12));
                    for (auto& x : sound)
                        x *= scale;

                    auto& spectra = all[(size_t) i].sides[(size_t) side];
                    for (size_t at = 0; at < sound.size(); at += block)
                        transform (fft, sound.data() + at, (int) juce::jmin ((size_t) block, sound.size() - at), spectra.emplace_back());
                    longest = juce::jmax (longest, spectra.size());
                }
        }

        std::vector<float> make (int which, int side) const
        {
            Noise random;
            random.seed += (std::uint32_t) (which * 7919 + side * 104729);
            for (int i = 0; i < 8; ++i)
                random.next();

            const auto silence = [&] (double seconds) { return std::vector<float> ((size_t) (seconds * rate), 0.0f); };
            const auto filter = [] (std::vector<float>& s, const Biquad& b) { BiquadState state; for (auto& x : s) x = state.next (b, x); };

            // Early echoes, then a wash that gets duller as it fades
            const auto room = [&] (double seconds, double firstMs, double lastMs, int echoes, double bright, double dull, float wash)
            {
                auto s = silence (seconds * 1.25);
                for (int i = 0; i < echoes; ++i)
                {
                    const auto along = (i + 0.5 + 0.4 * random.next()) / echoes;
                    const auto at = (size_t) ((firstMs + (lastMs - firstMs) * along * along) * 0.001 * rate);
                    if (at < s.size())
                        s[at] += (random.next() > 0.0f ? 1.0f : -1.0f) * (float) (0.9 * std::pow (0.25, along));
                }
                OnePole tone;
                for (size_t i = 0; i < s.size(); ++i)
                {
                    const auto t = (double) i / rate, along = t / seconds;
                    if (i % 64 == 0)
                        tone.setFrequency (dull + (bright - dull) * std::exp (-4.0 * along), rate);
                    const auto arrives = juce::jmin (1.0, t * 1000.0 / juce::jmax (1.0, lastMs * 0.6));
                    s[i] = tone.low (s[i] * 4.0f + random.next() * wash * (float) (arrives * std::pow (10.0, -3.0 * along)));
                }
                filter (s, makeCut (true, 40.0, 0.7071, rate));
                return s;
            };

            switch (which)
            {
                case 0:  return room (0.45, 2.0, 28.0, 14, 9000.0, 3000.0, 0.5f);
                case 1:  return room (1.1, 6.0, 60.0, 9, 5500.0, 1800.0, 0.6f);
                case 2:  return room (2.3, 14.0, 90.0, 12, 8000.0, 1500.0, 0.5f);
                case 3:  return room (1.7, 0.0, 4.0, 6, 16000.0, 6000.0, 1.0f);

                case 4:
                {
                    // Each trip along a spring smears a clap into a chirp
                    auto s = silence (1.5), wave = silence (1.5);
                    wave[0] = 1.0f;
                    const auto trip = (size_t) ((side == 0 ? 0.041 : 0.0465) * rate);
                    for (size_t n = 0; n < 10; ++n)
                    {
                        for (int a = 0; a < 36; ++a)
                        {
                            float in = 0.0f, out = 0.0f;
                            for (size_t i = trip * n; i < juce::jmin (wave.size(), trip * n + trip * 8); ++i)
                            {
                                const auto x = wave[i];
                                out = 0.62f * x + in - 0.62f * out;
                                in = x;
                                wave[i] = out;
                            }
                        }
                        std::move_backward (wave.begin(), wave.end() - (std::ptrdiff_t) trip, wave.end());
                        std::fill_n (wave.begin(), trip, 0.0f);
                        for (size_t i = 0; i < s.size(); ++i)
                            s[i] += wave[i] = wave[i] * -0.72f;
                    }
                    filter (s, makeCut (false, 4200.0, 0.9, rate));
                    filter (s, makeCut (true, 120.0, 0.7071, rate));
                    return s;
                }

                case 5:
                case 6:
                {
                    auto s = silence (0.04);
                    s[side == 0 ? 0 : 2] = 1.0f;
                    if (which == 5)
                        for (const auto& b : { makeCut (true, 75.0, 0.9, rate), makeBell (120.0, 3.0, 1.0, rate), makeBell (420.0, -5.0, 0.9, rate), makeBell (2600.0, 7.0, 1.1, rate),
                                               makeCut (false, 4800.0, 0.9, rate), makeCut (false, 5600.0, 0.6, rate) })
                            filter (s, b);
                    else
                        for (const auto& b : { makeCut (true, 420.0, 0.9, rate), makeCut (true, 380.0, 0.6, rate), makeBell (1700.0, 8.0, 1.8, rate),
                                               makeCut (false, 3100.0, 0.9, rate), makeCut (false, 3400.0, 0.6, rate) })
                            filter (s, b);
                    return s;
                }

                default:
                {
                    auto s = silence (0.35);
                    constexpr double rings[] { 510.0, 1187.0, 1873.0, 2741.0, 3960.0 };
                    for (size_t i = 0; i < s.size(); ++i)
                        for (int k = 0; k < 5; ++k)
                        {
                            const auto t = (double) i / rate;
                            s[i] += (float) (std::sin (2.0 * pi * rings[k] * (side == 0 ? 1.0 : 1.013) * t) * std::exp (-t * (18.0 + 9.0 * k)) / (1.0 + k * 0.4));
                        }
                    return s;
                }
            }
        }
    };

    // Collects sound a block at a time, then multiplies it with the space's spectrum.
    class Convolver final : public Effect
    {
    public:
        Convolver() : Effect (EffectType::convolver) { tailSeconds = 0.5; }

    private:
        static constexpr int block = Spaces::block;

        void allocate() override
        {
            spaces = Spaces::get (rate);
            latency = block;
            for (auto& side : sides)
            {
                side.past.assign (spaces->longest, {});
                side.pre.allocate (0.2 * rate + 2.0);
            }
        }

        void clear() override
        {
            for (auto& side : sides)
            {
                for (auto& p : side.past)
                    p = {};
                side.in.fill (0.0f);
                side.out.fill (0.0f);
                side.pre.clear();
                side.filters = {};
            }
            filled = newest = 0;
            space = -1;
        }

        void update() override
        {
            cuts = { makeCut (true, values[2], 0.7071, rate), makeCut (false, values[3], 0.7071, rate) };
        }

        void run (float* left, float* right, int count) override
        {
            const auto wait = (size_t) (values[1] * 0.001 * rate) + 1;
            for (int i = 0; i < count; ++i)
            {
                for (size_t s = 0; s < 2; ++s)
                {
                    auto& side = sides[s];
                    auto& data = (s == 0 ? left : right)[i];
                    side.pre.write (data);
                    side.in[filled + block] = side.pre.read (wait);
                    data = side.filters[1].next (cuts[1], side.filters[0].next (cuts[0], side.out[filled]));
                }
                if (++filled == block)
                {
                    filled = 0;
                    multiply();
                }
            }
        }

        void multiply()
        {
            const auto wanted = juce::roundToInt (values[0]);
            const auto last = std::exchange (space, wanted) < 0 ? wanted : previous;
            previous = wanted;
            newest = (newest + spaces->longest - 1) % spaces->longest;

            for (size_t s = 0; s < 2; ++s)
            {
                auto& side = sides[s];
                Spaces::transform (fft, side.in.data(), block * 2, side.past[newest]);
                std::copy_n (side.in.begin() + block, block, side.in.begin());
                listen (side, s, wanted, side.out);

                // A new space fades in over the old one
                if (last != wanted)
                {
                    std::array<float, block> old;
                    listen (side, s, last, old);
                    for (size_t i = 0; i < block; ++i)
                        side.out[i] = old[i] + (side.out[i] - old[i]) * (float) i / (float) block;
                }
            }
        }

        struct Side
        {
            std::vector<Spaces::Spectrum> past;
            std::array<float, block * 2> in {};
            std::array<float, block> out {};
            Line pre;
            std::array<BiquadState, 2> filters {};
        };

        void listen (const Side& side, size_t s, int which, std::array<float, block>& out)
        {
            const auto& sound = spaces->all[(size_t) which].sides[s];
            Spaces::Spectrum sum {};
            for (size_t p = 0; p < sound.size(); ++p)
            {
                const auto& a = side.past[(newest + p) % spaces->longest];
                const auto& b = sound[p];
                for (size_t i = 0; i < Spaces::bins; ++i)
                {
                    sum.real[i] += a.real[i] * b.real[i] - a.imaginary[i] * b.imaginary[i];
                    sum.imaginary[i] += a.real[i] * b.imaginary[i] + a.imaginary[i] * b.real[i];
                }
            }

            std::array<float, block * 4> data {};
            for (size_t i = 0; i < Spaces::bins; ++i)
            {
                data[i * 2] = sum.real[i];
                data[i * 2 + 1] = sum.imaginary[i];
            }
            fft.performRealOnlyInverseTransform (data.data());
            std::copy_n (data.begin() + block, block, out.begin());
        }

        std::shared_ptr<const Spaces> spaces;
        juce::dsp::FFT fft { 10 };
        std::array<Side, 2> sides;
        std::array<Biquad, 2> cuts;
        size_t filled = 0, newest = 0;
        int space = -1, previous = 0;
    };

    //==========================================================================
    class PingPong final : public Effect
    {
    public:
        PingPong() : Effect (EffectType::pingPong)    { tailSeconds = longest * 2.0 + 0.5; }

    private:
        enum { time, feedback, width, lowCut, highCut };
        static constexpr double longest = 6.0;

        void allocate() override
        {
            for (auto& line : lines)
                line.allocate (longest * rate);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            for (auto* filters : { &lows, &highs })
                for (auto& f : *filters)
                    f.state = 0.0f;
            current = 0;
            fade = 1.0f;
        }

        void update() override
        {
            wanted = (size_t) juce::jlimit (1.0, longest * rate, syncBeats[(size_t) juce::roundToInt (values[time])] * 60.0 / tempo * rate);
            for (size_t side = 0; side < 2; ++side)
            {
                lows[side].setFrequency (values[lowCut], rate);
                highs[side].setFrequency (values[highCut], rate);
            }
        }

        void run (float* left, float* right, int count) override
        {
            if (current == 0)
                current = next = wanted;
            if (fade >= 1.0f && wanted != current)
            {
                next = wanted;
                fade = 0.0f;
            }
            const auto fadeStep = (float) (1.0 / (0.03 * rate)), amount = values[feedback] * 0.01f, wide = values[width] * 0.01f;

            for (int i = 0; i < count; ++i)
            {
                if (fade < 1.0f && (fade += fadeStep) >= 1.0f)
                    current = next;

                std::array<float, 2> echo;
                for (size_t side = 0; side < 2; ++side)
                {
                    echo[side] = lines[side].read (current);
                    if (fade < 1.0f)
                        echo[side] += fade * (lines[side].read (next) - echo[side]);
                    echo[side] = highs[side].low (lows[side].high (echo[side]));
                }

                // Everything goes in on the left, and each side feeds the other
                lines[0].write (0.5f * (left[i] + right[i]) + amount * echo[1]);
                lines[1].write (echo[0]);
                const auto middle = 0.5f * (echo[0] + echo[1]), edge = 0.5f * wide * (echo[0] - echo[1]);
                left[i] = middle + edge;
                right[i] = middle - edge;
            }
        }

        std::array<Line, 2> lines;
        std::array<OnePole, 2> lows, highs;
        size_t wanted = 1, current = 0, next = 1;
        float fade = 1.0f;
    };

    //==========================================================================
    // A reverb that feeds itself through a pitch shifter, so the tail climbs.
    class Shimmer final : public Effect
    {
    public:
        Shimmer() : Effect (EffectType::shimmer)    { tailSeconds = 2.0; }

    private:
        void allocate() override
        {
            tank.allocate (rate);
            for (auto& s : shifters)
                s.allocate (rate);
        }

        void clear() override
        {
            tank.clear();
            for (auto& s : shifters)
                s.clear();
            for (auto& b : back)
                b.fill (0.0f);
        }

        void update() override    { tank.update (values[0], values[3], 10.0f, values[4], values[5], 100.0f); }

        void run (float* left, float* right, int count) override
        {
            constexpr float ratios[] { 2.0f, 1.4983071f, 4.0f, 0.5f };
            const auto ratio = ratios[juce::roundToInt (values[2])], amount = 1.6f * values[1] * 0.01f, window = (float) (0.09 * rate);

            for (int i = 0; i < count; ++i)
                for (size_t side = 0; side < 2; ++side)
                {
                    // What came out one slice ago. The curve keeps the loop from ever running away.
                    const auto again = shifters[side].next (back[side][at], ratio, window);
                    (side == 0 ? left : right)[i] += std::tanh (amount * again);
                    if (side == 1)
                        at = (at + 1) % back[0].size();
                }

            tank.run (left, right, count);
            auto to = (at + back[0].size() - (size_t) count) % back[0].size();
            for (int i = 0; i < count; ++i, to = (to + 1) % back[0].size())
            {
                back[0][to] = left[i];
                back[1][to] = right[i];
            }
        }

        Tank tank;
        std::array<Shifter, 2> shifters;
        std::array<std::array<float, sliceSize>, 2> back {};
        size_t at = 0;
    };
}

std::shared_ptr<Effect> makeSpace (EffectType type)
{
    switch (type)
    {
        case EffectType::convolver:  return std::make_shared<Convolver>();
        case EffectType::pingPong:   return std::make_shared<PingPong>();
        case EffectType::shimmer:    return std::make_shared<Shimmer>();
        default:                     return nullptr;
    }
}

} // namespace deadbeat::parts
