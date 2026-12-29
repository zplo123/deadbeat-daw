#pragma once

#include "Effects.h"

namespace deadbeat
{

// What an effect does to sound, measured by running test sounds through the real one, so a picture can't disagree with what's heard.
// Slow enough to want a thread of its own.
struct EffectPicture
{
    using IsCancelled = std::function<bool()>;

    struct Panel
    {
        enum class Kind { response,     // dB from -bottom to top against 20 Hz to 20 kHz
                          wave,         // -1 to 1, before and after
                          levels,       // dB in against dB out, both -60 to 0
                          hits,         // how loud it is over time, 0 to 1, before and after
                          echoes,       // the left side goes up and the right side down, both 0 to 1 for -60 dB to 0
                          drift };      // cents over time

        Kind kind;
        std::vector<std::vector<float>> lines;     // evenly spread from left to right. What went in comes first, where there's any use in it.
        float low = 0.0f, high = 1.0f;             // the heights of the bottom and top
        juce::String span;                         // how long it covers
        bool showsBefore = false;
    };

    std::vector<Panel> panels;                     // side by side

    static bool exists (EffectType);               // the EQ and the shaper show curves of their own instead, and some are better off without

    // Empty if it was cancelled, or if there's nothing to measure
    static EffectPicture measure (EffectType, const EffectValues&, double bpm, int songKey, const IsCancelled& = {});
};

} // namespace deadbeat
