#pragma once

#include "SynthPatch.h"
#include "Wavetables.h"
#include "Comb.h"
#include <atomic>
#include <emmintrin.h>
#include <memory>

#if JUCE_MSVC
 #pragma warning (push)
 #pragma warning (disable : 4324)   // some structs grow a little so the processor can read them faster
#endif

namespace deadbeat
{

// A patch, worked out for the audio thread. Never changed once made.
struct SynthPlan
{
    static constexpr int lfoSize = 512;
    struct Move { int source, target; float amount; bool bothWays; };

    explicit SynthPlan (const SynthPatch&);

    std::array<float, param::count> values;
    std::vector<Move> moves;
    std::array<bool, SynthPatch::numParts> on;
    std::array<WavetablePtr, param::numOscs> table;
    std::array<int, param::numOscs> warp, route;
    std::array<int, param::numFilters> filter;
    int subShape, noiseType;
    bool mono;
    std::array<std::array<float, lfoSize + 1>, param::numLfos> lfos;
    std::array<bool, param::numLfos> lfoPerNote, lfoUsed {};
    std::array<bool, param::numEnvs> envUsed { true, false, false };
};

using SynthPlanPtr = std::shared_ptr<const SynthPlan>;

// What an oscillator plays: one of your tables, or a built-in one if there's none or it's missing
WavetablePtr findTable (const SynthPatch&, int osc);

// Where a warp makes a wave read from, both from 0 to 1. For drawing.
float warpedTime (int type, float time, float amount);

// What the newest note is doing, for the screen to show.
struct SynthScope
{
    std::atomic<bool> sounding { false };
    std::array<std::atomic<float>, param::count> values {};          // where the links have moved each knob
    std::array<std::atomic<float>, param::numEnvs> envs {};          // 0 to 4: attack, decay, sustain, release, with the way through each
    std::array<std::atomic<float>, param::numLfos> lfos {};          // 0 to 1
    std::array<std::atomic<std::uint64_t>, 2> held {};               // a bit for each pitch
};

// Plays one patch. Everything here but the scope belongs to the audio thread.
class Synth
{
public:
    static constexpr int maxVoices = 16, maxUnison = 16;

    SynthScope scope;

    void prepare (double sampleRate);                                // allocates, so not on the audio thread
    void setPlan (const SynthPlanPtr&);
    const SynthPlanPtr& getPlan() const                              { return plan; }

    // A note ends after a number of steps, counted by step(), or a number of samples. With neither, it's held until releaseKeys().
    void start (int pitch, int volume, int steps, int samples);
    void step();
    void releaseAll();                                               // the song's notes, but not held keys
    void releaseKeys();
    void releaseKey (int pitch);
    void silence();                                                  // at once, without dying down
    float getNote() const                                            { return lastNote; }      // the newest one, wherever it's slid or bent to. -1 before any.
    bool isBusy() const;                                             // whether render() would make a sound
    void rest (int numSamples, double bpm);                          // instead of render(), when it isn't

    // Automation, until the next clearMoves(), and what a MIDI keyboard's wheels do
    void clearMoves()                                                { moved.fill (-1.0f); }
    void move (int param, float value)                               { moved[(size_t) param] = value; }
    void setWheel (float value)                                      { handWheel = value; }
    void setBend (float semitones)                                   { wheelBend = semitones; }

    void setBeat (double newBeat)                                    { beat = newBeat; }
    void render (float* left, float* right, int numSamples, double bpm);   // adds to what's there

private:
    static constexpr int block = 32, padded = block * 2 + 4;         // how often knobs are worked out, and room for that at double rate
    static constexpr int numWaves = param::numOscs + 1;              // the last one is the sub
    using Buffer = std::array<float, padded>;
    struct alignas (16) Stereo { Buffer left, right; };

    struct Note { int pitch = 0; float velocity = 0.0f; int steps = 0, samples = 0; std::uint32_t id = 0; };

    struct Envelope
    {
        enum Stage { attack, decay, sustain, release, done };
        int stage = done;
        float along = 0.0f, level = 0.0f, from = 0.0f;

