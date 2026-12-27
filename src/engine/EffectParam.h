#pragma once

#include <juce_core/juce_core.h>

namespace deadbeat
{

struct EffectParam
{
    enum class Unit { hz, dB, ms, seconds, percent, ratio, plain, semitones, note, choice };

    const char* key;      // what projects save, so never rename one
    const char* label;
    float low, high, initial;
    float middle;         // the value half way along the control
    Unit unit;
    juce::StringArray choices {};

    juce::String format (float value) const;

    // Between a value and how far along the control it is, from 0 to 1
    float toValue (float position) const;
    float toPosition (float value) const;
};

} // namespace deadbeat
