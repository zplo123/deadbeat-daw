#pragma once

#include "EffectParts.h"

namespace deadbeat::parts
{

// Finds how long one cycle of a voice is, a few hundred times a second. This is the YIN method.
class VoicePitch
{
public:
    static constexpr double lowest = 65.0, highest = 1100.0;

    void allocate (double sampleRate)
    {
        rate = sampleRate;
        mono.allocate (0.08 * rate);

        // The search is done at about 12 kHz, then finished at the full rate
        factor = juce::jmax (1, juce::roundToInt (rate / 12000.0));
        const auto slowRate = rate / factor;
        window = (size_t) (0.025 * slowRate);
        maxLag = (size_t) std::ceil (slowRate / lowest);
        minLag = (size_t) (slowRate / highest);
        slow.allocate ((double) (window + maxLag + 8));
        recent.resize (juce::jmax (window + maxLag + 2, (size_t) (0.04 * rate) + 64));
        difference.resize (maxLag + 2);
    }

    void clear()
    {
        mono.clear();
        slow.clear();
        gathered = 0.0f;
        numGathered = 0;
    }

    void write (float in)
    {
        mono.write (in);
        gathered += in;
        if (++numGathered == factor)
        {
            slow.write (std::exchange (gathered, 0.0f) / (float) factor);
            numGathered = 0;
        }
    }

    // How much of the sound was compared to find a cycle this long, in samples
    size_t getSpan (size_t cycle) const    { return juce::jlimit ((size_t) (0.006 * rate), (size_t) (0.02 * rate), cycle * 2); }

    // One cycle, in samples, or 0 if it isn't a clear note. A note that's already going is given more benefit of the doubt.
    float find (bool alreadyGoing)
    {
        const auto length = window + maxLag + 1;
        for (size_t i = 0; i < length; ++i)
            recent[i] = slow.read (length - i);

        const auto* latest = recent.data() + length - window;
        auto energy = 0.0f;
        for (size_t j = 0; j < window; ++j)
            energy += latest[j] * latest[j];
        if (energy < 1.0e-7f * (float) window)
            return 0.0f;

        auto total = 0.0f;
        for (size_t lag = 1; lag <= maxLag + 1; ++lag)
        {
            const auto d = compare (latest, latest - lag, window);
            total += d;
            difference[lag] = total > 0.0f ? d * (float) lag / total : 1.0f;
        }

        // The first dip that's deep enough, rather than the deepest, which can be several cycles long
        auto best = minLag;
        for (auto lag = minLag; lag <= maxLag; ++lag)
        {
            if (difference[lag] < 0.12f)
            {
                best = lag;
                while (best < maxLag && difference[best + 1] < difference[best])
                    ++best;
                break;
            }
            if (difference[lag] < difference[best])
                best = lag;
        }
        if (difference[best] > (alreadyGoing ? 0.4f : 0.25f))
            return 0.0f;

        // Again at the full rate, just around there
        const auto around = (size_t) best * (size_t) factor, reach = (size_t) factor + 1;
        const auto span = getSpan (around);
        const auto full = juce::jmin (recent.size(), span + around + reach + 2);
        for (size_t i = 0; i < full; ++i)
            recent[i] = mono.read (full - i);
        const auto* now = recent.data() + full - span;
        const auto at = [&] (size_t lag) { return compare (now, now - lag, span); };
        auto closest = around > reach + 2 ? around - reach : (size_t) 2;
        auto least = at (closest);
        for (auto lag = closest + 1; lag <= around + reach; ++lag)
            if (const auto d = at (lag); d < least)
            {
                least = d;
                closest = lag;
            }
        const auto before = at (closest - 1), after = at (closest + 1), bend = before - 2.0f * least + after;
        return (float) closest + (bend > 0.0f ? juce::jlimit (-1.0f, 1.0f, 0.5f * (before - after) / bend) : 0.0f);
    }

private:
    static float compare (const float* a, const float* b, size_t count)
    {
        std::array<float, 4> sums {};
        size_t j = 0;
        for (; j + 4 <= count; j += 4)
            for (size_t k = 0; k < 4; ++k)
                sums[k] += (a[j + k] - b[j + k]) * (a[j + k] - b[j + k]);
        return sums[0] + sums[1] + sums[2] + sums[3];
    }

    double rate = 48000.0;
    Line mono, slow;
    std::vector<float> recent, difference;
    size_t window = 1, minLag = 1, maxLag = 1;
    int factor = 1, numGathered = 0;
    float gathered = 0.0f;
};

} // namespace deadbeat::parts
