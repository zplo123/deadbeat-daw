#pragma once

#include "Effects.h"

// Building blocks shared by the effects.
namespace deadbeat::parts
{

inline constexpr auto pi = juce::MathConstants<double>::pi;

inline float decibels (float db)                             { return std::pow (10.0f, db * 0.05f); }
inline float decay (double seconds, double rate)             { return (float) std::exp (-1.0 / juce::jmax (1.0, seconds * rate)); }

// Moves in a straight line across one slice, so level changes don't step
struct Ramp
{
    float value = 0.0f, step = 0.0f;

    void aim (float target, int numSamples)           { step = (target - value) / (float) numSamples; }
    float next()                                      { return value += step; }
};

// First-order filters for delay and reverb tone
struct OnePole
{
    float state = 0.0f, amount = 1.0f;

    void setFrequency (double hz, double rate)        { amount = (float) (1.0 - std::exp (-2.0 * pi * juce::jmin (hz, rate * 0.45) / rate)); }
    float low (float in)                              { return state += amount * (in - state); }
    float high (float in)                             { return in - low (in); }
};

// Whole-number delay with a fixed buffer
struct Line
{
    std::vector<float> data;
    size_t mask = 0, head = 0;

    void allocate (double samples)
    {
        data.assign ((size_t) juce::nextPowerOfTwo ((int) samples + 4), 0.0f);
        mask = data.size() - 1;
    }

    void clear()                                      { std::fill (data.begin(), data.end(), 0.0f); }
    void write (float in)                             { data[head] = in; head = (head + 1) & mask; }
    float read (size_t delay) const                   { return data[(head - delay) & mask]; }   // read (1) is the newest

