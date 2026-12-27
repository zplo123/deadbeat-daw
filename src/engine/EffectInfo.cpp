#include "EffectParts.h"

namespace deadbeat
{

juce::String EffectParam::format (float v) const
{
    switch (unit)
    {
        case Unit::hz:       return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (v, v < 10.0f ? 2 : 0) + " Hz";
        case Unit::dB:       return (low < 0.0f && high > 0.0f && v > 0.05f ? "+" : "") + juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB";
        case Unit::ms:       return juce::String (v, v < 10.0f ? 1 : 0) + " ms";
        case Unit::seconds:  return juce::String (v, 1) + " s";
        case Unit::percent:  return juce::String (juce::roundToInt (v)) + "%";
        case Unit::ratio:    return juce::String (v, 1) + ":1";
        case Unit::choice:   return choices[juce::roundToInt (v)];
        case Unit::semitones: return (v > 0.0f ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) < 0.01f ? 0 : 1) + " st";
        case Unit::note:     return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 5);
        case Unit::plain:    break;
    }
    return juce::String (v, 2);
}

float EffectParam::toValue (float position) const
{
    if (unit == Unit::choice)
        return std::round (low + (high - low) * position);
    const auto bend = std::log ((middle - low) / (high - low)) / std::log (0.5f);
    return low + (high - low) * std::pow (juce::jlimit (0.0f, 1.0f, position), bend);
}

float EffectParam::toPosition (float value) const
{
    const auto along = juce::jlimit (0.0f, 1.0f, (value - low) / (high - low));
    return unit == Unit::choice ? along : std::pow (along, std::log (0.5f) / std::log ((middle - low) / (high - low)));
}

