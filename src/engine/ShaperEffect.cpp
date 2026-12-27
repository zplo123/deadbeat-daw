#include "EffectParts.h"

// Runs the shapers of one effect, one after another. Each splits the sound into up to three bands, works out where its curves
// are for every sample, moves its sound to match, and puts the bands back together.
namespace deadbeat
{

using namespace parts;

namespace
{
    constexpr int slice = 32;
    using Heights = std::array<double, slice>;
    using Sound = std::array<std::array<float, slice>, 2>;

    // Everything one band of one shaper needs for a slice of sound
    struct Job
    {
        float *left, *right;
        const Heights &first, &second;                    // where its curves are
        const ShaperBand& band;
        int count;
        double rate, turn;                                // the length of a turn, in samples
        double beat;                                      // and of a beat

        int choose (size_t knob) const    { return juce::roundToInt (band.knobs[knob]); }
    };

    // Works out something slow from a height at every eighth sample, with straight lines between
    struct Glide
    {
        float now = 0.0f;
        bool fresh = true;

        template <typename Function>
        void fill (std::array<float, slice>& out, const Heights& heights, int count, Function&& from)
        {
            if (std::exchange (fresh, false))
                now = from (heights[0]);
            for (int i = 0; i < count; i += 8)
            {
                const auto size = juce::jmin (8, count - i);
                const auto target = from (heights[(size_t) (i + size - 1)]);
                const auto step = (target - now) / (float) size;
                for (int j = 0; j < size; ++j)
                    out[(size_t) (i + j)] = now += step;
                now = target;
            }
        }
    };

    class Shaping
    {
    public:
        virtual ~Shaping() = default;
        virtual void allocate (double) {}
        virtual void clear() = 0;
        virtual void run (const Job&) = 0;
    };

    //==========================================================================
    class VolumeShaping final : public Shaping
    {
        void clear() override    { trim = {}; }
        void run (const Job& job) override
        {
            std::array<float, slice> gain;
            trim.fill (gain, job.first, job.count, [&] (double) { return decibels (job.band.knobs[0]); });
            for (int i = 0; i < job.count; ++i)
            {
                const auto g = gain[(size_t) i] * (float) job.first[(size_t) i];
                job.left[i] *= g;
                job.right[i] *= g;
            }
        }
        Glide trim;
    };

    //==========================================================================
    // The last while of sound, for going back in time
    struct History
    {
        static constexpr double seconds = 40.0;
        std::array<std::vector<float>, 2> data;
        size_t mask = 0, head = 0, valid = 0;             // everything before the last `valid` samples is forgotten

        void allocate (double rate)
        {
            for (auto& side : data)
                side.assign ((size_t) juce::nextPowerOfTwo ((int) (seconds * rate)), 0.0f);
            mask = data[0].size() - 1;
            head = valid = 0;
        }

        void push (const float* left, const float* right, int count)
        {
            for (int i = 0; i < count; ++i, ++head)
            {
                data[0][head & mask] = left[i];
                data[1][head & mask] = right[i];
            }
            valid = juce::jmin (valid + (size_t) count, mask - 8);
        }

        // 0 back is the newest
        float read (size_t side, double back) const
        {
            const auto whole = (size_t) back;
            const auto t = (float) (back - (double) whole);
            const auto get = [&] (size_t b) { return b < valid ? data[side][(head - 1 - b) & mask] : 0.0f; };
            const auto b = get (whole);
            if (t == 0.0f)
                return b;
            const auto a = get (whole > 0 ? whole - 1 : 0), c = get (whole + 1), d = get (whole + 2);
            const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
            return ((c3 * t + c2) * t + c1) * t + b;
        }
    };

    class TimeShaping final : public Shaping
    {
    public:
        const History* history = nullptr;

        static double getReach (const ShaperBand& band, double turn, double beat, double rate)
        {
            const std::array<double, 6> all { turn, 4.0 * beat, 8.0 * beat, 16.0 * beat, 0.01 * rate, 0.02 * rate };
            return juce::jmin (all[(size_t) juce::jlimit (0, 5, juce::roundToInt (band.knobs[0]))], (History::seconds - 1.0) * rate);
        }

        void clear() override    { last = -1.0; left = 0; }
        void run (const Job& job) override
        {
            const auto reach = getReach (job.band, job.turn, job.beat, job.rate);
            const auto length = job.choose (1) == 0 ? (int) (0.004 * job.rate) : 0;
            for (int i = 0; i < job.count; ++i)
            {
                const auto back = (1.0 - job.first[(size_t) i]) * reach;
                const auto behind = (double) (job.count - 1 - i);          // the history already has the rest of this slice
                if (last >= 0.0 && std::abs (back - last) > 64.0)
                {
                    from = last;
                    left = length;
                }
                last = back;
                job.left[i] = history->read (0, behind + back);
                job.right[i] = history->read (1, behind + back);
                if (left > 0)
                {
                    const auto old = (float) left-- / (float) (length + 1);
                    job.left[i] += old * (history->read (0, behind + from) - job.left[i]);
                    job.right[i] += old * (history->read (1, behind + from) - job.right[i]);
                }
            }
        }

