#pragma once

#include "EffectParam.h"
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace deadbeat
{

// A curve drawn by hand, from left to right over one turn, that moves something up and down.
struct ShaperWave
{
    struct Point
    {
        float x = 0.0f, y = 0.0f;
        float bend = 0.0f;                                // of the line after it, from -1 to 1. Above 0 it sags and then hurries.
        bool soft = false;                                // the lines level off as they reach it, in place of a corner
        bool operator== (const Point&) const = default;
    };
    static constexpr size_t maxPoints = 128;

    std::vector<Point> points { { 0.0f, 1.0f }, { 1.0f, 1.0f } };       // in order, from x = 0 to x = 1. Two in the same place make a step.

    double at (double x) const                            { size_t near = 0; return at (x, near); }
    double at (double x, size_t& near) const;               // quicker when asked about places in order. Start near at 0.
    static double between (const Point& a, const Point& b, double along);    // the height of the line from a to b, 0 to 1 of the way

    void sort();                                          // after moving points, with the ends put back at the edges
    void flipAcross();                                    // plays backwards
    void flipOver();                                      // upside down
    void faster();                                        // twice in the same time
    void stamp (float from, float to, std::vector<Point> inside);         // draws over one part, leaving the rest as it was
    float getMiddle() const;                              // its average height
    void shift (float by);                                // up or down, flattening against the edges
    void turn (float by);                                 // moves it along, and round to the other end
    bool operator== (const ShaperWave&) const = default;

    juce::var toVar() const;
    static ShaperWave fromVar (const juce::var&, const ShaperWave& fallback);
};

enum class ShaperKind { volume, time, filter, drive, crush, noise, pitch, swirl, reverb, pan, width };
inline constexpr int numShaperKinds = 11, maxShaperKnobs = 6;

// One frequency range of a shaper. With no splits, all of the sound is the middle one.
struct ShaperBand
{
    std::array<ShaperWave, 2> waves;                      // some kinds only use the first
    std::array<float, maxShaperKnobs> knobs {};           // see ShaperInfo
    float mix = 100.0f;                                   // percent

    // Louder sound pushes the first wave up, or down below 0
    float follow = 0.0f, attack = 5.0f, release = 150.0f, threshold = -36.0f;      // percent, ms, ms and dB
    bool operator== (const ShaperBand&) const = default;
};

struct ShaperUnit
{
    enum Restart { withSong, onHits, onKick };
    enum Band { low, middle, high };
    static constexpr float noLow = 20.0f, noHigh = 20000.0f;

    explicit ShaperUnit (ShaperKind);

    ShaperKind kind;
    bool on = true;
    int length = 9;                                       // of one turn, see shaperLengths
    int restart = withSong;
    bool once = false;                                    // stops at the end until something restarts it
    float smooth = 0.0f;                                  // percent
    float lowSplit = noLow, highSplit = noHigh;           // Hz. At those ends there's no such band.
    int solo = -1;                                        // or the only band to hear
    std::array<ShaperBand, 3> bands;

    bool hasLow() const                                   { return lowSplit > noLow + 0.5f; }
    bool hasHigh() const                                  { return highSplit < noHigh - 50.0f; }
    bool has (int band) const                             { return band == middle || (band == low ? hasLow() : hasHigh()); }
    double getBeats() const;
    bool operator== (const ShaperUnit&) const = default;
};

struct ShaperSettings
{
    std::vector<ShaperUnit> units;                        // in the order the sound goes through them, with no more than one of each kind

    const ShaperUnit* find (ShaperKind) const;
    ShaperUnit* find (ShaperKind k)                       { return const_cast<ShaperUnit*> (std::as_const (*this).find (k)); }

    struct Preset { const char* name; const char* says; };
    struct PresetGroup { const char* name; std::vector<Preset> presets; };
    static const std::vector<PresetGroup>& presets();
    static ShaperSettings fromPreset (const juce::String& name);        // empty if there's none called that

    juce::var toVar() const;
    static ShaperSettings fromVar (const juce::var&);     // of anything. What makes no sense is left out.
    bool operator== (const ShaperSettings&) const = default;
};

// How it's kept in an effect: never changed once made, so the audio thread can read it, but compared by what's in it
struct ShaperRack
{
    std::shared_ptr<const ShaperSettings> settings;

    const ShaperSettings& get() const;                    // an empty one if there's none
    void set (ShaperSettings s)                           { settings = std::make_shared<const ShaperSettings> (std::move (s)); }
    bool operator== (const ShaperRack& other) const       { return settings == other.settings || get() == other.get(); }
};

// Lengths a turn can be, in beats
struct ShaperLength { const char* name; double beats; };
const std::vector<ShaperLength>& shaperLengths();

// What there is to know about each kind
struct ShaperInfo
{
    struct Lane
    {
        const char* name;
        float rest;                                       // the height that leaves the sound alone, or nearly
        std::function<juce::String (float height)> format;
    };
    struct Shape { const char* name; ShaperWave wave; };

    const char* key;
    const char* name;
    const char* says;
    std::vector<Lane> lanes;
    std::vector<EffectParam> knobs;
    std::vector<Shape> shapes;                            // to start from. The first is what a new one gets.

    static const ShaperInfo& get (ShaperKind);
};

// What a running shaper is doing, for the picture behind the curve. Written on the audio thread and read on any.
struct ShaperScope
{
    static constexpr int size = 256;
    struct Unit
    {
        std::array<std::atomic<float>, size> in {}, out {};        // the loudest moment of each part of a turn
        std::atomic<float> place { -1.0f };                         // along the turn, or -1 if it isn't running
        std::array<std::atomic<float>, 6> heights {};               // where each lane is now, two for each band
    };
    std::array<Unit, numShaperKinds> units;

    void clear();
};

} // namespace deadbeat
