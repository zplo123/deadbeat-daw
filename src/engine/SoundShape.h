#pragma once

#include "EffectParam.h"
#include "Sample.h"

namespace deadbeat
{

using IsCancelled = std::function<bool()>;

// What can be done to a sound before it plays, for drums and recordings alike. These make new sounds and never touch the file.
struct SoundShape
{
    enum Param { fine, bend, bendTime, length,
                 attack, hold, decay, sustain, pan,
                 filter, cutoff, reso, filterEnv, filterTime,
                 lfo, lfoSpeed, lfoAmount,
                 boost, tone, ring, ringFreq, room, roomSize, delay,
                 normalize, count };
    enum Filter { filterOff, lowPass, highPass, bandPass };
    enum Lfo { lfoOff, toVolume, toPitch, toFilter };

    SoundShape();
    static const EffectParam& get (int param);

    float operator[] (int param) const    { return values[(size_t) param]; }
    float& operator[] (int param)         { return values[(size_t) param]; }
    bool isOn (int param) const           { return values[(size_t) param] > 0.5f; }
    bool isPlain() const;                                  // does nothing at all
    bool changesTone() const;                              // more than its pitch and its length

    juce::String getKey() const;                           // tells one from another
    juce::var toVar() const;                               // only what's been changed
    static SoundShape fromVar (const juce::var&);
    bool operator== (const SoundShape&) const = default;

    std::array<float, count> values;
};

// Reads between the samples of a sound, for playing it faster or slower. It takes out whatever would be too high to play back.
class Resampler
{
public:
    explicit Resampler (double fastest = 1.0);            // it's right up to this many times the speed
    float read (const float*, int length, double at) const;

private:
    static constexpr int places = 256;
    int half, taps;
    std::vector<float> weights;
};

// Plays it that many times as fast, pitch and all, as a tape would
SamplePtr resample (const SampleData&, double ratio, const IsCancelled& = {});
SamplePtr reverse (const SampleData&);

// Everything but pitch and length, which leaves the sound as long as it was
SamplePtr shapeTone (const SampleData&, const SoundShape&, const IsCancelled& = {});

// One hit of a drum, start to finish: trimmed, tuned, and shaped
struct HitShape
{
    double start = 0.0, end = 1.0, pitch = 0.0, fadeMs = 0.0;
    bool backwards = false;
    SoundShape shape;
};
SamplePtr shapeHit (const SampleData&, const HitShape&, const IsCancelled& = {});

} // namespace deadbeat