        void start()    { stage = attack; along = 0.0f; from = level; }
        void let()      { if (stage < release) { stage = release; along = 0.0f; from = level; } }
        void advance (float seconds, const float* settings);
    };

    struct WaveState
    {
        std::array<std::uint32_t, maxUnison> phase, step;
        int numRunning = 0;                                          // how many have a step from last time
        bool twice = false;                                          // whether it was at double rate
        float place, warp, level;
        __m128 halving[3][2];                                        // memories for coming back down from double rate
    };

    // An oscillator playing a graintable. Each cycle of the note lets go another short piece of the sound, which plays at its own
    // speed, so the pitch, the tone and how fast it moves through the table have nothing to do with each other.
    struct Grain { float time, length, volume, blend; int frame; };          // time and length are in cycles of the table
    struct GrainState
    {
        static constexpr int most = 10;
        std::array<std::array<Grain, most>, maxUnison> grains;
        std::array<int, maxUnison> count {};
        float moved = 0.0f;                                          // how far through the table it's gone, there and back being 2
        bool running = false;
    };

    struct alignas (16) FilterState
    {
        struct Stage { __m128 z1, z2, a1, a2, a3, band; };           // memories, then settings, with left and right side by side
        Stage stages[3];
        __m128 made;                                                 // the last sample out of the first stage
        float lastLeft, lastRight, delay, feedback, drive, mix;
        int type, write;
        bool fresh;
    };

    struct alignas (16) Voice
    {
        bool active = false, held = false, cut = false;
        Note note;
        std::uint32_t age = 0;
        float pitch = 0.0f, slide = 0.0f, gain = 0.0f, noiseLevel = 0.0f;
        std::array<float, param::count> values;
        std::array<float, 3> bend;                                   // semitones from links, for each wave
        std::array<Envelope, param::numEnvs> envs;
        std::array<float, param::numLfos> lfoPhase;
        float seconds = 0.0f;
        std::array<WaveState, numWaves> waves;
        std::array<FilterState, param::numFilters> filters;
        std::array<float, 4> noise;                                  // memories for the noise's own filters
        std::array<std::vector<float>, param::numFilters> combs;     // for the old kind
        std::array<Comb, param::numFilters> tuned;
        std::array<GrainState, param::numOscs> grains;
    };

    Voice& findVoice();
    void play (const Note&);
    void begin (Voice&, bool fresh);
    void letGo (Voice&);
    static void clearComb (Voice&, size_t filter);
    void endNote (size_t index);
    void advance (Voice&, int numSamples, double bpm);
    void work (Voice&);
    void renderVoice (Voice&, float* left, float* right, int numSamples, double bpm);
    void renderWave (Voice&, int index, const Wavetable&, int warp, float level, float& lastLevel, Stereo* const* outs, int numOuts, int numSamples);
    void renderGrains (Voice&, int index, const Wavetable&, float level, float& lastLevel, Stereo* const* outs, int numOuts, int numSamples);
    void renderNoise (Voice&, Stereo& out, int numSamples);
    void renderFilter (Voice&, int index, Stereo& in, Stereo& out, int numSamples);
    void report();
    float getTarget (int param) const;
    void setAll();
    float random()    { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (int) seed * (1.0f / 2147483648.0f); }

    SynthPlanPtr plan;
    std::array<float, param::count> values {};                       // the plan's, but gliding when a knob is turned
    std::array<float, param::count> moved = [] { std::array<float, param::count> none; none.fill (-1.0f); return none; }();
    float handWheel = -1.0f, wheelBend = 0.0f, lastNote = -1.0f;
    std::vector<Voice> voices;
    std::array<Note, 64> notes;                                      // those still held, oldest first
    size_t numNotes = 0;
    double rate = 48000.0, beat = 0.0;
    float lastPitch = -1.0f;
    std::uint32_t counter = 0, seed = 0x9e3779b9;
};

} // namespace deadbeat

#if JUCE_MSVC
 #pragma warning (pop)
#endif
