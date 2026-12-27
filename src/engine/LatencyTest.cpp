#include "LatencyTest.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>

namespace deadbeat
{

LatencyTest::LatencyTest (double sampleRate) : rate (sampleRate)
{
    // A chirp has one sharp match however quiet or muffled it comes back
    const auto low = 800.0, high = juce::jmin (7000.0, rate * 0.4), seconds = 0.03;
    chirp.resize ((size_t) juce::roundToInt (seconds * rate));
    for (size_t i = 0; i < chirp.size(); ++i)
    {
        const auto t = (double) i / rate;
        const auto fade = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) chirp.size());
        chirp[i] = (float) (0.35 * fade * std::sin (juce::MathConstants<double>::twoPi * (low * t + (high - low) * t * t / (2.0 * seconds))));
    }

    // Uneven gaps, so an echo later than the longest delay can't pass for the next chirp's
    auto at = 0.3;
    for (const auto gap : { 0.65, 0.69, 0.73, 0.77, longest + 0.05 })
    {
        starts.push_back (juce::roundToInt (at * rate));
        at += gap;
    }
    length = juce::roundToInt (at * rate);
    for (auto& side : captured)
        side.resize ((size_t) length);
}

void LatencyTest::process (const std::array<const float*, 2>& heard, float* left, float* right, int numSamples)
{
    juce::FloatVectorOperations::clear (left, numSamples);
    const auto from = position.load();
    const auto count = juce::jmin (numSamples, length - from);
    for (size_t side = 0; side < heard.size() && count > 0; ++side)
        if (heard[side] != nullptr)
            std::copy_n (heard[side], count, captured[side].begin() + from);

    const auto size = (int) chirp.size();
    for (const auto start : starts)
        for (auto i = juce::jmax (from, start); i < juce::jmin (from + count, start + size); ++i)
            left[i - from] = chirp[(size_t) (i - start)];

    juce::FloatVectorOperations::copy (right, left, numSamples);
    position = from + juce::jmax (0, count);
}

std::optional<int> LatencyTest::findDelay() const
{
    if (! isDone())
        return {};

    const auto window = juce::roundToInt (longest * rate);
    const auto needed = window + (int) chirp.size();
    juce::dsp::FFT fft ((int) std::ceil (std::log2 ((double) needed)));
    const auto size = (size_t) fft.getSize();

    std::vector<float> pattern (size * 2), found (size * 2);
    std::copy (chirp.begin(), chirp.end(), pattern.begin());
    fft.performRealOnlyForwardTransform (pattern.data());

    std::optional<int> best;
    size_t mostAgreed = 2;                                     // it takes three of the five to trust it
    for (const auto& side : captured)
    {
        std::vector<int> delays;
        for (const auto start : starts)
        {
            // How well the chirp matches at every delay
            std::fill (found.begin(), found.end(), 0.0f);
            std::copy_n (side.begin() + start, juce::jmin (needed, length - start), found.begin());
            fft.performRealOnlyForwardTransform (found.data());
            auto* f = reinterpret_cast<std::complex<float>*> (found.data());
            const auto* p = reinterpret_cast<const std::complex<float>*> (pattern.data());
            for (size_t i = 0; i < size; ++i)
                f[i] *= std::conj (p[i]);
            fft.performRealOnlyInverseTransform (found.data());

            auto peak = 0.0f;
            auto energy = 0.0;
            for (int i = 0; i < window; ++i)
            {
                found[(size_t) i] = std::abs (found[(size_t) i]);
                peak = juce::jmax (peak, found[(size_t) i]);
                energy += juce::square ((double) found[(size_t) i]);
            }
            if (peak <= 0.0f || peak < 7.0 * std::sqrt (energy / window))
                continue;                                      // nothing stands out from the noise

            // The first strong match is the sound itself. Echoes off the walls come later, and can be louder.
            const auto first = (int) (std::find_if (found.begin(), found.begin() + window, [&] (float v) { return v >= 0.6f * peak; }) - found.begin());
            const auto last = juce::jmin (window, first + juce::jmax (2, juce::roundToInt (0.0004 * rate)));
            delays.push_back ((int) (std::max_element (found.begin() + first, found.begin() + last) - found.begin()));
        }
        if (delays.empty())
            continue;

        std::sort (delays.begin(), delays.end());
        const auto middle = delays[delays.size() / 2];
        const auto agreed = (size_t) std::count_if (delays.begin(), delays.end(), [&] (int d) { return std::abs (d - middle) <= 0.0015 * rate; });
        if (agreed > mostAgreed)
        {
            mostAgreed = agreed;
            best = middle;
        }
    }
    return best;
}

} // namespace deadbeat
