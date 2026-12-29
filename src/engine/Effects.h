#pragma once

#include "PeakMeter.h"
#include "Shaper.h"
#include <juce_dsp/juce_dsp.h>

namespace deadbeat
{

enum class EffectType { eq, compressor, saturator, delay, reverb, limiter,
                        threeBand, tilt, filter, exciter, multiband, gate, transient, distortion, bitcrusher, tape, clipper, convolver,
                        pingPong, shimmer, chorus, flanger, phaser, tremolo, autoPan, pitchShift, ringMod, stutter, vinyl, vocoder, autoTune, shaper, altarBoy, ott, dynamicEq, tonal, loudness, comb };
inline constexpr int numEffectTypes = 38, maxEffectParams = 84;

using EffectValues = std::array<float, maxEffectParams>;

struct EffectInfo
{
    const char* key;
    const char* name;
    std::vector<EffectParam> params;
    int mixParam = -1;    // which parameter is the dry/wet mix, if it has one

    static const EffectInfo& get (EffectType);
    static std::optional<EffectType> fromKey (const juce::String&);
};

// How the effects are listed on screen.
struct EffectGroup
{
    const char* name;
    std::vector<EffectType> types;
    static const std::vector<EffectGroup>& all();
};

struct SoundScope;
struct LoudnessScope;

// One effect on a track, as the project stores it.
struct EffectSettings
{
    explicit EffectSettings (EffectType);
    EffectSettings (EffectType, std::initializer_list<std::pair<int, float>> changes);

    EffectType type;
    bool on = true;
    EffectValues values {};
    ShaperRack rack;      // only for the shaper
    juce::String text;    // only for the tonal balance: the name of its target
    std::uint32_t id;     // unique while Deadbeat is running, and not saved

    static std::uint32_t newId();
    bool operator== (const EffectSettings&) const = default;
};

// Delays a stereo signal by a whole number of samples, up to a fixed limit.
class StereoDelayLine
{
public:
    void allocate (int maxDelay);
    void clear();
    void forget();                 // just what's still to come out, which is quicker
    void setDelay (int samples)    { delay = juce::jlimit (0, mask, samples); }
    void process (float* left, float* right, int numSamples);

private:
    std::vector<float> buffer[2];
    int mask = 0, position = 0, delay = 0;
};

// One running effect. Created and prepared on the message thread; the rest belongs to the audio thread.
// This class handles smoothing, dry/wet mixing, clickless on and off, and sleeping when silent.
class Effect
{
public:
    // A live one is for hearing yourself: where an effect has a quicker way of working, it uses that
    static std::shared_ptr<Effect> create (EffectType, double sampleRate, bool live = false);
    static std::shared_ptr<Effect> create (const EffectSettings&, double sampleRate, bool live = false);     // for the few that are made differently by how they're set
    virtual ~Effect() = default;

    void prepare (double sampleRate);
    void process (float* left, float* right, int numSamples, const EffectValues& target, bool on, double bpm, double beat = -1.0);

    // Only the shaper does anything with these. Making room is for the message thread, before the settings reach the audio thread.
    virtual void makeRoom (const ShaperSettings&) {}
    virtual void hitKick (int /*samplesFromNow*/) {}
    virtual const ShaperScope* getScope() const    { return nullptr; }
    virtual const SoundScope* getSound() const     { return nullptr; }
    virtual const LoudnessScope* getLoudness() const    { return nullptr; }
    virtual bool fits (const EffectValues&) const  { return true; }         // or whether a new one has to be made for these

    void reset()              { clear(); dryDelay.forget(); quietFor = 1.0e9; }     // forgets any echo or tail, on the audio thread

    int getLatency() const    { return latency; }
    bool isIdle() const       { return idle; }     // fully faded out, so it can be removed without a click

    const EffectType type;
    int songKey = 0xfff;                           // the notes of the song's key, with C as the first bit. Set by the audio thread.
    float playedNote = -1.0f;                      // the last one played, on a synth's own track. Otherwise -1.
    const ShaperSettings* shaper = nullptr;        // likewise, and only good until process() is done
    PeakMeter reduction;                           // dB of gain a dynamics effect is taking away

protected:
    static constexpr int sliceSize = 32;

    explicit Effect (EffectType t) : type (t) {}

    virtual void allocate() {}                     // message thread: the sample rate is known
    virtual void clear() {}                        // forget past sound, without allocating
    virtual void update() {}                       // `values` changed
    virtual void rest (int /*numSamples*/, double /*beatsPerSample*/) {}      // time went by without anything to do
    virtual void run (float* left, float* right, int numSamples) = 0;   // replaces the sound with the wet sound

    double rate = 48000.0, tempo = 120.0;
    double songBeat = -1.0;                        // where the song is, or -1 if it's stopped
    EffectValues values {};
    int latency = 0;
    bool isLive = false;
    double tailSeconds = 1.0;                      // longest gap that can fall between two echoes

private:
    bool smooth (const EffectValues& target, int numSamples);

    StereoDelayLine dryDelay;
    std::atomic<bool> idle { true };
    bool fresh = true;
    float presence = 0.0f, wet = 0.0f;             // on/off fade, and that times the mix
    double quietFor = 0.0;
};

// The equalizer's response, shared with the curve on screen.
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double getMagnitude (double frequency, double sampleRate) const;
};

using EqFilters = std::array<Biquad, 8>;
EqFilters designEq (const EffectValues&, double sampleRate);

namespace eq    // parameter numbers
{
    enum { lowCut, lowFreq, lowGain, freq1, gain1, q1, freq2, gain2, q2, highFreq, highGain, highCut };
    inline constexpr float lowCutOff = 20.0f, highCutOff = 20000.0f;   // cuts do nothing at these ends
}

} // namespace deadbeat
