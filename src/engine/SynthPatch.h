#pragma once

#include "Effects.h"
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace deadbeat
{

// Everything on the synth that has a knob. Values are 0 to 1, and paramText() says what they mean.
namespace param
{
    enum Osc { pos, warp, unison, detune, width, pitch, level, perOsc };
    enum Filter { cutoff, reso, drive, follow, mix, perFilter };
    enum Env { attack, decay, sustain, release, perEnv };
    enum Lfo { rate, fadeIn, perLfo };

    inline constexpr int numOscs = 2, numFilters = 2, numEnvs = 3, numLfos = 4, numMacros = 4;
    constexpr int osc (int index, int which)       { return index * perOsc + which; }
    inline constexpr int sub = numOscs * perOsc, noise = sub + 2, filters = noise + 2, envs = filters + numFilters * perFilter,
                         lfos = envs + numEnvs * perEnv, macros = lfos + numLfos * perLfo, glide = macros + numMacros,
                         volume = glide + 1, wheel = volume + 1, grains = wheel + 1, count = grains + numOscs * 2;
    constexpr int filter (int index, int which)    { return filters + index * perFilter + which; }
    constexpr int env (int index, int which)       { return envs + index * perEnv + which; }
    constexpr int lfo (int index, int which)       { return lfos + index * perLfo + which; }
    constexpr int grainMotion (int osc)            { return grains + osc * 2; }         // for oscillators playing a graintable
    constexpr int grainShift (int osc)             { return grains + osc * 2 + 1; }
    constexpr bool isPitch (int p)                 { return p == osc (0, pitch) || p == osc (1, pitch) || p == sub; }
}

// Things that can move a knob
namespace source
{
    inline constexpr int envs = 0, lfos = envs + param::numEnvs, macros = lfos + param::numLfos, velocity = macros + param::numMacros,
                         wheel = velocity + 1, count = wheel + 1;
    constexpr bool isLfo (int s)    { return s >= lfos && s < macros; }
}

struct Choice { const char* key; const char* name; };
inline constexpr std::array<Choice, 12> waveChoices  { { { "due", "Past due" }, { "pulse", "Pulse" }, { "fold", "Folded" }, { "vowel", "Vowels" }, { "bell", "Bell" }, { "junk", "Scrap metal" },
                                                                 { "growl", "Growl" }, { "yoy", "Yoy" }, { "metal", "Metal" }, { "riddim", "Riddim" }, { "throat", "Throat" }, { "machine", "Machine" } } };
inline constexpr std::array<Choice, 7> warpChoices   { { { "none", "None" }, { "bend", "Bend" }, { "sync", "Sync" }, { "squeeze", "Squeeze" }, { "crush", "Crush" }, { "fm", "FM" }, { "grain", "Graintable" } } };
inline constexpr std::array<Choice, 4> routeChoices  { { { "1", "Filter 1" }, { "2", "Filter 2" }, { "both", "Both filters" }, { "none", "No filter" } } };
inline constexpr std::array<Choice, 3> subChoices    { { { "sine", "Sine" }, { "tri", "Triangle" }, { "square", "Square" } } };
inline constexpr std::array<Choice, 3> noiseChoices  { { { "hiss", "Hiss" }, { "vinyl", "Vinyl" }, { "rumble", "Rumble" } } };
inline constexpr std::array<Choice, 13> filterChoices { { { "low", "Low pass" }, { "low24", "Low pass 24" }, { "high", "High pass" }, { "band", "Band pass" }, { "notch", "Notch" }, { "comb", "Comb (old)" }, { "vowel", "Vowel" },
                                                                 { "comb+", "Comb +" }, { "comb-", "Comb -" }, { "flange", "Flanger comb" }, { "metal", "Metal comb" }, { "string", "String comb" }, { "throat", "Vowel comb" } } };

struct Wave          { enum { due, pulse, fold, vowel, bell, junk, growl, yoy, metal, riddim, throat, machine }; };
struct Warp          { enum { none, bend, sync, squeeze, crush, fm, grain }; };
struct Route         { enum { first, second, both, none }; };
struct NoiseType     { enum { hiss, vinyl, rumble }; };
struct FilterType    { enum { low, low24, high, band, notch, comb, vowel, combPlus, combMinus, combFlange, combMetal, combString, combVowel }; };

// A drawn, repeating shape
struct LfoShape
{
    struct Point
    {
        float x = 0.0f, y = 0.0f;
        bool operator== (const Point&) const = default;
    };
    static constexpr size_t maxPoints = 32;

    std::vector<Point> points { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } };   // in order, from x = 0 to x = 1
    bool smooth = true;
    bool perNote = false;                         // starts over with every note, instead of following the song

    float at (float x) const;
    bool operator== (const LfoShape&) const = default;
};

