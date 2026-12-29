#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace deadbeat
{

// A short echo fed back into itself, which makes a row of peaks like a string or a pipe. The first peak is at the frequency it's
// tuned to, whichever kind it is. The synth's filters and the comb effect share it.
class Comb
{
public:
    enum Kind { plus, minus, flange, metal, string, numKinds };

    void prepare (double sampleRate);                      // allocates
    void clear();

    // Moves smoothly from the last settings to these. The amount and damping go from 0 to 1.
    void run (Kind, float hz, float amount, float damping, float* left, float* right, int count);

    // How loud it makes one frequency, for drawing
    static float getDb (Kind, float hz, float amount, float damping, float at);

private:
    static constexpr int stages = 4;
    static constexpr float stretch = -0.62f;

    struct Loop { float delay = 100.0f, feedback = 0.0f, softness = 1.0f, gain = 1.0f; };    // softness is how much of the echo gets through at once
    static Loop aim (Kind, double rate, float hz, float amount, float damping);

    // Only what's far too loud is touched, so a loop near its limit settles down instead of running away
    static float limit (float x)
    {
        const auto size = std::abs (x);
        return size < 2.5f ? x : std::copysign (2.5f + 2.5f * std::tanh ((size - 2.5f) * 0.4f), x);
    }

    struct Side { float soft = 0.0f; std::array<float, stages> spread {}; };

    double rate = 48000.0;
    std::vector<float> line;                               // left and right take turns
    std::array<Side, 2> sides;
    Loop now;
    int write = 0;
    bool fresh = true;
};

} // namespace deadbeat