    private:
        double last = -1.0, from = 0.0;
        int left = 0;
    };

    //==========================================================================
    class FilterShaping final : public Shaping
    {
        struct Stage
        {
            float a = 0.0f, b = 0.0f;
            struct Out { float low, band, high; };
            Out next (float in, float g, float k)
            {
                const auto a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1;
                const auto v3 = in - b, v1 = a1 * a + a2 * v3, v2 = b + a2 * a + g * a2 * v3;
                a = 2.0f * v1 - a;
                b = 2.0f * v2 - b;
                return { v2, v1, in - k * v1 - v2 };
            }
        };

        void clear() override    { stages = {}; cutoffs = {}; damping = {}; }
        void run (const Job& job) override
        {
            enum { low12, low24, high12, high24, band, notch, peak };
            const auto type = job.choose (0);
            const auto drive = decibels (job.band.knobs[2]), makeUp = 1.0f / std::sqrt (drive);
            std::array<std::array<float, slice>, 2> g;
            std::array<float, slice> k;
            for (size_t side = 0; side < 2; ++side)
            {
                const auto apart = job.band.knobs[1] / 24.0 * (side == 0 ? 1.0 : -1.0);
                cutoffs[side].fill (g[side], job.first, job.count, [&] (double y) { return (float) std::tan (pi * juce::jlimit (15.0, job.rate * 0.45, 20.0 * std::exp2 (10.0 * y + apart)) / job.rate); });
            }
            damping.fill (k, job.second, job.count, [] (double y) { return (float) (2.0 * std::exp2 (-5.6 * y)); });

            for (size_t side = 0; side < 2; ++side)
            {
                auto* data = side == 0 ? job.left : job.right;
                auto& s = stages[side];
                for (int i = 0; i < job.count; ++i)
                {
                    const auto n = (size_t) i;
                    auto in = data[i];
                    if (job.band.knobs[2] > 0.0f)
                        in = std::tanh (in * drive) * makeUp;
                    const auto quieter = type <= high24 && k[n] < 1.0f ? std::sqrt (std::sqrt (k[n])) : 1.0f;    // high resonance is loud enough
                    const auto out = s[0].next (in, g[side][n], k[n]);
                    switch (type)
                    {
                        case low12:   data[i] = out.low * quieter; break;
                        case low24:   data[i] = s[1].next (out.low, g[side][n], 1.0f).low * quieter; break;
                        case high12:  data[i] = out.high * quieter; break;
                        case high24:  data[i] = s[1].next (out.high, g[side][n], 1.0f).high * quieter; break;
                        case band:    data[i] = out.band * k[n]; break;
                        case notch:   data[i] = in - out.band * k[n]; break;
                        default:      data[i] = in + 3.0f * out.band * k[n]; break;
                    }
                }
            }
        }

        std::array<std::array<Stage, 2>, 2> stages {};
        std::array<Glide, 2> cutoffs;
        Glide damping;
    };

    //==========================================================================
    // Uses the slope of each curve's area in place of the curve itself, which keeps most of the harsh folded overtones out
    class DriveShaping final : public Shaping
    {
        enum { warm, tube, hard, octave, fold, sharp };

        static double shape (int style, double x)
        {
            switch (style)
            {
                case warm:    return std::tanh (x);
                case tube:    return x > 0.0 ? 1.0 - std::exp (-x) : x / (1.0 - x);
                case hard:    return juce::jlimit (-1.0, 1.0, x);
                case octave:  return 1.2 * std::tanh (std::abs (x));
                case fold:    return std::sin (0.5 * pi * x);
                default:      { const auto u = wrap ((x + 1.0) * 0.25) * 4.0 - 1.0; return u <= 1.0 ? u : 2.0 - u; }
            }
        }

        static double area (int style, double x)
        {
            const auto softArea = [] (double v) { return std::abs (v) + std::log1p (std::exp (-2.0 * std::abs (v))) - 0.69314718055994531; };
            switch (style)
            {
                case warm:    return softArea (x);
                case tube:    return x > 0.0 ? x + std::exp (-x) - 1.0 : -x - std::log (1.0 - x);
                case hard:    return std::abs (x) <= 1.0 ? 0.5 * x * x : std::abs (x) - 0.5;
                case octave:  return x < 0.0 ? -1.2 * softArea (x) : 1.2 * softArea (x);
                case fold:    return -2.0 / pi * std::cos (0.5 * pi * x);
                default:      { const auto u = wrap ((x + 1.0) * 0.25) * 4.0 - 1.0; return u <= 1.0 ? 0.5 * u * u : 2.0 * u - 0.5 * u * u - 1.0; }
            }
        }

