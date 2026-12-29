#include "EffectParts.h"

// Tone and dynamics.
namespace deadbeat::parts
{

namespace
{
    // Runs a row of filters over both sides
    template <size_t n>
    struct FilterRow
    {
        std::array<Biquad, n> filters;
        std::array<std::array<BiquadState, n>, 2> state {};

        void run (float* left, float* right, int count)
        {
            for (size_t side = 0; side < 2; ++side)
                for (size_t f = 0; f < n; ++f)
                {
                    auto* data = side == 0 ? left : right;
                    const auto c = filters[f];
                    auto s = state[side][f];
                    for (int i = 0; i < count; ++i)
                        data[i] = s.next (c, data[i]);
                    state[side][f] = s;
                }
        }
    };

    class ThreeBand final : public Effect
    {
    public:
        ThreeBand() : Effect (EffectType::threeBand) {}

    private:
        void clear() override    { row.state = {}; }
        void run (float* l, float* r, int count) override    { row.run (l, r, count); }

        void update() override
        {
            const auto low = values[3], high = values[4];
            row.filters = { makeShelf (true, low, values[0], rate), makeBell (std::sqrt (low * high), values[1], 0.45, rate), makeShelf (false, high, values[2], rate) };
        }

        FilterRow<3> row;
    };

    class Tilt final : public Effect
    {
    public:
        Tilt() : Effect (EffectType::tilt) {}

    private:
        void clear() override    { row.state = {}; }
        void run (float* l, float* r, int count) override    { row.run (l, r, count); }

        void update() override
        {
            // One shelf over the whole range, then the level is put back so the centre stays still
            row.filters = { makeShelf (false, values[1], values[0], rate) };
            const auto level = std::pow (10.0, values[0] / -40.0);
            for (auto* b : { &row.filters[0].b0, &row.filters[0].b1, &row.filters[0].b2 })
                *b *= level;
        }

        FilterRow<1> row;
    };

    //==========================================================================
    class Filter final : public Effect
    {
    public:
        Filter() : Effect (EffectType::filter) {}

    private:
        enum { type, cutoff, reso, drive, wobble, speed };

        void clear() override    { state = {}; g = 0.0f; phase = 0.0; }

        void run (float* left, float* right, int count) override
        {
            const auto beats = syncBeats[(size_t) juce::roundToInt (values[speed])];
            phase = songBeat >= 0.0 ? wrap (songBeat / beats) : wrap (phase + count * tempo / 60.0 / rate / beats);

            // The wobble pulls the cutoff down, by up to five octaves
            const auto down = values[wobble] * 0.05 * (0.5 + 0.5 * std::cos (2.0 * pi * phase));
            const auto hz = juce::jlimit (16.0, rate * 0.45, values[cutoff] * std::exp2 (-down));
            const auto target = (float) std::tan (pi * hz / rate);
            Ramp ramp { g == 0.0f ? target : g };
            ramp.aim (target, count);

            const auto k = 2.0f * std::pow (0.02f, values[reso] * 0.01f);
            const auto boost = decibels (values[drive]);
            const auto mode = juce::roundToInt (values[type]);
            for (int i = 0; i < count; ++i)
            {
                const auto now = ramp.next();
                const auto a1 = 1.0f / (1.0f + now * (now + k)), a2 = now * a1, a3 = now * a2;
                for (size_t side = 0; side < 2; ++side)
                {
                    auto& data = (side == 0 ? left : right)[i];
                    auto& [z1, z2] = state[side];
                    const auto in = values[drive] > 0.0f ? std::tanh (boost * data) / std::sqrt (boost) : data;
                    const auto v3 = in - z2, band = a1 * z1 + a2 * v3, low = z2 + a2 * z1 + a3 * v3;
                    z1 = softly (2.0f * band - z1);
                    z2 = 2.0f * low - z2;
                    data = mode == 0 ? low : mode == 1 ? in - k * band - low : mode == 2 ? k * band : in - k * band;
                }
            }
            g = ramp.value;
        }