struct Link
{
    int source = 0, target = 0;
    float amount = 0.3f;                          // -1 to 1
    bool operator== (const Link&) const = default;
};

// One synth sound.
struct SynthPatch
{
    static constexpr size_t maxLinks = 48;
    enum Part { osc1, osc2, sub, noise, filter1, filter2, numParts };

    juce::String name { "Blank" };
    juce::String label;                                           // what the synth playing it was renamed to. Not part of a saved patch.
    std::array<float, param::count> values = initialValues();
    std::array<bool, numParts> on { true, false, false, false, true, false };
    std::array<int, param::numOscs> table {}, warp {}, route {};
    std::array<juce::String, param::numOscs> ownTable;            // one of yours, by its name in TableStore, in place of a built-in one
    std::array<int, param::numFilters> filter { FilterType::low24, FilterType::high };
    int subShape = 0, noiseType = 0;
    std::array<LfoShape, param::numLfos> lfos;
    std::array<juce::String, param::numMacros> macros { "Macro 1", "Macro 2", "Macro 3", "Macro 4" };
    bool mono = false;
    std::vector<Link> links;
    std::vector<EffectSettings> effects;                          // its own, which come before the ones on its track
    bool effectsOn = true;

    void renewEffects();                                          // new ids, for a copy that plays beside the one it's from

    static std::array<float, param::count> initialValues();
    static const std::vector<SynthPatch>& factory();              // Blank, then each group's in turn
    static const std::vector<struct PatchGroup>& groups();
    static const SynthPatch& factory (const juce::String& name);  // or Blank, if there's nothing called that

    static bool canLink (int source, int target);
    bool link (int source, int target, float amount = 0.3f);      // false if there's already one, or it makes no sense
    bool isLinked (int target) const;

    juce::String sourceName (int source) const;

    juce::var toVar() const;
    static SynthPatch fromVar (const juce::var&);                 // anything missing or damaged becomes the usual value

    bool operator== (const SynthPatch&) const = default;
};

// The sounds that come with Deadbeat, by kind
struct PatchGroup
{
    juce::String name;
    std::vector<SynthPatch> patches;
};
std::vector<PatchGroup> makePresets();

struct ParamInfo
{
    juce::String key, name, label;                // such as "o1.pos", "Position" and "Osc 1 position"
    float initial;
    static const ParamInfo& get (int param);
};

juce::String paramName (const SynthPatch&, int param);            // these two differ from ParamInfo for macros
juce::String paramLabel (const SynthPatch&, int param);
juce::String paramText (const SynthPatch&, int param, float value);
juce::String linkText (const Link&);                              // how much it moves the knob

// What the values mean
inline float toSeconds (float v)       { return 0.002f + v * v * v * 8.0f; }
inline float toHz (float v)            { return 20.0f * std::pow (1000.0f, v); }
inline constexpr float combTuned = 0.37220f;                       // the cutoff that has a comb in tune with the note, once it follows it fully
inline bool isNewComb (int filter)     { return filter >= FilterType::combPlus; }
inline bool isTunedComb (int filter)   { return isNewComb (filter) && filter != FilterType::combVowel; }
inline float toGrainSpeed (float v)    { return 4.0f * v * v; }          // 1 in the middle, and still at the bottom
inline float combDamping (int filter)  { return filter == FilterType::combString ? 0.30f : filter == FilterType::combMetal ? 0.22f : filter == FilterType::combFlange ? 0.05f : 0.12f; }
inline int toUnison (float v)          { return 1 + juce::roundToInt (v * 15.0f); }
inline float toBeats (float v)         { constexpr std::array<float, 9> beats { 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 0.125f };
                                         return beats[(size_t) juce::jlimit (0, 8, juce::roundToInt (v * 8.0f))]; }
float linkSemitones (float amount);    // for pitch, small amounts are fine and large ones are whole semitones
float envelopeFall (float x);          // the shape of a decay or release, from 1 to 0
float filterQ (float reso);
std::array<float, 3> vowelHz (float cutoff);
float filterDb (int type, float cutoff, float reso, float hz);    // for drawing

} // namespace deadbeat