        void clear() override    { before = {}; blockers = {}; tilts = {}; output = {}; }
        void run (const Job& job) override
        {
            const auto style = job.choose (0);
            const auto keep = Blocker::keepFor (job.rate);
            const auto low = decibels (job.band.knobs[1] * -0.09f), high = decibels (job.band.knobs[1] * 0.09f);
            std::array<float, slice> level;
            output.fill (level, job.first, job.count, [&] (double) { return decibels (job.band.knobs[2]); });
            for (size_t side = 0; side < 2; ++side)
            {
                auto* data = side == 0 ? job.left : job.right;
                tilts[side].setFrequency (900.0, job.rate);
                for (int i = 0; i < job.count; ++i)
                {
                    const auto y = job.first[(size_t) i];
                    const auto gain = std::exp2 (y * 36.0 / 6.0205999);
                    const auto x = juce::jlimit (-1000.0, 1000.0, data[i] * gain);
                    const auto step = x - before[side];
                    const auto shaped = std::abs (step) > 1.0e-4 ? (area (style, x) - area (style, before[side])) / step : shape (style, 0.5 * (x + before[side]));
                    before[side] = x;
                    const auto made = blockers[side].next ((float) (shaped * std::exp2 (y * -36.0 * 0.4 / 6.0205999)), keep);       // takes back some of the loudness
                    const auto amount = (float) juce::jmin (1.0, y * 10.0);                // all the way down leaves the sound alone
                    const auto driven = data[i] + amount * (made - data[i]);
                    const auto lows = tilts[side].low (driven);
                    data[i] = (lows * low + (driven - lows) * high) * level[(size_t) i];
                }
            }
        }

        std::array<double, 2> before {};
        std::array<Blocker, 2> blockers;
        std::array<OnePole, 2> tilts;
        Glide output;
    };

    //==========================================================================
    class CrushShaping final : public Shaping
    {
        void clear() override    { held = {}; place = 1.0; smooths = {}; }
        void run (const Job& job) override
        {
            const auto jitter = job.band.knobs[0] * 0.01, soften = job.band.knobs[1] * 0.01;
            for (int i = 0; i < job.count; ++i)
            {
                const auto y = job.first[(size_t) i], speed = job.second[(size_t) i];
                const auto full = speed > 0.999;
                const auto hz = 44100.0 * std::exp2 (-8.0 * (1.0 - speed));
                place += full ? 1.0 : juce::jmin (1.0, hz / job.rate) * (1.0 + jitter * 0.9 * random.next());
                const auto take = place >= 1.0;
                if (take)
                    place -= std::floor (place);
                if (i % 8 == 0 && soften > 0.0)
                    for (auto& side : smooths)
                        for (auto& f : side)
                            f.setFrequency (20000.0 * std::pow (juce::jlimit (0.01, 1.0, hz * 0.5 / 20000.0), soften), job.rate);

                const auto step = y > 0.999 ? 0.0f : (float) std::exp2 (1.0 - (1.0 + 15.0 * y));
                for (size_t side = 0; side < 2; ++side)
                {
                    auto* data = side == 0 ? job.left : job.right;
                    if (take)
                        held[side] = step > 0.0f ? std::round (data[i] / step) * step : data[i];
                    data[i] = held[side];
                    if (soften > 0.0)
                        for (auto& f : smooths[side])
                            data[i] = f.low (data[i]);
                }
            }
        }

        std::array<float, 2> held {};
        double place = 1.0;
        Noise random;
        std::array<std::array<OnePole, 2>, 2> smooths {};
    };

    //==========================================================================
    class NoiseShaping final : public Shaping
    {
        void clear() override    { sides = {}; presence = {}; level = {}; }
        void run (const Job& job) override
        {
            enum { white, pink, rumble, crackle };
            const auto type = job.choose (0);
            if (std::exchange (lowHz, job.band.knobs[1]) != job.band.knobs[1] || std::exchange (highHz, job.band.knobs[2]) != job.band.knobs[2])
            {
                lowCut = makeCut (true, job.band.knobs[1], 0.7071, job.rate);
                highCut = makeCut (false, job.band.knobs[2], 0.7071, job.rate);
            }
            std::array<float, slice> gain;
            level.fill (gain, job.first, job.count, [&] (double) { return decibels (job.band.knobs[3]); });
            for (int i = 0; i < job.count; ++i)
            {
                const auto y = (float) job.first[(size_t) i];
                const auto g = gain[(size_t) i] * y * y * presence.next (juce::jmax (std::abs (job.left[i]), std::abs (job.right[i])), job.rate);
                for (size_t side = 0; side < 2; ++side)
                {
                    auto& s = sides[side];
                    auto n = random.next();
                    if (type == pink)
                    {
                        s.b[0] = 0.99765f * s.b[0] + n * 0.0990460f;
                        s.b[1] = 0.96300f * s.b[1] + n * 0.2965164f;
                        s.b[2] = 0.57000f * s.b[2] + n * 1.0526913f;
                        n = (s.b[0] + s.b[1] + s.b[2] + n * 0.1848f) * 0.25f;
                    }
                    else if (type == rumble)
                        n = 3.5f * (s.b[0] = 0.995f * s.b[0] + 0.05f * n);
                    else if (type == crackle)
                    {
                        const auto pop = std::abs (n) > 1.0f - (float) (25.0 / job.rate) ? random.next() * 2.0f : 0.0f;
                        n = s.b[0] = s.b[0] * 0.75f + pop;
                    }
                    n = s.high.next (highCut, s.low.next (lowCut, n));
                    (side == 0 ? job.left : job.right)[i] += g * n;
                }
            }
        }