        // Keeps a loud, resonant peak from running away
        static float softly (float x)    { return std::abs (x) < 2.0f ? x : std::copysign (2.0f + 2.0f * std::tanh ((std::abs (x) - 2.0f) * 0.5f), x); }

        std::array<std::pair<float, float>, 2> state {};
        float g = 0.0f;
        double phase = 0.0;
    };

    //==========================================================================
    class Exciter final : public Effect
    {
    public:
        Exciter() : Effect (EffectType::exciter) {}

    private:
        void allocate() override
        {
            oversampling.initProcessing ((size_t) sliceSize);
            latency = juce::roundToInt (oversampling.getLatencyInSamples());
            ahead.allocate (latency);
            ahead.setDelay (latency);
        }

        void clear() override
        {
            oversampling.reset();
            ahead.clear();
            before.state = after.state = {};
        }

        void update() override
        {
            before.filters = after.filters = { makeCut (true, values[0], 0.7071, rate) };
        }

        void run (float* left, float* right, int count) override
        {
            float l[sliceSize], r[sliceSize];
            std::copy_n (left, count, l);
            std::copy_n (right, count, r);
            before.run (l, r, count);

            float* sides[] { l, r };
            juce::dsp::AudioBlock<float> block (sides, 2, (size_t) count);
            auto up = oversampling.processSamplesUp (block);
            const auto gain = decibels (values[1]), back = 1.0f / std::sqrt (gain);
            for (size_t side = 0; side < 2; ++side)
                for (size_t i = 0; i < up.getNumSamples(); ++i)
                {
                    // Leaning to one side makes the even harmonics that sound like air
                    auto& x = up.getChannelPointer (side)[i];
                    x = back * (std::tanh (gain * x + 0.3f) - 0.2913126f);
                }
            oversampling.processSamplesDown (block);
            after.run (l, r, count);

            ahead.process (left, right, count);
            const auto amount = values[2] * 0.02f;
            for (int i = 0; i < count; ++i)
            {
                left[i] += amount * l[i];
                right[i] += amount * r[i];
            }
        }

        juce::dsp::Oversampling<float> oversampling { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true };
        StereoDelayLine ahead;
        FilterRow<1> before, after;
    };

    //==========================================================================
    // Splits the sound in three, then pulls each part towards one level from above and below.
    class Multiband final : public Effect
    {
    public:
        Multiband() : Effect (EffectType::multiband) {}

    private:
        enum { down, up, time, low, mid, high, lowSplit, highSplit };

        void clear() override
        {
            state = {};
            levels = {};
        }

        void update() override
        {
            const auto a = (double) values[lowSplit], b = (double) values[highSplit];
            cuts = { makeCut (false, a, 0.7071, rate), makeCut (true, a, 0.7071, rate), makeCut (false, b, 0.7071, rate), makeCut (true, b, 0.7071, rate) };
            around = makeAllpass (b, 0.7071, rate);
            const auto slow = values[time] * 0.01;
            constexpr double attacks[] { 0.03, 0.015, 0.006 }, releases[] { 0.18, 0.12, 0.08 };
            for (size_t i = 0; i < 3; ++i)
            {
                attack[i] = decay (attacks[i] * slow, rate);
                release[i] = decay (releases[i] * slow, rate);
            }
        }