    float read (float delay) const
    {
        const auto whole = (size_t) delay;
        const auto a = read (whole);
        return a + (delay - (float) whole) * (read (whole + 1) - a);
    }
};

// Robert Bristow-Johnson's audio EQ formulas
inline Biquad normalise (double b0, double b1, double b2, double a0, double a1, double a2)
{
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

struct Angle
{
    Angle (double hz, double q, double rate)
    {
        const auto w = 2.0 * pi * juce::jmin (hz, rate * 0.49) / rate;
        cosine = std::cos (w);
        alpha = std::sin (w) / (2.0 * q);
    }
    double cosine, alpha;
};

inline Biquad makeCut (bool low, double hz, double q, double rate)
{
    const Angle a (hz, q, rate);
    const auto edge = low ? 1.0 + a.cosine : 1.0 - a.cosine;
    return normalise (edge * 0.5, low ? -edge : edge, edge * 0.5, 1.0 + a.alpha, -2.0 * a.cosine, 1.0 - a.alpha);
}

inline Biquad makeBell (double hz, double db, double q, double rate)
{
    const Angle a (hz, q, rate);
    const auto gain = std::pow (10.0, db / 40.0);
    return normalise (1.0 + a.alpha * gain, -2.0 * a.cosine, 1.0 - a.alpha * gain,
                      1.0 + a.alpha / gain, -2.0 * a.cosine, 1.0 - a.alpha / gain);
}

inline Biquad makeShelf (bool low, double hz, double db, double rate)
{
    const Angle angle (hz, juce::MathConstants<double>::sqrt2 * 0.5, rate);
    const auto a = std::pow (10.0, db / 40.0), c = low ? angle.cosine : -angle.cosine, s = 2.0 * std::sqrt (a) * angle.alpha;
    const auto sign = low ? 1.0 : -1.0;   // a high shelf is a low shelf mirrored in frequency
    return normalise (a * (a + 1.0 - (a - 1.0) * c + s), sign * 2.0 * a * (a - 1.0 - (a + 1.0) * c), a * (a + 1.0 - (a - 1.0) * c - s),
                      a + 1.0 + (a - 1.0) * c + s, sign * -2.0 * (a - 1.0 + (a + 1.0) * c), a + 1.0 + (a - 1.0) * c - s);
}

inline Biquad makeAllpass (double hz, double q, double rate)
{
    const Angle a (hz, q, rate);
    return normalise (1.0 - a.alpha, -2.0 * a.cosine, 1.0 + a.alpha, 1.0 + a.alpha, -2.0 * a.cosine, 1.0 - a.alpha);
}

// A constant peak gain of one, whatever the width
inline Biquad makeBand (double hz, double q, double rate)
{
    const Angle a (hz, q, rate);
    return normalise (a.alpha, 0.0, -a.alpha, 1.0 + a.alpha, -2.0 * a.cosine, 1.0 - a.alpha);
}

struct BiquadState
{
    double s1 = 0.0, s2 = 0.0;

    float next (const Biquad& c, float x)
    {
        const double in = x, out = c.b0 * in + s1;
        s1 = c.b1 * in - c.a1 * out + s2;
        s2 = c.b2 * in - c.a2 * out;
        return (float) out;
    }
};

// Removes a constant offset, which lopsided distortion adds
struct Blocker
{
    float in = 0.0f, out = 0.0f;
    float next (float x, float keep)    { out = x - in + keep * out; in = x; return out; }
    static float keepFor (double rate)  { return 1.0f - (float) (2.0 * pi * 8.0 / rate); }
};

// Smooth curve through four neighbours, for moving delays
struct SmoothLine : Line
{
    float at (float delay) const
    {
        const auto whole = (size_t) delay;
        const auto t = delay - (float) whole;
        const auto a = read (whole - 1), b = read (whole), c = read (whole + 1), d = read (whole + 2);
        const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
};

struct Noise
{
    std::uint32_t seed = 0x9e3779b9;
    float next()    { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (int) seed * (1.0f / 2147483648.0f); }
};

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

// Added hiss and crackle should stop soon after the music does
struct Presence
{
    float level = 0.0f;
    int left = 0;

    float next (float loudness, double rate)
    {
        if (loudness > 1.0e-5f)
            left = (int) rate;
        const auto step = (float) (4.0 / rate);
        level = left > 0 ? juce::jmin (1.0f, level + step) : juce::jmax (0.0f, level - step);
        left = juce::jmax (0, left - 1);
        return level;
    }
};

// Two windows sliding over a delay line, each fading out before it has to jump back
struct Shifter
{
    SmoothLine line;
    float place = 0.0f;

    void allocate (double rate)    { line.allocate (0.25 * rate); }
    void clear()                   { line.clear(); place = 0.0f; }

    float next (float in, float ratio, float window)
    {
        line.write (in);
        place += (1.0f - ratio) / window;
        place -= std::floor (place);
        const auto other = place < 0.5f ? place + 0.5f : place - 0.5f;
        const auto fade = [] (float x) { const auto s = std::sin ((float) pi * x); return s * s; };
        return fade (place) * line.at (2.0f + place * window) + fade (other) * line.at (2.0f + other * window);
    }
};

// Reverb: eight delays feeding each other through a mixing matrix, after a set of allpass smears.
struct Tank
{
    static constexpr size_t numLines = 8, numSmears = 4;
    static constexpr double lineMs[] { 31.3, 37.9, 42.7, 48.1, 55.3, 62.9, 71.7, 83.9 };
    static constexpr double smearMs[] { 4.77, 3.59, 12.73, 9.31 };

    struct Smear
    {
        Line line;
        size_t length = 1;

        float next (float in)
        {
            const auto old = line.read (length);
            const auto kept = in - 0.65f * old;
            line.write (kept);
            return old + 0.65f * kept;
        }
    };

    void allocate (double sampleRate)
    {
        rate = sampleRate;
        for (size_t i = 0; i < numLines; ++i)
            lines[i].allocate (lineMs[i] * 1.3 * 0.001 * rate + 64.0);

        for (size_t side = 0; side < 2; ++side)
        {
            pre[side].allocate (0.2 * rate + 2.0);
            for (size_t i = 0; i < numSmears; ++i)
            {
                auto& smear = smears[side][i];
                smear.length = (size_t) (smearMs[i] * (side == 0 ? 1.0 : 1.09) * 0.001 * rate);
                smear.line.allocate ((double) smear.length);
            }
        }
    }

    void clear()
    {
        for (auto& line : lines)
            line.clear();
        for (auto& line : pre)
            line.clear();
        for (auto& side : smears)
            for (auto& smear : side)
                smear.line.clear();
        for (auto& f : dampers)
            f.state = 0.0f;
        for (auto& f : cuts)
            f.state = 0.0f;
    }

    void update (float decayTime, float size, float preDelay, float lowCut, float damping, float width)
    {
        preSeconds = preDelay * 0.001f;
        wide = width * 0.01f;
        const auto scale = 0.3 + 0.9 * size * 0.01;
        for (size_t i = 0; i < numLines; ++i)
        {
            const auto seconds = lineMs[i] * scale * 0.001;
            lengths[i] = (float) (seconds * rate);
            gains[i] = (float) std::pow (10.0, -3.0 * seconds / decayTime);   // reaches -60 dB in the decay time
            dampers[i].setFrequency (damping, rate);
        }
        for (auto& f : cuts)
            f.setFrequency (lowCut, rate);
    }

    void run (float* left, float* right, int count)
    {
        // The delays drift very slightly, which stops long tails from ringing like metal
        phase = std::fmod (phase + 2.0 * pi * 0.6 * count / rate, 2.0 * pi);
        std::array<Ramp, numLines> taps;
        for (size_t i = 0; i < numLines; ++i)
        {
            const auto target = lengths[i] + (float) (0.00015 * rate * (1.0 + std::sin (phase + (double) i * pi / 4.0)));
            if (positions[i] == 0.0f)
                positions[i] = target;
            taps[i].value = positions[i];
            taps[i].aim (positions[i] + 0.1f * (target - positions[i]), count);
        }

        Ramp preSamples { preNow };
        preSamples.aim (preSeconds * (float) rate + 1.0f, count);
        float* sides[] { left, right };

        for (int n = 0; n < count; ++n)
        {
            float in[2];
            const auto preAt = juce::jmax (1.0f, preSamples.next());
            for (size_t side = 0; side < 2; ++side)
            {
                pre[side].write (sides[side][n]);
                in[side] = cuts[side].high (pre[side].read (preAt));
                for (auto& smear : smears[side])
                    in[side] = smear.next (in[side]);
            }

            std::array<float, numLines> x;
            for (size_t i = 0; i < numLines; ++i)
                x[i] = gains[i] * dampers[i].low (lines[i].read (taps[i].next()));

            const auto l = x[0] - x[2] + x[4] - x[6], r = x[1] - x[3] + x[5] - x[7];

            // Hadamard matrix: every line feeds every other one equally
            for (size_t span = 1; span < numLines; span *= 2)
                for (size_t i = 0; i < numLines; i += span * 2)
                    for (size_t j = i; j < i + span; ++j)
                    {
                        const auto a = x[j], b = x[j + span];
                        x[j] = a + b;
                        x[j + span] = a - b;
                    }

            for (size_t i = 0; i < numLines; ++i)
                lines[i].write (0.35355339f * x[i] + in[i & 1]);

            const auto middle = 0.5f * (l + r), edge = 0.5f * wide * (l - r);
            left[n] = loudness * (middle + edge);
            right[n] = loudness * (middle - edge);
        }

        preNow = preSamples.value;
        for (size_t i = 0; i < numLines; ++i)
            positions[i] = taps[i].value;
    }

    static constexpr float loudness = 0.3f;
    std::array<Line, numLines> lines;
    std::array<Line, 2> pre;
    std::array<std::array<Smear, numSmears>, 2> smears;
    std::array<OnePole, numLines> dampers;
    std::array<OnePole, 2> cuts;
    std::array<float, numLines> lengths {}, positions {}, gains {};
    float preNow = 1.0f, preSeconds = 0.0f, wide = 1.0f;
    double phase = 0.0, rate = 48000.0;
};

// Lengths of time in beats, for effects that follow the tempo
// The song's own key, all twelve notes, then each minor and major
inline const juce::StringArray tuneKeys { "Song's key", "Every note",
    "C minor", "C# minor", "D minor", "D# minor", "E minor", "F minor", "F# minor", "G minor", "G# minor", "A minor", "A# minor", "B minor",
    "C major", "C# major", "D major", "D# major", "E major", "F major", "F# major", "G major", "G# major", "A major", "A# major", "B major" };

inline const juce::StringArray syncNames { "1/32", "1/16", "1/8 triplet", "1/8", "1/4 triplet", "1/8 dotted", "1/4", "1/4 dotted", "1/2", "1 bar", "2 bars", "4 bars" };
inline constexpr std::array<double, 12> syncBeats { 0.125, 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0, 4.0, 8.0, 16.0 };

inline double wrap (double x)    { return x - std::floor (x); }

std::shared_ptr<Effect> makeTone (EffectType);      // these return null for types that aren't theirs
std::shared_ptr<Effect> makeDirt (EffectType);
std::shared_ptr<Effect> makeSpace (EffectType);
std::shared_ptr<Effect> makeMotion (EffectType);
std::shared_ptr<Effect> makeVoice (EffectType);
std::shared_ptr<Effect> makeShaper();
std::shared_ptr<Effect> makeDynamicEq (bool linear);
std::shared_ptr<Effect> makeComb();
std::shared_ptr<Effect> makeTonal();
std::shared_ptr<Effect> makeLoudness();

} // namespace deadbeat::parts
