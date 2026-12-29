#pragma once

#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace deadbeat
{

// A row of single-cycle waves to move through. Each one is kept at several levels of detail, so high notes can use one
// without the overtones that would fold back as noise. Never changed once made.
class Wavetable
{
public:
    static constexpr int sizeBits = 11, size = 1 << sizeBits, numLevels = 11, stride = size + 4, maxFrames = 256;

    // From one cycle after another, each this many samples long. Either every frame ends up about as loud as the next, or they keep
    // the differences they came with.
    // As grains, they're pieces of a sound of this pitch, which takes this many seconds to go through.
    Wavetable (const std::vector<float>& cycles, bool evenOut, float grainHz = 55.0f, float seconds = 0.0f);

    int getNumFrames() const                              { return numFrames; }        // always two or more
    const float* frame (int index, int level) const       { return data.data() + (size_t) (level * numFrames + index) * stride; }

    // The most detailed level that's safe, given how many samples of a cycle go by at a time (1 is a whole cycle)
    static int levelFor (float cyclesPerSample);

    float getGrainHz() const                              { return grainHz; }
    float getSeconds() const                              { return seconds; }
    bool isFromSound() const                              { return fromSound; }     // and so meant to be played as grains

    // What a string of grains from a frame has to be turned up by to be as loud as the frame itself, when this many start in the time
    // one of its cycles takes. How loud they are by themselves depends on which of its overtones the note happens to fall on.
    static float getGrainLength (float times)             { return juce::jmin (2.0f, 8.0f / times); }      // in cycles
    float getGrainGain (int index, float times) const;

private:
    static constexpr int grainSteps = 21;                 // half octaves, from an eighth to 128 times
    std::vector<float> grainGains;
    int numFrames;
    float grainHz, seconds;
    bool fromSound;
    std::vector<float> data;
};

using WavetablePtr = std::shared_ptr<const Wavetable>;

// The ones Deadbeat makes for itself.
class Wavetables
{
public:
    enum Table { due, pulse, fold, vowel, bell, junk, growl, yoy, metal, riddim, throat, machine, sub, numTables };   // sub holds a sine, a triangle and a square
    static constexpr int size = Wavetable::size, numFrames = 33;

    // Built the first time it's asked for, which takes a moment, so never do that on the audio thread.
    static const Wavetables& get();

    const WavetablePtr& operator[] (int table) const                  { return tables[(size_t) table]; }
    const float* frame (int table, int index, int level) const        { return tables[(size_t) table]->frame (index, level); }

private:
    Wavetables();
    std::vector<WavetablePtr> tables;
};

} // namespace deadbeat