        void run (float* left, float* right, int count) override
        {
            // Finds how loud each part is, and works out its gain once per slice
            std::array<std::array<std::array<float, sliceSize>, 2>, 3> bands;
            for (size_t side = 0; side < 2; ++side)
            {
                const auto* in = side == 0 ? left : right;
                auto& s = state[side];
                for (size_t i = 0; i < (size_t) count; ++i)
                {
                    const auto bottom = s[1].next (cuts[0], s[0].next (cuts[0], in[i]));
                    const auto rest = s[3].next (cuts[1], s[2].next (cuts[1], in[i]));
                    bands[0][side][i] = s[8].next (around, bottom);         // turns it the way the second split turns the rest
                    bands[1][side][i] = s[5].next (cuts[2], s[4].next (cuts[2], rest));
                    bands[2][side][i] = s[7].next (cuts[3], s[6].next (cuts[3], rest));
                }
            }

            std::fill_n (left, count, 0.0f);
            std::fill_n (right, count, 0.0f);
            for (size_t b = 0; b < 3; ++b)
            {
                auto& level = levels[b];
                for (size_t i = 0; i < (size_t) count; ++i)
                {
                    const auto now = juce::jmax (std::abs (bands[b][0][i]), std::abs (bands[b][1][i]));
                    level.loudness = now + (now > level.loudness ? attack[b] : release[b]) * (level.loudness - now);
                }

                constexpr float upper[] { -20.0f, -24.0f, -28.0f };
                const auto db = 20.0f * std::log10 (juce::jmax (1.0e-6f, level.loudness));
                const auto over = juce::jmax (0.0f, db - upper[b]), under = juce::jmax (0.0f, upper[b] - 12.0f - db);
                const auto quiet = juce::jlimit (0.0f, 1.0f, (db + 78.0f) / 18.0f);   // leaves hiss and silence alone
                const auto change = -0.85f * over * values[down] * 0.01f + juce::jmin (24.0f, 0.7f * under) * quiet * values[up] * 0.01f;

                Ramp gain { level.gain };
                gain.aim (decibels (change + values[low + b]), count);
                for (size_t i = 0; i < (size_t) count; ++i)
                {
                    const auto g = gain.next();
                    left[i] += g * bands[b][0][i];
                    right[i] += g * bands[b][1][i];
                }
                level.gain = gain.value;
                if (b == 1)
                    reduction.push (juce::jmax (0.0f, -change));
            }
        }

        struct Level { float loudness = 0.0f, gain = 1.0f; };
        std::array<Biquad, 4> cuts;
        Biquad around;
        std::array<std::array<BiquadState, 9>, 2> state {};
        std::array<Level, 3> levels;
        std::array<float, 3> attack {}, release {};
    };

    //==========================================================================
    // Over the top: three bands, each pushed down from above and up from below, hard. Every number here was measured from Xfer's OTT.
    class Ott final : public Effect
    {
    public:
        Ott() : Effect (EffectType::ott) {}

    private:
        enum { depth, time, inGain, outGain, up, down, clean, gains, thresholds = gains + 3, ups = thresholds + 3, downs = ups + 3 };
        static constexpr int ahead = 2;                      // the loudness is known this many samples early

        void allocate() override    { latency = ahead; }

        void clear() override
        {
            state = {};
            levels = {};
            starting = true;
        }

        void update() override
        {
            // Clean splits a little higher at higher sample rates
            const auto shift = values[clean] > 0.5f ? rate / 44100.0 : 1.0;
            const auto a = 88.3 * shift, b = 2500.0 * shift;
            cuts = { makeCut (false, a, 0.70710678, rate), makeCut (true, a, 0.70710678, rate), makeCut (false, b, 0.70710678, rate), makeCut (true, b, 0.70710678, rate) };

            const auto amount = values[depth] * 0.01f, span = juce::jmax (0.01f, values[time] * 0.01f);
            average = 1.0f - decay (0.010, rate);
            attack = span / (span + 0.01f);
            constexpr float boosts[] { 10.3f, 5.7f, 10.3f }, falls[] { 134.1f, 134.1f, 286.5f }, lows[] { -40.8f, -41.8f, -40.8f }, highs[] { -33.8f, -30.2f, -35.5f }, slopes[] { 0.9992f, 0.99f, 0.99f };
            for (size_t i = 0; i < 3; ++i)
            {
                auto& s = shapes[i];
                const auto move = 0.24f * (values[thresholds + i] - 100.0f) - 3.0103f;
                s.low = lows[i] + move;
                s.high = highs[i] + move;
                s.raise = values[ups + i] > 0.5f ? 0.75f * values[up] * 0.01f * amount : 0.0f;
                s.lower = values[downs + i] > 0.5f ? slopes[i] * juce::jmin (1.0f, values[down] * 0.01f) * amount : 0.0f;
                s.gain = (1.0f + (decibels (boosts[i]) - 1.0f) * amount) * (values[gains + i] <= -59.9f ? 0.0f : decibels (values[gains + i]));
                s.fall = decibels (-falls[i] / 48000.0f / span);         // the same for every sample, whatever the rate
            }
            wantedIn = decibels (values[inGain]) * (1.0f + (decibels (3.64f) - 1.0f) * amount);
            wantedOut = decibels (values[outGain]);
        }