const EffectInfo& EffectInfo::get (EffectType type)
{
    using U = EffectParam::Unit;
    static const std::array<EffectInfo, numEffectTypes> all { {
        { "eq", "Parametric EQ", {
            { "lowCut",   "Low cut",    20, 1000, 20, 140, U::hz },
            { "lowFreq",  "Low freq",   30, 800, 120, 150, U::hz },
            { "lowGain",  "Low gain",   -18, 18, 0, 0, U::dB },
            { "freq1",    "Mid 1 freq", 40, 16000, 400, 800, U::hz },
            { "gain1",    "Mid 1 gain", -18, 18, 0, 0, U::dB },
            { "q1",       "Mid 1 width", 0.2f, 12, 1, 1.5f, U::plain },
            { "freq2",    "Mid 2 freq", 40, 16000, 2500, 800, U::hz },
            { "gain2",    "Mid 2 gain", -18, 18, 0, 0, U::dB },
            { "q2",       "Mid 2 width", 0.2f, 12, 1, 1.5f, U::plain },
            { "highFreq", "High freq",  1000, 18000, 8000, 5000, U::hz },
            { "highGain", "High gain",  -18, 18, 0, 0, U::dB },
            { "highCut",  "High cut",   1000, 20000, 20000, 5000, U::hz } } },
        { "compressor", "Compressor", {
            { "threshold", "Threshold", -60, 0, -18, -24, U::dB },
            { "ratio",     "Ratio",     1, 20, 4, 4, U::ratio },
            { "attack",    "Attack",    0.1f, 100, 10, 10, U::ms },
            { "release",   "Release",   10, 1000, 120, 150, U::ms },
            { "knee",      "Knee",      0, 24, 6, 12, U::dB },
            { "makeup",    "Make-up",   0, 24, 0, 12, U::dB },
            { "mix",       "Mix",       0, 100, 100, 50, U::percent } }, 6 },
        { "saturator", "Saturator", {
            { "drive",  "Drive",  0, 36, 8, 12, U::dB },
            { "style",  "Style",  0, 3, 0, 1.5f, U::choice, { "Warm", "Tube", "Hard", "Fold" } },
            { "tone",   "Tone",   500, 20000, 20000, 5000, U::hz },
            { "output", "Output", -24, 12, 0, -6, U::dB },
            { "mix",    "Mix",    0, 100, 100, 50, U::percent } }, 4 },
        { "delay", "Delay", {
            { "time",     "Time",     0, 8, 5, 4, U::choice, parts::syncNames },
            { "feedback", "Feedback", 0, 95, 40, 47.5f, U::percent },
            { "lowCut",   "Low cut",  20, 2000, 150, 200, U::hz },
            { "highCut",  "High cut", 500, 20000, 6000, 4000, U::hz },
            { "mix",      "Mix",      0, 100, 30, 50, U::percent } }, 4 },
        { "reverb", "Reverb", {
            { "decay",    "Decay",     0.2f, 12, 1.8f, 2, U::seconds },
            { "size",     "Size",      0, 100, 60, 50, U::percent },
            { "preDelay", "Pre-delay", 0, 200, 15, 50, U::ms },
            { "lowCut",   "Low cut",   20, 1000, 180, 200, U::hz },
            { "damping",  "High cut",  1000, 20000, 7000, 5000, U::hz },
            { "width",    "Width",     0, 100, 100, 50, U::percent },
            { "mix",      "Mix",       0, 100, 25, 50, U::percent } }, 6 },
        { "limiter", "Limiter", {
            { "gain",    "Gain",    0, 24, 0, 12, U::dB },
            { "ceiling", "Ceiling", -24, 0, -0.3f, -12, U::dB },
            { "release", "Release", 10, 1000, 100, 150, U::ms } } },
        { "threeBand", "3-band EQ", {
            { "low",      "Low",       -24, 12, 0, -6, U::dB },
            { "mid",      "Mid",       -24, 12, 0, -6, U::dB },
            { "high",     "High",      -24, 12, 0, -6, U::dB },
            { "lowFreq",  "Low freq",  60, 800, 250, 220, U::hz },
            { "highFreq", "High freq", 1500, 12000, 4000, 4000, U::hz } } },
        { "tilt", "Tilt EQ", {
            { "tilt",     "Tilt",      -12, 12, 0, 0, U::dB },
            { "centre",   "Centre",    100, 6000, 900, 800, U::hz } } },
        { "filter", "Filter", {
            { "type",     "Type",      0, 3, 0, 1.5f, U::choice, { "Low pass", "High pass", "Band pass", "Notch" } },
            { "cutoff",   "Cutoff",    20, 20000, 1500, 900, U::hz },
            { "reso",     "Resonance", 0, 100, 25, 50, U::percent },
            { "drive",    "Drive",     0, 24, 0, 12, U::dB },
            { "wobble",   "Wobble",    0, 100, 0, 50, U::percent },
            { "rate",     "Wobble rate", 0, 11, 3, 5.5f, U::choice, parts::syncNames },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 6 },
        { "exciter", "Exciter", {
            { "freq",     "Above",     1000, 10000, 3500, 3500, U::hz },
            { "drive",    "Drive",     0, 30, 14, 12, U::dB },
            { "amount",   "Amount",    0, 100, 30, 50, U::percent } } },
        { "multiband", "Multiband", {
            { "down",     "Turn loud down", 0, 100, 60, 50, U::percent },
            { "up",       "Turn quiet up",  0, 100, 40, 50, U::percent },
            { "time",     "Time",      10, 1000, 100, 100, U::percent },
            { "low",      "Low",       -24, 12, 0, -6, U::dB },
            { "mid",      "Mid",       -24, 12, 0, -6, U::dB },
            { "high",     "High",      -24, 12, 0, -6, U::dB },
            { "lowSplit", "Low split", 40, 600, 120, 150, U::hz },
            { "highSplit", "High split", 1000, 10000, 2500, 3000, U::hz },
            { "mix",      "Mix",       0, 100, 50, 50, U::percent } }, 8 },
        { "gate", "Gate", {
            { "threshold", "Threshold", -80, 0, -40, -35, U::dB },
            { "attack",   "Attack",    0.1f, 50, 0.5f, 5, U::ms },
            { "hold",     "Hold",      0, 500, 40, 80, U::ms },
            { "release",  "Release",   5, 1000, 80, 120, U::ms },
            { "range",    "Turn down by", 0, 80, 80, 30, U::dB } } },
        { "transient", "Transient", {
            { "attack",   "Attack",    -100, 100, 40, 0, U::percent },
            { "sustain",  "Sustain",   -100, 100, 0, 0, U::percent },
            { "output",   "Output",    -24, 12, 0, -6, U::dB } } },
        { "distortion", "Distortion", {
            { "type",     "Type",      0, 3, 0, 1.5f, U::choice, { "Overdrive", "Fuzz", "Crunch", "Rectify" } },
            { "drive",    "Drive",     0, 48, 24, 24, U::dB },
            { "bite",     "Bite",      -100, 100, 20, 0, U::percent },
            { "tone",     "Tone",      500, 20000, 6000, 4000, U::hz },
            { "output",   "Output",    -24, 12, -6, -6, U::dB },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 5 },
        { "bitcrusher", "Bitcrusher", {
            { "bits",     "Bits",      1, 16, 8, 6, U::plain },
            { "rate",     "Rate",      300, 48000, 11025, 6000, U::hz },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 2 },
        { "tape", "Tape", {
            { "drive",    "Drive",     0, 24, 6, 8, U::dB },
            { "wow",      "Wow",       0, 100, 20, 50, U::percent },
            { "flutter",  "Flutter",   0, 100, 15, 50, U::percent },
            { "age",      "Age",       0, 100, 30, 50, U::percent },
            { "hiss",     "Hiss",      0, 100, 0, 50, U::percent },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 5 },
        { "clipper", "Clipper", {
            { "gain",     "Gain",      0, 24, 6, 8, U::dB },
            { "ceiling",  "Ceiling",   -24, 0, -0.3f, -8, U::dB },
            { "soft",     "Softness",  0, 100, 30, 50, U::percent } } },
        { "convolver", "Convolver", {
            { "space",    "Space",     0, 7, 0, 3.5f, U::choice, { "Room", "Garage", "Hall", "Plate", "Spring", "Guitar cab", "Telephone", "Tin can" } },
            { "preDelay", "Pre-delay", 0, 200, 0, 50, U::ms },
            { "lowCut",   "Low cut",   20, 1000, 60, 200, U::hz },
            { "highCut",  "High cut",  1000, 20000, 16000, 6000, U::hz },
            { "mix",      "Mix",       0, 100, 35, 50, U::percent } }, 4 },
        { "pingPong", "Ping-pong", {
            { "time",     "Time",      0, 8, 3, 4, U::choice, parts::syncNames },
            { "feedback", "Feedback",  0, 95, 50, 47.5f, U::percent },
            { "width",    "Width",     0, 100, 100, 50, U::percent },
            { "lowCut",   "Low cut",   20, 2000, 200, 200, U::hz },
            { "highCut",  "High cut",  500, 20000, 6000, 4000, U::hz },
            { "mix",      "Mix",       0, 100, 30, 50, U::percent } }, 5 },
        { "shimmer", "Shimmer", {
            { "decay",    "Decay",     0.5f, 12, 4, 3, U::seconds },
            { "shimmer",  "Shimmer",   0, 100, 50, 50, U::percent },
            { "pitch",    "Pitch",     0, 3, 0, 1.5f, U::choice, { "Octave up", "Fifth up", "Two octaves", "Octave down" } },
            { "size",     "Size",      0, 100, 80, 50, U::percent },
            { "lowCut",   "Low cut",   20, 1000, 250, 200, U::hz },
            { "highCut",  "High cut",  1000, 20000, 8000, 5000, U::hz },
            { "mix",      "Mix",       0, 100, 30, 50, U::percent } }, 6 },
        { "chorus", "Chorus", {
            { "rate",     "Rate",      0.05f, 5, 0.6f, 0.8f, U::hz },
            { "depth",    "Depth",     0, 100, 45, 50, U::percent },
            { "delay",    "Delay",     3, 30, 10, 12, U::ms },
            { "width",    "Width",     0, 100, 100, 50, U::percent },
            { "mix",      "Mix",       0, 100, 50, 50, U::percent } }, 4 },
        { "flanger", "Flanger", {
            { "rate",     "Rate",      0.02f, 5, 0.25f, 0.5f, U::hz },
            { "depth",    "Depth",     0, 100, 70, 50, U::percent },
            { "delay",    "Delay",     0.5f, 10, 2, 3, U::ms },
            { "feedback", "Feedback",  -95, 95, 55, 0, U::percent },
            { "width",    "Width",     0, 100, 50, 50, U::percent },
            { "mix",      "Mix",       0, 100, 50, 50, U::percent } }, 5 },
        { "phaser", "Phaser", {
            { "rate",     "Rate",      0.02f, 8, 0.4f, 0.6f, U::hz },
            { "depth",    "Depth",     0, 100, 70, 50, U::percent },
            { "centre",   "Centre",    100, 6000, 800, 800, U::hz },
            { "feedback", "Feedback",  0, 95, 50, 47.5f, U::percent },
            { "stages",   "Stages",    0, 3, 1, 1.5f, U::choice, { "4", "6", "8", "12" } },
            { "width",    "Width",     0, 100, 30, 50, U::percent },
            { "mix",      "Mix",       0, 100, 50, 50, U::percent } }, 6 },
        { "tremolo", "Tremolo", {
            { "rate",     "Rate",      0, 11, 3, 5.5f, U::choice, parts::syncNames },
            { "depth",    "Depth",     0, 100, 60, 50, U::percent },
            { "shape",    "Shape",     0, 3, 0, 1.5f, U::choice, { "Sine", "Triangle", "Square", "Saw" } } } },
        { "autoPan", "Auto-pan", {
            { "rate",     "Rate",      0, 11, 9, 5.5f, U::choice, parts::syncNames },
            { "depth",    "Depth",     0, 100, 70, 50, U::percent },
            { "shape",    "Shape",     0, 3, 0, 1.5f, U::choice, { "Sine", "Triangle", "Square", "Saw" } } } },
        { "pitchShift", "Pitch shift", {
            { "semitones", "Semitones", -24, 24, -12, 0, U::semitones },
            { "fine",     "Fine",      -100, 100, 0, 0, U::percent },
            { "window",   "Smoothness", 15, 150, 60, 50, U::ms },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 3 },
        { "ringMod", "Ring mod", {
            { "freq",     "Frequency", 1, 5000, 220, 300, U::hz },
            { "shape",    "Shape",     0, 2, 0, 1, U::choice, { "Sine", "Triangle", "Square" } },
            { "spread",   "Spread",    0, 100, 0, 50, U::percent },
            { "mix",      "Mix",       0, 100, 60, 50, U::percent } }, 3 },
        { "stutter", "Stutter", {
            { "slice",    "Slice",     0, 6, 1, 3, U::choice, { "1/32", "1/16", "1/8 triplet", "1/8", "1/4 triplet", "1/8 dotted", "1/4" } },
            { "every",    "Every",     0, 4, 2, 2, U::choice, { "1 beat", "2 beats", "1 bar", "2 bars", "4 bars" } },
            { "amount",   "For the last", 0, 100, 25, 50, U::percent },
            { "fade",     "Fade",      0, 100, 0, 50, U::percent },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 4 },
        { "vinyl", "Vinyl", {
            { "crackle",  "Crackle",   0, 100, 35, 50, U::percent },
            { "hiss",     "Hiss",      0, 100, 20, 50, U::percent },
            { "warp",     "Warp",      0, 100, 25, 50, U::percent },
            { "wear",     "Wear",      0, 100, 40, 50, U::percent },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 4 },
        { "vocoder", "Vocoder", {
            { "note",     "Note",      24, 72, 48, 48, U::note },
            { "chord",    "Chord",     0, 4, 2, 2, U::choice, { "One note", "Fifth", "Minor", "Major", "Octaves" } },
            { "breath",   "Breath",    0, 100, 15, 50, U::percent },
            { "speed",    "Speed",     2, 200, 20, 30, U::ms },
            { "tone",     "Brightness", -100, 100, 20, 0, U::percent },
            { "output",   "Output",    -24, 24, 6, 0, U::dB },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 6 },
        { "autoTune", "Auto-tune", {
            { "tune",     "Tune",      0, 100, 100, 50, U::percent },
            { "speed",    "Speed",     0, 100, 100, 50, U::percent },
            { "key",      "Key",       0, 25, 0, 12.5f, U::choice, parts::tuneKeys },
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 3 },
        { "shaper", "Shaper", {
            { "mix",      "Mix",       0, 100, 100, 50, U::percent } }, 0 },
    } };
    return all[(size_t) type];
}

std::optional<EffectType> EffectInfo::fromKey (const juce::String& key)
{
    for (int i = 0; i < numEffectTypes; ++i)
        if (key == get ((EffectType) i).key)
            return (EffectType) i;

    return {};
}

const std::array<EffectGroup, 6>& EffectGroup::all()
{
    using E = EffectType;
    static const std::array<EffectGroup, 6> groups { {
        { "Tone",     { E::eq, E::threeBand, E::tilt, E::filter, E::exciter } },
        { "Dynamics", { E::compressor, E::multiband, E::limiter, E::gate, E::transient } },
        { "Dirt",     { E::saturator, E::distortion, E::bitcrusher, E::tape, E::clipper } },
        { "Space",    { E::reverb, E::convolver, E::delay, E::pingPong, E::shimmer } },
        { "Motion",   { E::shaper, E::chorus, E::flanger, E::phaser, E::tremolo, E::autoPan } },
        { "Weird",    { E::autoTune, E::pitchShift, E::ringMod, E::stutter, E::vinyl, E::vocoder } } } };
    return groups;
}

} // namespace deadbeat