        struct Side { std::array<float, 3> b {}; BiquadState low, high; };
        std::array<Side, 2> sides;
        Biquad lowCut, highCut;
        float lowHz = -1.0f, highHz = -1.0f;
        Presence presence;
        Glide level;
        Noise random;
    };

    //==========================================================================
    class PitchShaping final : public Shaping
    {
        void allocate (double rate) override    { for (auto& s : shifters) s.allocate (rate); }
        void clear() override                   { for (auto& s : shifters) s.clear(); shifted = 0.0f; ratios = {}; }
        void run (const Job& job) override
        {
            const auto window = (float) (job.band.knobs[0] * 0.001 * job.rate);
            const auto step = (float) (1.0 / (0.004 * job.rate));
            std::array<float, slice> ratio;
            ratios.fill (ratio, job.first, job.count, [] (double y) { return (float) std::exp2 ((y - 0.5) * 4.0); });
            for (int i = 0; i < job.count; ++i)
            {
                // In the middle there's nothing to shift, and leaving the sound alone is better than two copies of it
                const auto moving = std::abs (job.first[(size_t) i] - 0.5) > 0.002;
                shifted = juce::jlimit (0.0f, 1.0f, moving ? shifted + step : shifted - step);
                for (size_t side = 0; side < 2; ++side)
                {
                    auto& x = (side == 0 ? job.left : job.right)[i];
                    const auto made = shifters[side].next (x, ratio[(size_t) i], window);
                    x += shifted * (made - x);
                }
            }
        }

        std::array<Shifter, 2> shifters;
        Glide ratios;
        float shifted = 0.0f;
    };

    //==========================================================================
    class SwirlShaping final : public Shaping
    {
        static constexpr size_t numStages = 6;

        void allocate (double rate) override    { for (auto& line : lines) line.allocate (0.05 * rate); }
        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            passes = {};
            last = {};
            centres = {};
        }

        void run (const Job& job) override
        {
            const auto flanger = job.choose (0) == 0;
            const auto sign = job.choose (1) == 0 ? 1.0f : -1.0f;
            for (size_t side = 0; side < 2; ++side)
            {
                const auto apart = job.band.knobs[2] / 24.0 * (side == 0 ? 1.0 : -1.0);
                const auto centre = [=] (double y) { return juce::jlimit (30.0, 12000.0, 50.0 * std::exp2 (7.3 * y + apart)); };
                std::array<float, slice> amount;
                centres[side].fill (amount, job.first, job.count, [&] (double y)
                {
                    if (flanger)
                        return (float) juce::jmax (2.0, job.rate / centre (y));
                    const auto t = std::tan (pi * juce::jmin (centre (y), job.rate * 0.45) / job.rate);
                    return (float) ((t - 1.0) / (t + 1.0));
                });
                if (std::exchange (wasFlanger[side], flanger) != flanger)
                {
                    centres[side].fresh = true;            // it means something else now
                    continue;
                }

                auto* data = side == 0 ? job.left : job.right;
                for (int i = 0; i < job.count; ++i)
                {
                    const auto back = 0.95f * (float) job.second[(size_t) i];
                    float swept;
                    if (flanger)
                    {
                        swept = lines[side].at (amount[(size_t) i]);
                        lines[side].write (data[i] + sign * back * swept);
                    }
                    else
                    {
                        swept = data[i] + sign * back * last[side];
                        for (auto& z : passes[side])
                        {
                            const auto out = amount[(size_t) i] * swept + z;
                            z = swept - amount[(size_t) i] * out;
                            swept = out;
                        }
                        last[side] = swept;
                    }
                    data[i] = 0.6f * (data[i] + sign * swept);
                }
            }
        }

        std::array<SmoothLine, 2> lines;
        std::array<std::array<float, numStages>, 2> passes {};
        std::array<float, 2> last {};
        std::array<bool, 2> wasFlanger { true, true };
        std::array<Glide, 2> centres;
    };

    //==========================================================================
    class ReverbShaping final : public Shaping
    {
        void allocate (double rate) override    { tank.allocate (rate); }
        void clear() override                   { tank.clear(); shades = {}; }
        void run (const Job& job) override
        {
            enum { length, size, delay, low, high, width };
            const auto& k = job.band.knobs;
            if (k != set)
            {
                set = k;
                tank.update (k[length], k[size], k[delay], k[low], 20000.0f, k[width]);
                for (auto& f : tank.dampers)
                    f.setFrequency (juce::jmin (20000.0f, k[high] * 1.5f), job.rate);
            }
            Sound wet;
            for (int i = 0; i < job.count; ++i)
            {
                const auto send = (float) job.first[(size_t) i];
                wet[0][(size_t) i] = job.left[i] * send;
                wet[1][(size_t) i] = job.right[i] * send;
            }
            tank.run (wet[0].data(), wet[1].data(), job.count);
            for (size_t side = 0; side < 2; ++side)
            {
                shades[side].setFrequency (k[high], job.rate);
                for (int i = 0; i < job.count; ++i)
                    (side == 0 ? job.left : job.right)[i] += 2.0f * (float) job.second[(size_t) i] * shades[side].low (wet[side][(size_t) i]);
            }
        }

