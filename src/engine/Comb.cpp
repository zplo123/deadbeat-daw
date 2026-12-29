#include "Comb.h"
#include <complex>

namespace deadbeat
{

Comb::Loop Comb::aim (Kind kind, double rate, float hz, float amount, float damping)
{
    Loop l;
    const auto isMinus = kind == minus;
    l.softness = 0.02f + 0.93f * juce::square (1.0f - damping) * (kind == string ? 0.75f : 1.0f);
    l.feedback = kind == string ? 0.80f + 0.197f * std::sqrt (amount) : kind == flange ? amount * 0.9f : 0.3f + amount * 0.68f;
    if (isMinus)
        l.feedback = -l.feedback;

    // Everything in the loop takes time at this frequency, which comes off the echo so it stays in tune
    const auto w = juce::MathConstants<float>::twoPi * hz / (float) rate, loss = 1.0f - l.softness;
    auto extra = std::atan2 (loss * std::sin (w), 1.0f - loss * std::cos (w)) / w;
    if (kind == metal)
        extra += (float) stages * (w + 2.0f * std::atan2 (stretch * std::sin (w), 1.0f - stretch * std::cos (w))) / w;
    l.delay = juce::jmax (1.0f, (float) rate / hz * (isMinus ? 0.5f : 1.0f) - extra);

    // The level stays about even as the peaks grow
    const auto f = std::abs (l.feedback);
    l.gain = kind == flange ? 0.05f + 0.55f * std::sqrt (1.0f - f * f) : kind == string ? 0.30f + 1.2f * (1.0f - f) : std::sqrt (1.0f - f * f) * 0.9f;
    return l;
}

void Comb::prepare (double sampleRate)
{
    rate = sampleRate;
    line.assign ((size_t) juce::nextPowerOfTwo ((int) (rate / 18.0) + 16) * 2, 0.0f);
    clear();
}

void Comb::clear()
{
    std::fill (line.begin(), line.end(), 0.0f);
    sides = {};
    fresh = true;
}

void Comb::run (Kind kind, float hz, float amount, float damping, float* left, float* right, int count)
{
    auto wanted = aim (kind, rate, hz, amount, damping);
    wanted.delay = juce::jmin (wanted.delay, (float) (line.size() / 2 - 4));
    if (std::exchange (fresh, false))
        now = wanted;
    const auto n = 1.0f / (float) count;
    const Loop step { (wanted.delay - now.delay) * n, (wanted.feedback - now.feedback) * n, (wanted.softness - now.softness) * n, (wanted.gain - now.gain) * n };
    const auto mask = (int) line.size() / 2 - 1;

    for (int i = 0; i < count; ++i)
    {
        const auto whole = (int) now.delay;
        const auto part = now.delay - (float) whole;
        float sound[] { left[i], right[i] };
        for (size_t s = 0; s < 2; ++s)
        {
            auto& side = sides[s];
            const auto past = [&] (int back) { return line[(size_t) ((write - back) & mask) * 2 + s]; };
            // Hermite between the four samples nearest, which keeps the highs that a straight line would lose
            const auto a = past (juce::jmax (1, whole - 1)), b = past (juce::jmax (1, whole)), c = past (whole + 1), d = past (whole + 2);
            const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
            auto echo = ((c3 * part + c2) * part + c1) * part + b;

            side.soft += now.softness * (echo - side.soft) + 1.0e-20f;
            echo = side.soft;
            if (kind == metal)
                for (auto& z : side.spread)
                {
                    const auto out = z - stretch * echo;
                    z = echo + stretch * out;
                    echo = out;
                }
            const auto made = sound[s] + now.feedback * echo;
            line[(size_t) (write & mask) * 2 + s] = limit (made);
            sound[s] = (kind == flange ? made + echo : made) * now.gain;
        }
        left[i] = sound[0];
        right[i] = sound[1];
        write = (write + 1) & mask;
        now.delay += step.delay;
        now.feedback += step.feedback;
        now.softness += step.softness;
        now.gain += step.gain;
    }
    now = wanted;
}

float Comb::getDb (Kind kind, float hz, float amount, float damping, float at)
{
    using Complex = std::complex<float>;
    constexpr auto rate = 48000.0;
    const auto l = aim (kind, rate, hz, amount, damping);
    const auto w = juce::MathConstants<float>::twoPi * at / (float) rate;
    const auto z = std::polar (1.0f, -w);
    auto echo = std::polar (1.0f, -w * l.delay) * l.softness / (1.0f - (1.0f - l.softness) * z);
    if (kind == metal)
        for (int i = 0; i < stages; ++i)
            echo *= (z - stretch) / (1.0f - stretch * z);
    const auto made = Complex (l.gain) / (1.0f - l.feedback * echo);
    return 20.0f * std::log10 (juce::jmax (1.0e-4f, std::abs (kind == flange ? made * (1.0f + echo) : made)));
}

} // namespace deadbeat
