#include "Wavetables.h"
#include <juce_dsp/juce_dsp.h>

namespace deadbeat
{

namespace
{
    // One cycle of a wave, where x and the place in the table both go from 0 to 1
    double shape (int table, double place, double x)
    {
        constexpr auto turn = juce::MathConstants<double>::twoPi;
        const auto sine = std::sin (turn * x), saw = 1.0 - 2.0 * x, square = x < 0.5 ? 1.0 : -1.0;
        const auto blend = [] (double a, double b, double amount) { return a + (b - a) * amount; };
        double sum = 0.0;

        switch (table)
        {
            case Wavetables::due:      return place < 0.5 ? blend (sine, saw, place * 2.0) : blend (saw, square, place * 2.0 - 1.0);
            case Wavetables::pulse:    return x < 0.5 - place * 0.46 ? 1.0 : -1.0;
            case Wavetables::fold:     return std::sin ((1.0 + place * 4.0) * turn * 0.25 * sine);
            case Wavetables::vowel:    return std::sin (turn * x * (2.0 + place * 9.0)) * std::exp (-3.2 * x) * (1.0 - std::pow (x, 10.0));
            case Wavetables::bell:     return sine + place * std::sin (turn * 3.0 * x) + place * place * std::sin (turn * 7.0 * x)
                                              + 0.7 * place * place * place * std::sin (turn * 11.0 * x);
            case Wavetables::junk:
                for (int h = 1; h < 28; ++h)
                    sum += std::sin (turn * h * x + h * h * 1.7) * std::abs (std::sin (h * 2.3 + place * 5.0)) / std::sqrt ((double) h);
                return sum;
            case Wavetables::sub:      return place < 0.25 ? sine : place < 0.75 ? 1.0 - 4.0 * std::abs (std::fmod (x + 0.75, 1.0) - 0.5) : square;
            default:                   return 0.0;
        }
    }
}

const Wavetables& Wavetables::get()
{
    static const Wavetables made;
    return made;
}

Wavetables::Wavetables()
{
    std::vector<float> cycles ((size_t) (numFrames * size));
    for (int table = 0; table < numTables; ++table)
    {
        for (int index = 0; index < numFrames; ++index)
            for (int i = 0; i < size; ++i)
                cycles[(size_t) (index * size + i)] = (float) shape (table, index / (numFrames - 1.0), (i + 0.5) / size);
        tables.push_back (std::make_shared<Wavetable> (cycles, true));
    }
}

//==============================================================================
Wavetable::Wavetable (const std::vector<float>& cycles, bool evenOut)
{
    // A table with a single wave gets it twice, so there's always a next one to read
    const auto given = juce::jlimit (1, maxFrames, (int) (cycles.size() / size));
    numFrames = juce::jmax (2, given);
    data.resize ((size_t) (numLevels * numFrames) * stride);

    juce::dsp::FFT fft (sizeBits);
    std::vector<float> spectrum (size * 2), work (size * 2);
    std::vector<double> loudness;
    std::vector<float> peaks;

    for (int index = 0; index < numFrames; ++index)
    {
        std::fill (spectrum.begin(), spectrum.end(), 0.0f);
        for (int i = 0; i < size; ++i)
            if (const auto at = (size_t) (juce::jmin (index, given - 1) * size + i); at < cycles.size() && std::isfinite (cycles[at]))
                spectrum[(size_t) i] = juce::jlimit (-100.0f, 100.0f, cycles[at]);
        fft.performRealOnlyForwardTransform (spectrum.data(), true);

        for (int level = 0; level < numLevels; ++level)
        {
            // Keeps the overtones this level has room for, and drops any constant offset
            std::fill (work.begin(), work.end(), 0.0f);
            const auto overtones = juce::jmin (size / 2 - 1, (size / 2) >> level);
            std::copy_n (spectrum.begin() + 2, overtones * 2, work.begin() + 2);
            for (int h = 1; h <= overtones; ++h)   // the inverse wants the mirrored half too
            {
                work[(size_t) (size - h) * 2] = work[(size_t) h * 2];
                work[(size_t) (size - h) * 2 + 1] = -work[(size_t) h * 2 + 1];
            }
            fft.performRealOnlyInverseTransform (work.data());

            if (level == 0)
            {
                double power = 0.0;
                float peak = 1.0e-6f;
                for (int i = 0; i < size; ++i)
                {
                    power += juce::square ((double) work[(size_t) i]);
                    peak = juce::jmax (peak, std::abs (work[(size_t) i]));
                }
                loudness.push_back (std::sqrt (power / size + 1.0e-12));
                peaks.push_back (peak);
            }

            auto* out = data.data() + (size_t) (level * numFrames + index) * stride;
            for (int i = 0; i < stride; ++i)
                out[i] = work[(size_t) (i % size)];   // a few samples past the end, for reading between samples
        }
    }

    // As loud as the rest of the synth, without going past full scale
    if (! evenOut)
    {
        std::fill (loudness.begin(), loudness.end(), *std::max_element (loudness.begin(), loudness.end()));
        std::fill (peaks.begin(), peaks.end(), *std::max_element (peaks.begin(), peaks.end()));
    }
    for (int index = 0; index < numFrames; ++index)
    {
        const auto volume = juce::jmin ((float) (0.5 / loudness[(size_t) index]), 1.0f / peaks[(size_t) index]);
        for (int level = 0; level < numLevels; ++level)
            juce::FloatVectorOperations::multiply (data.data() + (size_t) (level * numFrames + index) * stride, volume, stride);
    }
}

int Wavetable::levelFor (float cyclesPerSample)
{
    // Overtones may pass the highest frequency there is by a third, since those only fold back to where nobody hears them
    int level = 0;
    for (auto highest = cyclesPerSample * (float) (size / 2); highest > 0.66f && level < numLevels - 1; highest *= 0.5f)
        ++level;
    return level;
}

} // namespace deadbeat