        Tank tank;
        std::array<OnePole, 2> shades;
        std::array<float, maxShaperKnobs> set {};
    };

    //==========================================================================
    class PanShaping final : public Shaping
    {
        void clear() override {}
        void run (const Job& job) override
        {
            const auto keeps = job.choose (0) == 1;
            for (int i = 0; i < job.count; ++i)
            {
                const auto p = (float) (job.first[(size_t) i] * 2.0 - 1.0), far = std::abs (p);
                auto &near = p > 0.0f ? job.left[i] : job.right[i], &other = p > 0.0f ? job.right[i] : job.left[i];
                const auto angle = far * (float) (pi * 0.5);
                if (keeps)
                    near = near * (1.0f - 0.29289322f * far) + other * 0.70710678f * std::sin (angle);
                other *= std::cos (angle);
            }
        }
    };

    class WidthShaping final : public Shaping
    {
        void clear() override    { level = {}; }
        void run (const Job& job) override
        {
            std::array<float, slice> gain;
            level.fill (gain, job.first, job.count, [&] (double) { return decibels (job.band.knobs[0]); });
            for (int i = 0; i < job.count; ++i)
            {
                const auto middle = 0.5f * (job.left[i] + job.right[i]), side = (float) job.first[(size_t) i] * (job.left[i] - job.right[i]);
                job.left[i] = gain[(size_t) i] * (middle + side);
                job.right[i] = gain[(size_t) i] * (middle - side);
            }
        }
        Glide level;
    };

    std::unique_ptr<Shaping> makeShaping (ShaperKind kind)
    {
        switch (kind)
        {
            case ShaperKind::volume:  return std::make_unique<VolumeShaping>();
            case ShaperKind::time:    return std::make_unique<TimeShaping>();
            case ShaperKind::filter:  return std::make_unique<FilterShaping>();
            case ShaperKind::drive:   return std::make_unique<DriveShaping>();
            case ShaperKind::crush:   return std::make_unique<CrushShaping>();
            case ShaperKind::noise:   return std::make_unique<NoiseShaping>();
            case ShaperKind::pitch:   return std::make_unique<PitchShaping>();
            case ShaperKind::swirl:   return std::make_unique<SwirlShaping>();
            case ShaperKind::reverb:  return std::make_unique<ReverbShaping>();
            case ShaperKind::pan:     return std::make_unique<PanShaping>();
            default:                  return std::make_unique<WidthShaping>();
        }
    }

    //==========================================================================
    // Cuts sound into bands that add back up to it, evenly at every frequency
    struct Splitter
    {
        void set (const ShaperUnit& unit, double rate)
        {
            hasLow = unit.hasLow();
            hasHigh = unit.hasHigh();
            if (std::exchange (lowHz, unit.lowSplit) != unit.lowSplit)
                for (int i = 0; i < 2; ++i)
                    lowCuts[(size_t) i] = makeCut (i == 1, unit.lowSplit, 0.70710678, rate);
            if (std::exchange (highHz, unit.highSplit) != unit.highSplit)
            {
                for (int i = 0; i < 2; ++i)
                    highCuts[(size_t) i] = makeCut (i == 1, unit.highSplit, 0.70710678, rate);
                turn = makeAllpass (unit.highSplit, 0.70710678, rate);
            }
        }

        void clear()    { states = {}; }

        void run (const float* left, const float* right, std::array<Sound, 3>& bands, int count)
        {
            for (size_t side = 0; side < 2; ++side)
            {
                const auto* in = side == 0 ? left : right;
                auto& s = states[side];
                for (int i = 0; i < count; ++i)
                {
                    const auto n = (size_t) i;
                    auto rest = in[i];
                    if (hasLow)
                    {
                        const auto low = s[1].next (lowCuts[0], s[0].next (lowCuts[0], in[i]));
                        rest = s[3].next (lowCuts[1], s[2].next (lowCuts[1], in[i]));
                        bands[ShaperUnit::low][side][n] = hasHigh ? s[8].next (turn, low) : low;       // turned as much as the other two are
                    }
                    if (hasHigh)
                    {
                        bands[ShaperUnit::high][side][n] = s[7].next (highCuts[1], s[6].next (highCuts[1], rest));
                        rest = s[5].next (highCuts[0], s[4].next (highCuts[0], rest));
                    }
                    bands[ShaperUnit::middle][side][n] = rest;
                }
            }
        }

