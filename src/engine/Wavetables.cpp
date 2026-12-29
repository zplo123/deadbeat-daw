#include "Wavetables.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>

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
            case Wavetables::machine:
            {
                const auto push = place * 5.0;
                return std::sin (turn * x + push * std::sin (turn * 2.0 * x) + 0.4 * push * std::sin (turn * 7.0 * x)) + 0.35 * std::tanh (4.0 * sine);
            }
            case Wavetables::sub:      return place < 0.25 ? sine : place < 0.75 ? 1.0 - 4.0 * std::abs (std::fmod (x + 0.75, 1.0) - 0.5) : square;
            default:                   return 0.0;
        }
    }
}

namespace
{
    // The growling ones are written as overtones of a low note, as that's where a throat or a metal pipe has its peaks.
    // Returns how loud one is.
    double overtone (int table, double place, int h)
    {
        const auto hz = h * 55.0;
        const auto peak = [hz] (double at, double wide) { return 1.0 / (1.0 + juce::square ((hz - at) / wide)); };
        const auto along = [place] (std::initializer_list<double> list)
        {
            const auto at = place * (double) (list.size() - 1);
            const auto i = juce::jmin ((int) list.size() - 2, (int) at);
            const auto part = at - i, smooth = part * part * (3.0 - 2.0 * part);
            return list.begin()[i] * (1.0 - smooth) + list.begin()[i + 1] * smooth;
        };
        const auto saw = 1.0 / h;

        switch (table)
        {
            case Wavetables::growl:     // oh, ah, eh, ah, wide and rough
                return saw * 0.25 + 1.0 / std::sqrt ((double) h) * (peak (along ({ 420, 620, 780, 560, 700 }), 110) + 0.7 * peak (along ({ 800, 1000, 1500, 1900, 1200 }), 170) + 0.45 * peak (along ({ 2300, 2500, 2900, 2600, 3400 }), 330));
            case Wavetables::yoy:       // ee, oo, oh, ee, thin and sharp
                return saw * 0.18 + 1.0 / std::pow (h, 0.35) * (peak (along ({ 290, 320, 560, 420, 300 }), 65) + 0.8 * peak (along ({ 2250, 850, 920, 1750, 2300 }), 110) + 0.4 * peak (along ({ 3000, 2250, 2500, 2700, 3100 }), 200));
            case Wavetables::metal:     // where a bar of metal rings, sliding upwards
            {
                double sum = 0.12 * saw;
                for (const auto ratio : { 2.0, 5.52, 10.8, 17.9, 26.6, 37.2, 49.6 })
                    sum += std::exp (-juce::square ((h - ratio * (0.8 + place * 1.1)) / (0.55 + ratio * 0.012))) / std::pow (ratio, 0.35);
                return sum;
            }
            case Wavetables::riddim:    // five sounds with a sudden change between them
                switch (juce::jmin (4, (int) (place * 5.0)))
                {
                    case 0:     return h % 2 == 1 ? 1.4 * saw : 0.0;
                    case 1:     return 1.6 * saw * std::abs (std::cos (juce::MathConstants<double>::pi * h / 3.0)) * (1.0 + 3.0 * peak (1300, 300));
                    case 2:     return saw * 0.3 + 0.6 * peak (700, 90) + 0.55 * peak (1150, 120) + 0.4 * peak (2700, 250);
                    case 3:     return 0.4 * saw + (h > 7 && h < 44 && h % 3 != 0 ? 0.16 : 0.0);
                    default:    return h % 4 == 1 ? 1.2 / std::sqrt ((double) h) : 0.12 * saw;
                }
            case Wavetables::throat:    // one overtone sung out over a drone
                return saw * 0.5 + 0.55 * std::exp (-juce::square ((h - along ({ 4, 9, 6, 14, 22 })) / 0.9)) + 0.2 * std::exp (-juce::square ((h - 2.0 * along ({ 4, 9, 6, 14, 22 })) / 1.4)) + 0.25 * peak (330, 90);
            default:
                return -1.0;            // not one of these
        }
    }

    // How hard each is pushed, which is what makes it growl
    float getPush (int table)    { return table == Wavetables::growl ? 2.2f : table == Wavetables::yoy ? 1.6f : table == Wavetables::riddim ? 1.5f : table == Wavetables::metal ? 1.2f : 0.9f; }
}

const Wavetables& Wavetables::get()
{
    static const Wavetables made;
    return made;
}

