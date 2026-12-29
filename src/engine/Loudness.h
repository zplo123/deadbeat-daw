#pragma once

#include "EffectParts.h"

namespace deadbeat
{

// Hears a sound the way loudness is measured, from ITU-R BS.1770: a little more of the highs, and none of the lowest lows
struct KWeight
{
    Biquad shelf, cut;
    std::array<std::array<parts::BiquadState, 2>, 2> states {};

    void prepare (double rate)
    {
        // The standard only gives numbers for 48 kHz. These work out to the same ones there, and fit any other rate.
        const auto pi = juce::MathConstants<double>::pi;
        {
            const auto k = std::tan (pi * 1681.974450955533 / rate), q = 0.7071752369554196;
            const auto high = std::pow (10.0, 3.999843853973347 / 20.0), band = std::pow (high, 0.4996667741545416);
            shelf = parts::normalise (high + band * k / q + k * k, 2.0 * (k * k - high), high - band * k / q + k * k,
                                      1.0 + k / q + k * k, 2.0 * (k * k - 1.0), 1.0 - k / q + k * k);
        }
        {
            const auto k = std::tan (pi * 38.13547087602444 / rate), q = 0.5003270373238773, a0 = 1.0 + k / q + k * k;
            cut = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
        }
        clear();
    }

    void clear()    { states = {}; }

    // The power of both sides, added up over all the samples
    double add (const float* left, const float* right, int count)
    {
        double sum = 0.0;
        for (size_t side = 0; side < 2; ++side)
        {
            const auto* data = side == 0 ? left : right;
            auto [one, two] = states[side];
            for (int i = 0; i < count; ++i)
            {
                const double x = two.next (cut, one.next (shelf, data[i]));
                sum += x * x;
            }
            states[side] = { one, two };
        }
        return sum;
    }

    static double toLufs (double meanPower)    { return meanPower < 1.0e-12 ? -120.0 : -0.691 + 10.0 * std::log10 (meanPower); }
};

// The highest a sound gets, between its samples too, which is what a speaker or an MP3 will make of it
class TruePeak
{
public:
    TruePeak();
    void clear()                 { past = {}; at = 0; }
    float next (float in);       // the highest since the sample before

private:
    static constexpr size_t taps = 24, phases = 3;
    std::array<std::array<float, taps>, phases> filters;
    std::array<float, taps * 2> past {};
    size_t at = 0;
};

// Everything a loudness meter shows, following ITU-R BS.1770 and EBU R 128
class LoudnessMeter
{
public:
    static constexpr float nothing = -120.0f;

    struct Reading
    {
        float momentary = nothing, shortTerm = nothing;    // the last 0.4 and 3 seconds
        float integrated = nothing;                        // all of it, leaving out the quiet parts
        float range = 0.0f;                                // between its quieter and louder parts
        float peak = nothing, peakLately = nothing;        // the highest of the last tenth of a second, and of the last 3 seconds
        float maxMomentary = nothing, maxShort = nothing, maxPeak = nothing;

        float getDynamics() const                          { return integrated > nothing ? maxPeak - integrated : 0.0f; }
        float getDynamicsNow() const                       { return shortTerm > nothing ? peakLately - shortTerm : 0.0f; }
    };

    void prepare (double sampleRate);
    void reset();
    bool add (const float* left, const float* right, int count);      // whether there's a new reading, which there is every tenth of a second

    const Reading& get() const                             { return now; }
    static constexpr int bins = 850;                       // tenths of a LU from -70
    const std::array<int, bins>& getSpread() const         { return shortSpread; }

private:
    void finishBlock();

    KWeight weight;
    std::array<TruePeak, 2> peaks;
    Reading now;
    double rate = 48000.0, power = 0.0;
    float blockPeak = 0.0f;
    int blockSize = 4800, filled = 0;
    std::array<double, 30> blocks {};                      // power of the last 3 seconds, a tenth at a time
    std::array<float, 30> blockPeaks {};
    std::int64_t numBlocks = 0;
    std::array<int, bins> spread {}, shortSpread {};
    std::array<double, bins> energy {}, shortEnergy {};
};

// How the screen sees it
struct LoudnessScope
{
    static constexpr int size = 6000;                      // ten minutes
    struct Moment { std::atomic<float> shortTerm { LoudnessMeter::nothing }, momentary { LoudnessMeter::nothing }, peak { LoudnessMeter::nothing }; };
    std::array<Moment, size> history;
    std::atomic<std::uint32_t> count { 0 };                // how many there have been since it last started over
    std::array<std::atomic<float>, 9> reading;
    LoudnessScope()    { set ({}); }
    std::array<std::atomic<int>, LoudnessMeter::bins> spread {};
    mutable std::atomic<bool> wantsReset { false };

    LoudnessMeter::Reading get() const;
    void set (const LoudnessMeter::Reading&);
};

namespace loud    // parameter numbers
{
    enum { target, level, ceiling, span, restart };
    struct Target { const char* name; float level, ceiling; };
    const std::vector<Target>& targets();                  // the last is the user's own, from the knobs
    Target getTarget (const EffectValues&);
}

} // namespace deadbeat