        void run (float* left, float* right, int count) override
        {
            if (std::exchange (starting, false))
            {
                in.value = wantedIn;
                for (size_t b = 0; b < 3; ++b)
                    levels[b].gain = shapes[b].gain * wantedOut;
            }
            in.aim (wantedIn, count);

            std::array<std::array<std::array<float, sliceSize + ahead>, 2>, 3> bands;
            std::array<float, sliceSize> push;
            for (int i = 0; i < count; ++i)
                push[(size_t) i] = in.next();
            for (size_t side = 0; side < 2; ++side)
            {
                const auto* x = side == 0 ? left : right;
                auto& s = state[side];
                for (size_t b = 0; b < 3; ++b)
                    std::copy_n (s.late[b].begin(), ahead, bands[b][side].begin());
                for (size_t i = 0; i < (size_t) count; ++i)
                {
                    const auto v = x[i] * push[i];
                    const auto rest = s.f[3].next (cuts[1], s.f[2].next (cuts[1], v));
                    bands[0][side][i + ahead] = s.f[1].next (cuts[0], s.f[0].next (cuts[0], v));
                    bands[1][side][i + ahead] = s.f[5].next (cuts[2], s.f[4].next (cuts[2], rest));
                    bands[2][side][i + ahead] = s.f[7].next (cuts[3], s.f[6].next (cuts[3], rest));
                }
                for (size_t b = 0; b < 3; ++b)
                    std::copy_n (bands[b][side].begin() + count, ahead, s.late[b].begin());
            }

            std::fill_n (left, count, 0.0f);
            std::fill_n (right, count, 0.0f);
            auto most = 0.0f;
            for (size_t b = 0; b < 3; ++b)
            {
                const auto& s = shapes[b];
                auto& now = levels[b];
                Ramp gain { now.gain };
                gain.aim (s.gain * wantedOut, count);
                auto change = 0.0f;
                for (size_t i = 0; i < (size_t) count; ++i)
                {
                    const auto l = bands[b][0][i + ahead], r = bands[b][1][i + ahead];
                    now.power += average * (0.5f * (l * l + r * r) - now.power);
                    const auto loud = std::sqrt (now.power);
                    now.level = loud > now.level ? now.level + attack * (loud - now.level) : now.level * s.fall;

                    const auto db = 8.6858896f * std::log (now.level + 1.0e-12f);
                    change = juce::jlimit (-40.0f, 36.0f, s.raise * juce::jmax (0.0f, s.low - db) - s.lower * juce::jmax (0.0f, db - s.high));
                    const auto g = gain.next() * std::exp (0.11512925f * change);
                    left[i] += g * bands[b][0][i];
                    right[i] += g * bands[b][1][i];
                }
                now.gain = gain.value;
                most = juce::jmax (most, -change);
            }
            reduction.push (most);
        }

        struct Side { std::array<BiquadState, 8> f {}; std::array<std::array<float, ahead>, 3> late {}; };
        struct Shape { float low = 0.0f, high = 0.0f, raise = 0.0f, lower = 0.0f, gain = 1.0f, fall = 1.0f; };
        struct Level { float power = 0.0f, level = 0.0f, gain = 1.0f; };
        std::array<Biquad, 4> cuts;
        std::array<Side, 2> state {};
        std::array<Shape, 3> shapes;
        std::array<Level, 3> levels;
        Ramp in { 1.0f };
        float average = 0.0f, attack = 1.0f, wantedIn = 1.0f, wantedOut = 1.0f;
        bool starting = true;
    };