Wavetables::Wavetables()
{
    std::vector<float> cycles ((size_t) (numFrames * size)), work (size * 2);
    juce::dsp::FFT fft (Wavetable::sizeBits);
    for (int table = 0; table < numTables; ++table)
    {
        for (int index = 0; index < numFrames; ++index)
        {
            const auto place = index / (numFrames - 1.0);
            if (overtone (table, place, 1) < 0.0)
            {
                for (int i = 0; i < size; ++i)
                    cycles[(size_t) (index * size + i)] = (float) shape (table, place, (i + 0.5) / size);
                continue;
            }

            // The starts of its overtones are scattered the same way in every frame, so moving through them is smooth
            std::fill (work.begin(), work.end(), 0.0f);
            for (int h = 1; h < 400; ++h)
            {
                const auto part = std::polar (overtone (table, place, h), 0.35 * h * h / 40.0 - 1.5707963);
                work[(size_t) h * 2] = (float) part.real();
                work[(size_t) h * 2 + 1] = (float) part.imag();
                work[(size_t) (size - h) * 2] = (float) part.real();
                work[(size_t) (size - h) * 2 + 1] = (float) -part.imag();
            }
            fft.performRealOnlyInverseTransform (work.data());
            double power = 0.0;
            for (int i = 0; i < size; ++i)
                power += juce::square ((double) work[(size_t) i]);
            const auto push = getPush (table) / (float) std::sqrt (power / size + 1.0e-12);
            for (int i = 0; i < size; ++i)
                cycles[(size_t) (index * size + i)] = std::tanh (push * work[(size_t) i]);
        }
        tables.push_back (std::make_shared<Wavetable> (cycles, true));
    }
}

//==============================================================================
float Wavetable::getGrainGain (int index, float times) const
{
    const auto at = juce::jlimit (0.0f, grainSteps - 1.001f, 2.0f * std::log2 (juce::jmax (1.0e-3f, times)) + 6.0f);
    const auto* gains = grainGains.data() + index * grainSteps + (int) at;
    return gains[0] + (at - std::floor (at)) * (gains[1] - gains[0]);
}

Wavetable::Wavetable (const std::vector<float>& cycles, bool evenOut, float hz, float length) : grainHz (hz), seconds (length), fromSound (length > 0.0f)
{
    // A table with a single wave gets it twice, so there's always a next one to read
    const auto given = juce::jlimit (1, maxFrames, (int) (cycles.size() / size));
    numFrames = juce::jmax (2, given);
    if (seconds <= 0.0f)
        seconds = (float) numFrames / grainHz;
    data.resize ((size_t) (numLevels * numFrames) * stride);

    // How strongly a grain, faded in and out, still sounds this many overtones to the side, squared
    static const auto widths = []
    {
        std::array<float, 257> all {};
        for (size_t i = 0; i < all.size(); ++i)
        {
            const auto x = (double) i / 64.0, pi = juce::MathConstants<double>::pi;        // in grain lengths, up to 4
            const auto edge = 1.0 - x * x;
            const auto y = i == 0 ? 1.0 : std::abs (edge) < 1.0e-6 ? 0.5 : std::sin (pi * x) / (pi * x * edge);
            all[i] = (float) (y * y);
        }
        return all;
    }();
    grainGains.resize ((size_t) (numFrames * grainSteps));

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

        std::array<float, 400> strength {};                    // of each overtone
        auto most = 1.0e-12f;
        for (size_t h = 1; h < strength.size(); ++h)
            most += strength[h] = juce::square (spectrum[h * 2]) + juce::square (spectrum[h * 2 + 1]);
        for (int step = 0; step < grainSteps; ++step)
        {
            const auto times = 0.125f * std::exp2 ((float) step * 0.5f), cyclesLong = getGrainLength (times), reach = 3.9f / cyclesLong;
            float sum = 0.0f;
            for (int h = 1; h < (int) strength.size(); ++h)
                if (strength[(size_t) h] > most * 1.0e-6f)
                    for (int k = juce::jmax (1, (int) std::ceil (((float) h - reach) / times)); (float) k * times < (float) h + reach; ++k)
                        sum += strength[(size_t) h] * widths[(size_t) (std::abs ((float) k * times - (float) h) * cyclesLong * 64.0f)];
            grainGains[(size_t) (index * grainSteps + step)] = juce::jmin (4.5f, 1.0f / (times * cyclesLong * 0.5f * std::sqrt (sum / most) + 1.0e-6f));
        }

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
