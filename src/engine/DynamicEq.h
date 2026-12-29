#pragma once

#include "Effects.h"

namespace deadbeat
{

// Parameter numbers of the Dynamic EQ: six bands that can react to the sound, a cut at each end, and one that works on all of it
namespace dyn
{
    inline constexpr int numBands = 6;
    enum { on, shape, freq, gain, width, moves, when, threshold, ratio, attack, release, perBand };
    enum { lowCut = numBands * perBand, lowSlope, highCut, highSlope,
           wide, wideThreshold, wideRatio, wideAttack, wideRelease,
           channels, linear, match, listen, output, mix, count };
    enum Shape { lowShelf, bell, highShelf };
    enum Channels { stereo, middle, sides, left, right };
    inline constexpr int listenToChange = numBands + 1;                   // listen is 0, a band from 1, or this
    inline constexpr float lowCutOff = 10.0f, highCutOff = 22000.0f;     // cuts do nothing at these ends
    inline constexpr std::array<int, 7> slopes { 6, 12, 18, 24, 36, 48, 72 };

    constexpr int band (int b, int param)    { return b * perBand + param; }
    EffectInfo makeInfo();

    // The gain in dB at a frequency. A band's gain can be moved from where it's set, by what the sound makes it do.
    using Moves = std::array<float, numBands>;
    double getBand (const EffectValues&, int b, double hz, double rate, double moved = 0.0);
    double getCuts (const EffectValues&, double hz, double rate);
    double getCurve (const EffectValues&, double hz, double rate, const Moves& = {});
}

// What the screen needs to see of a running effect: the sound before and after it, both sides added together, and where its bands are
struct SoundScope
{
    static constexpr int size = 32768;
    std::array<std::atomic<float>, size> in {}, out {};
    std::atomic<std::uint32_t> position { 0 };                            // of the next to be written
    std::array<std::atomic<float>, dyn::numBands + 1> moved {};           // dB. The last is the one for all of it.
    std::atomic<double> rate { 48000.0 };

    void write (const float* before, const float* after, int count);      // both already mono
    void clear();

    // The newest sound, oldest first
    void read (const std::array<std::atomic<float>, size>& from, float* to, int count) const;
};

} // namespace deadbeat