    //==========================================================================
    class Gate final : public Effect
    {
    public:
        Gate() : Effect (EffectType::gate) {}

    private:
        enum { threshold, attack, hold, release, range };

        void clear() override    { loudness = gain = 0.0f; waiting = 0; open = false; }

        void run (float* left, float* right, int count) override
        {
            const auto opens = decibels (values[threshold]), closes = opens * 0.7f, floor = decibels (-values[range]);
            const auto in = decay (values[attack] * 0.001 * 0.3, rate), out = decay (values[release] * 0.001 * 0.3, rate), fall = decay (0.01, rate);

            for (int i = 0; i < count; ++i)
            {
                loudness = juce::jmax (std::abs (left[i]), std::abs (right[i]), loudness * fall);
                if (loudness > (open ? closes : opens))
                {
                    open = true;
                    waiting = (int) (values[hold] * 0.001 * rate);
                }
                else if (--waiting < 0)
                    open = false;

                const auto target = open ? 1.0f : floor;
                gain = target + (target > gain ? in : out) * (gain - target);
                left[i] *= gain;
                right[i] *= gain;
            }
            reduction.push (juce::jmin (80.0f, -20.0f * std::log10 (juce::jmax (1.0e-5f, gain))));
        }

        float loudness = 0.0f, gain = 0.0f;
        int waiting = 0;
        bool open = false;
    };

    //==========================================================================
    // Compares quick and slow measures of loudness. They disagree at the start of a hit, and again as it dies away.
    class Transient final : public Effect
    {
    public:
        Transient() : Effect (EffectType::transient) {}

    private:
        void clear() override    { quick = slow = shortTail = longTail = 0.0f; gain = 0.0f; }

        void run (float* left, float* right, int count) override
        {
            const auto fast = decay (0.0008, rate), lazy = decay (0.025, rate), fall = decay (0.06, rate), linger = decay (0.45, rate), glide = decay (0.0006, rate);
            const auto follow = [] (float& level, float now, float rise, float drop) { level = now + (now > level ? rise : drop) * (level - now); };
            const auto db = [] (float x) { return 20.0f * std::log10 (x + 1.0e-5f); };

            for (int i = 0; i < count; ++i)
            {
                const auto now = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                follow (quick, now, fast, fall);
                follow (slow, now, lazy, fall);
                follow (shortTail, now, fast, fall);
                follow (longTail, now, fast, linger);

                const auto start = juce::jlimit (0.0f, 18.0f, db (quick) - db (slow)), tail = juce::jlimit (0.0f, 18.0f, db (longTail) - db (shortTail));
                const auto target = values[0] * 0.01f * start + values[1] * 0.01f * tail;
                gain = target + glide * (gain - target);
                const auto g = decibels (gain + values[2]);
                left[i] *= g;
                right[i] *= g;
            }
        }

        float quick = 0.0f, slow = 0.0f, shortTail = 0.0f, longTail = 0.0f, gain = 0.0f;
    };
}

std::shared_ptr<Effect> makeTone (EffectType type)
{
    switch (type)
    {
        case EffectType::threeBand:  return std::make_shared<ThreeBand>();
        case EffectType::tilt:       return std::make_shared<Tilt>();
        case EffectType::filter:     return std::make_shared<Filter>();
        case EffectType::exciter:    return std::make_shared<Exciter>();
        case EffectType::multiband:  return std::make_shared<Multiband>();
        case EffectType::ott:        return std::make_shared<Ott>();
        case EffectType::gate:       return std::make_shared<Gate>();
        case EffectType::transient:  return std::make_shared<Transient>();
        default:                     return nullptr;
    }
}

} // namespace deadbeat::parts