        bool hasLow = false, hasHigh = false;
        float lowHz = -1.0f, highHz = -1.0f;
        std::array<Biquad, 2> lowCuts, highCuts;           // what's under it, then what's over it
        Biquad turn;
        std::array<std::array<BiquadState, 9>, 2> states {};
    };

    // One running shaper
    struct Unit
    {
        explicit Unit (ShaperKind k) : kind (k)
        {
            for (auto& s : shapings)
                s = makeShaping (kind);
        }

        void allocate (double sampleRate)
        {
            rate = sampleRate;
            for (auto& s : shapings)
                s->allocate (rate);
            splitter = {};
            timeSplitters = {};
            if (kind == ShaperKind::time)
            {
                history.allocate (rate);
                for (auto& s : shapings)
                    static_cast<TimeShaping&> (*s).history = &history;
            }
            clear();
        }

        void clear()
        {
            for (auto& s : shapings)
                s->clear();
            splitter.clear();
            for (auto& s : timeSplitters)
                s.clear();
            history.valid = 0;
            follows = {};
            fresh = true;
            quick = slow = 0.0f;
            sinceHit = 1 << 30;
            bin = -1;
        }

        // Where along its turn it is, for each sample
        void findPlaces (Heights& places, const ShaperUnit& unit, const float* left, const float* right, int count, double songBeat, double perSample, const int* kicks, int numKicks)
        {
            const auto beats = unit.getBeats();
            if (songBeat >= 0.0)
                free = songBeat;
            const auto quickKeep = decay (0.0008, rate), slowKeep = decay (0.06, rate);
            const auto rest = (int) (0.07 * rate);
            for (int i = 0; i < count; ++i)
            {
                auto restart = false;
                if (unit.restart == ShaperUnit::onHits)
                {
                    const auto now = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                    quick = juce::jmax (now, quick * quickKeep);
                    restart = sinceHit > rest && quick > 0.004f && quick > 2.2f * slow;
                    slow = quick + slowKeep * (slow - quick);
                    sinceHit = restart ? 0 : juce::jmin (sinceHit + 1, 1 << 30);
                }
                else if (unit.restart == ShaperUnit::onKick)
                    restart = std::any_of (kicks, kicks + numKicks, [i] (int k) { return k == i; });

                if (restart)
                    since = 0.0;
                auto turns = free / beats;
                if (unit.restart != ShaperUnit::withSong && (since >= 0.0 || unit.once))
                    turns = since >= 0.0 ? since / beats : 1.0;        // rests at the end until the first one
                places[(size_t) i] = unit.once ? juce::jmin (1.0, turns) : wrap (turns + 1.0e-9);       // so rounding never plays the end again
                free += perSample;
                if (since >= 0.0)
                    since += perSample;
            }
        }

        void rest (int count, double perSample, bool kicked, int after)
        {
            free += count * perSample;
            if (kicked)
                since = after * perSample;
            else if (since >= 0.0)
                since += count * perSample;
        }

        void run (float* left, float* right, int count, const ShaperUnit& unit, double songBeat, double tempo, const int* kicks, int numKicks, ShaperScope::Unit& scope)
        {
            const auto perSample = tempo / 60.0 / rate;
            Heights places;
            findPlaces (places, unit, left, right, count, songBeat, perSample, kicks, numKicks);
            if (kind == ShaperKind::time)
                history.push (left, right, count);
            show (scope, scope.in, places, left, right, count, true);

            const auto target = unit.on ? 1.0f : 0.0f;
            if (fresh)
                presence.value = target;
            const auto step = (float) (count / (0.01 * rate));
            const auto next = presence.value + juce::jlimit (-step, step, target - presence.value);
            if (presence.value == 0.0f && next == 0.0f)
            {
                show (scope, scope.out, places, left, right, count, false);
                fresh = false;
                return;
            }

            splitter.set (unit, rate);
            const auto split = splitter.hasLow || splitter.hasHigh;
            std::array<Sound, 3> bands;
            if (split)
                splitter.run (left, right, bands, count);
            else
                for (int i = 0; i < count; ++i)
                {
                    bands[ShaperUnit::middle][0][(size_t) i] = left[i];
                    bands[ShaperUnit::middle][1][(size_t) i] = right[i];
                }

            Sound sum {};
            const auto solo = unit.solo >= 0 && unit.has (unit.solo) && split ? unit.solo : -1;
            for (int b = 0; b < 3; ++b)
                if (unit.has (b))
                {
                    const auto n = (size_t) b;
                    auto& sound = bands[n];
                    const auto dry = sound;
                    std::array<Heights, 2> at;
                    findHeights (at, n, unit, places, sound, count);
                    for (size_t w = 0; w < 2; ++w)
                        scope.heights[n * 2 + w].store ((float) at[w][(size_t) count - 1], std::memory_order_relaxed);

                    if (kind == ShaperKind::time && split)
                    {
                        // Goes back through all of the sound, then keeps its own band
                        Sound whole;
                        shapings[n]->run ({ whole[0].data(), whole[1].data(), at[0], at[1], unit.bands[n], count, rate, unit.getBeats() / perSample, 1.0 / perSample });
                        std::array<Sound, 3> parts;
                        timeSplitters[n].set (unit, rate);
                        timeSplitters[n].run (whole[0].data(), whole[1].data(), parts, count);
                        sound = parts[n];
                    }
                    else
                        shapings[n]->run ({ sound[0].data(), sound[1].data(), at[0], at[1], unit.bands[n], count, rate, unit.getBeats() / perSample, 1.0 / perSample });

                    auto& mix = mixes[n];
                    const auto amount = unit.bands[n].mix * 0.01f;
                    if (fresh)
                        mix.value = amount;
                    const auto from = mix.value;
                    for (size_t side = 0; side < 2; ++side)
                    {
                        mix.value = from;
                        mix.aim (from + juce::jlimit (-step, step, amount - from), count);
                        for (size_t i = 0; i < (size_t) count; ++i)
                        {
                            const auto m = mix.next();
                            if (solo < 0 || solo == b)
                                sum[side][i] += m >= 1.0f ? sound[side][i] : dry[side][i] + m * (sound[side][i] - dry[side][i]);
                        }
                    }
                    if (std::abs (mix.value - amount) < 1.0e-4f)
                        mix.value = amount;
                }

            const auto was = presence.value;
            for (size_t side = 0; side < 2; ++side)
            {
                auto* data = side == 0 ? left : right;
                presence.value = was;
                presence.aim (next, count);
                for (int i = 0; i < count; ++i)
                {
                    const auto p = presence.next();
                    data[i] = was == 1.0f && next == 1.0f ? sum[side][(size_t) i] : data[i] + p * (sum[side][(size_t) i] - data[i]);
                }
            }
            presence.value = next;
            fresh = false;
            show (scope, scope.out, places, left, right, count, false);
        }

