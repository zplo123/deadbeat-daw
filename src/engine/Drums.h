#pragma once

#include "SoundShape.h"

namespace deadbeat
{

inline constexpr int numPads = 6;

// How one drum plays its sample. This is what a project saves.
struct PadSettings
{
    static constexpr double maxPitch = 24.0, maxFadeMs = 2000.0, minGainDb = -36.0, maxGainDb = 12.0;
    static constexpr double shortest = 0.002;   // the least that can be left between start and end
    static constexpr int maxCutGroup = 4;

    juce::String path;
    double start = 0.0, end = 1.0;   // fractions of the whole sample
    double pitch = 0.0;              // semitones
    double fadeMs = 0.0;             // fade-out before the end
    double gainDb = 0.0;
    bool reverse = false;
    bool cutsItself = true;          // a new hit stops this drum's last one, so they never overlap
    int cutGroup = 0;                // a hit also silences other drums in its group; 0 is none
    SoundShape shape;                // everything else that can be done to it, which makes a new sound to play

    bool operator== (const PadSettings&) const = default;

    // Back to playing the whole sound, for when a different sample is put on the pad
    void resetTrim()                      { start = 0.0; end = 1.0; fadeMs = 0.0; reverse = false; }

    bool isShaped() const                 { return ! shape.isPlain(); }
    HitShape getHit() const               { return { start, end, pitch, fadeMs, reverse, shape }; }
    PadSettings getRest() const;          // what's left to do to a sound that has been shaped already
    bool sameHit (const PadSettings&) const;   // whether shaping it would come to the same thing
};

struct Kit
{
    struct Pad { PadSettings settings; SamplePtr sample; };
    std::array<Pad, numPads> pads;
};

using KitPtr = std::shared_ptr<const Kit>;

// Plays samples. Everything here belongs to the audio thread.
//
// Kits and samples are shared pointers that the UI side also holds until nobody else does
// (see Engine::collectGarbage), so nothing is ever freed on the audio thread.
class SamplePlayer
{
public:
    void setSampleRate (double rate)    { sampleRate = rate; }
    void trigger (int pad, const SamplePtr&, const PadSettings&);
    void silenceAll();
    bool isBusy() const                 { return std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.remaining > 0; }); }
    // Adds each pad's sound to its own output
    struct Output { float* left; float* right; };
    void render (const std::array<Output, numPads>&, int start, int numSamples);

    // Adds everything to one output
    void render (float* left, float* right, int numSamples);

private:
    struct Voice
    {
        SamplePtr sample;
        double position = 0.0, increment = 0.0;
        int remaining = 0, fadeLength = 1, attack = 0, group = 0, pad = 0;
        float gain = 0.0f, level = 1.0f, levelStep = 0.0f;
        std::uint32_t age = 0;
    };

    void silence (Voice&) const;

    std::array<Voice, 32> voices;
    double sampleRate = 48000.0;
    std::uint32_t counter = 0;
};

} // namespace deadbeat