        void findHeights (std::array<Heights, 2>& at, size_t b, const ShaperUnit& unit, const Heights& places, const Sound& sound, int count)
        {
            const auto& band = unit.bands[b];
            const auto isTime = kind == ShaperKind::time;
            const auto lanes = ShaperInfo::get (kind).lanes.size();
            const auto smooth = unit.smooth * 0.01;
            const auto keep = isTime && smooth == 0.0 ? 0.0 : std::exp (-1.0 / ((0.0004 + 0.12 * smooth * smooth) * rate));      // never quite instant, so corners don't click
            for (size_t w = 0; w < 2; ++w)
            {
                if (w >= lanes)
                {
                    at[w].fill (0.0);
                    continue;
                }
                size_t near = 0;
                auto now = heights[b][w];
                for (size_t i = 0; i < (size_t) count; ++i)
                {
                    const auto wanted = band.waves[w].at (places[i], near);
                    now = fresh ? wanted : wanted + keep * (now - wanted);
                    if (i == 0 && fresh)
                        now = wanted;
                    at[w][i] = now;
                }
                heights[b][w] = now;
            }

            if (isTime || (band.follow == 0.0f && follows[b] == 0.0f))
                return;
            auto loudest = 0.0f;
            for (const auto& side : sound)
                for (size_t i = 0; i < (size_t) count; ++i)
                    loudest = juce::jmax (loudest, std::abs (side[i]));
            const auto over = 20.0f * std::log10 (juce::jmax (1.0e-6f, loudest)) - band.threshold;
            const auto wanted = band.follow == 0.0f ? 0.0f : juce::jlimit (0.0f, 1.0f, over / juce::jmax (6.0f, -band.threshold));
            const auto time = (wanted > follows[b] ? band.attack : band.release) * 0.001;
            Ramp push { follows[b] };
            auto end = wanted + (float) std::exp (-count / (time * rate)) * (follows[b] - wanted);
            if (std::abs (end) < 1.0e-6f)
                end = 0.0f;
            push.aim (end, count);
            for (size_t i = 0; i < (size_t) count; ++i)
                at[0][i] = juce::jlimit (0.0, 1.0, at[0][i] + (double) push.next() * band.follow * 0.01);
            follows[b] = end;
        }

        // The loudest moment in each part of a turn, for the picture
        void show (ShaperScope::Unit& scope, std::array<std::atomic<float>, ShaperScope::size>& row, const Heights& places, const float* left, const float* right, int count, bool first)
        {
            auto now = first ? bin : lastBin;
            if (first)
                lastBin = bin;
            for (int i = 0; i < count; ++i)
            {
                const auto b = juce::jmin (ShaperScope::size - 1, (int) (places[(size_t) i] * ShaperScope::size));
                const auto level = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                auto& spot = row[(size_t) b];
                if (b != now || level > spot.load (std::memory_order_relaxed))
                    spot.store (level, std::memory_order_relaxed);
                now = b;
            }
            if (first)
                bin = now;
            scope.place.store ((float) places[(size_t) count - 1], std::memory_order_relaxed);
        }

        const ShaperKind kind;
        double rate = 48000.0, free = 0.0, since = -1.0;  // in beats
        bool fresh = true;
        std::array<std::unique_ptr<Shaping>, 3> shapings;
        Splitter splitter;
        std::array<Splitter, 3> timeSplitters;
        History history;
        std::array<std::array<double, 2>, 3> heights {};
        std::array<float, 3> follows {};
        std::array<Ramp, 3> mixes {};
        Ramp presence;
        float quick = 0.0f, slow = 0.0f;
        int sinceHit = 1 << 30, bin = -1, lastBin = -1;
    };

    //==========================================================================
    class ShaperEffect final : public Effect
    {
    public:
        ShaperEffect() : Effect (EffectType::shaper) {}

        void makeRoom (const ShaperSettings& settings) override
        {
            for (const auto& u : settings.units)
                if (const auto k = (size_t) u.kind; owned[k] == nullptr)
                {
                    owned[k] = std::make_unique<Unit> (u.kind);
                    owned[k]->allocate (rate);
                    running[k].store (owned[k].get(), std::memory_order_release);
                }
        }

        void hitKick (int samplesFromNow) override
        {
            if (numKicks < kicks.size())
                kicks[numKicks++] = samplesFromNow;
        }

        const ShaperScope* getScope() const override    { return &scope; }

    private:
        void allocate() override
        {
            for (auto& u : owned)
                if (u != nullptr)
                    u->allocate (rate);
        }

        void clear() override
        {
            for (auto& u : running)
                if (auto* unit = u.load (std::memory_order_acquire))
                    unit->clear();
            layout = 0;
            last = {};
            fading = 0;
        }

        void rest (int count, double beatsPerSample) override
        {
            auto kicked = -1;
            takeKicks (count, [&] (int at) { kicked = at; });
            for (auto& u : running)
                if (auto* unit = u.load (std::memory_order_acquire))
                    unit->rest (count, beatsPerSample, kicked >= 0, count - kicked);
            for (auto& unit : scope.units)
                unit.place.store (-1.0f, std::memory_order_relaxed);       // nothing to point at until there's sound again
        }

        template <typename Function>
        void takeKicks (int count, Function&& take)
        {
            size_t kept = 0;
            for (size_t i = 0; i < numKicks; ++i)
                if (kicks[i] < count)
                    take (juce::jmax (0, kicks[i]));
                else
                    kicks[kept++] = kicks[i] - count;
            numKicks = kept;
        }

        void run (float* left, float* right, int count) override
        {
            std::array<int, 8> now;
            int many = 0;
            takeKicks (count, [&] (int at) { if (many < (int) now.size()) now[(size_t) many++] = at; });

            tailSeconds = 1.0;
            std::uint64_t next = 0xcbf29ce484222325;                       // changes when a shaper is added, moved or split
            if (shaper != nullptr)
                for (const auto& u : shaper->units)
                {
                    auto* unit = running[(size_t) u.kind].load (std::memory_order_acquire);
                    if (unit == nullptr)
                        continue;
                    if ((used & (1u << (int) u.kind)) == 0)
                        unit->clear();                                     // it has been away, and what it remembers is old
                    unit->run (left, right, count, u, songBeat, tempo, now.data(), many, scope.units[(size_t) u.kind]);
                    next = (next ^ (std::uint64_t) ((int) u.kind * 4 + (u.hasLow() ? 1 : 0) + (u.hasHigh() ? 2 : 0) + 1)) * 0x100000001b3;
                    if (u.kind == ShaperKind::time)
                        for (const auto& b : u.bands)
                            tailSeconds = juce::jmax (tailSeconds, 0.1 + 2.0 * TimeShaping::getReach (b, u.getBeats() * 60.0 / tempo * rate, 60.0 / tempo * rate, rate) / rate);
                }
            used = 0;
            if (shaper != nullptr)
                for (const auto& u : shaper->units)
                    used |= 1u << (int) u.kind;

            // Filters that have just started need a moment to settle, so it moves over from the last thing heard in a few milliseconds
            const auto length = (int) (0.005 * rate);
            if (const auto was = std::exchange (layout, next); was != next && was != 0)
            {
                from = last;
                fading = length;
            }
            for (int i = 0; i < count && fading > 0; ++i, --fading)
            {
                const auto w = 1.0f - (float) fading / (float) length, amount = w * w * (3.0f - 2.0f * w);
                left[i] = from[0] + amount * (left[i] - from[0]);
                right[i] = from[1] + amount * (right[i] - from[1]);
            }
            last = { left[count - 1], right[count - 1] };
        }

        std::array<std::unique_ptr<Unit>, numShaperKinds> owned;            // message thread. Made when first needed, and kept.
        std::array<std::atomic<Unit*>, numShaperKinds> running {};
        ShaperScope scope;
        std::array<int, 64> kicks {};
        size_t numKicks = 0;
        std::uint64_t layout = 0;
        std::uint32_t used = 0;
        std::array<float, 2> last {}, from {};
        int fading = 0;
    };
}

std::shared_ptr<Effect> parts::makeShaper()    { return std::make_shared<ShaperEffect>(); }

} // namespace deadbeat
