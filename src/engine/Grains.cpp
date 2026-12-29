#include "Grains.h"
#include <numeric>

namespace deadbeat
{

namespace
{
    float readAt (const float* sound, int count, double at)
    {
        const auto i = (int) at;
        if (i < 0 || i + 1 >= count)
            return 0.0f;
        return sound[i] + (sound[i + 1] - sound[i]) * (float) (at - i);
    }

    // How alike two stretches of a sound are, from -1 to 1
    double compare (const float* sound, int count, double a, double b, double length, int points)
    {
        double both = 0.0, one = 1.0e-9, two = 1.0e-9;
        for (int i = 0; i < points; ++i)
        {
            const auto along = length * i / points;
            const auto x = (double) readAt (sound, count, a + along), y = (double) readAt (sound, count, b + along);
            both += x * y;
            one += x * x;
            two += y * y;
        }
        return both / std::sqrt (one * two);
    }
}

double findPitch (const float* sound, int count, double rate)
{
    // YIN: the first length of time after which the sound all but repeats itself
    const auto longest = (int) (rate / 32.0), shortest = juce::jmax (2, (int) (rate / 1200.0)), window = longest;
    if (count < window + longest + 2)
        return 0.0;
    std::vector<double> difference ((size_t) longest + 1, 1.0);
    double sum = 0.0, power = 0.0;
    for (int i = 0; i < window; ++i)
        power += (double) sound[i] * sound[i];
    if (power / window < 1.0e-7)
        return 0.0;
    for (int lag = 1; lag <= longest; ++lag)
    {
        double d = 0.0;
        for (int i = 0; i < window; i += 2)
            d += juce::square ((double) sound[i] - sound[i + lag]);
        sum += d;
        difference[(size_t) lag] = sum > 0.0 ? d * lag / sum : 1.0;
    }
    for (int lag = shortest; lag < longest; ++lag)
        if (difference[(size_t) lag] < 0.18)
        {
            while (lag + 1 < longest && difference[(size_t) lag + 1] < difference[(size_t) lag])
                ++lag;
            const auto before = difference[(size_t) lag - 1], here = difference[(size_t) lag], after = difference[(size_t) lag + 1];
            const auto curve = before - 2.0 * here + after;
            return rate / (lag + (curve > 0.0 ? 0.5 * (before - after) / curve : 0.0));
        }
    return 0.0;
}

WavetablePtr makeGrains (const float* sound, int count, double rate)
{
    // Without the silence round it, and no longer than there's any use for
    count = juce::jmin (count, (int) (30.0 * rate));
    auto peak = 0.0f;
    for (int i = 0; i < count; ++i)
        peak = juce::jmax (peak, std::abs (sound[i]));
    if (peak < 1.0e-4f)
        return nullptr;
    int first = 0, last = count;
    while (std::abs (sound[first]) < peak * 0.01f)
        ++first;
    while (std::abs (sound[last - 1]) < peak * 0.01f)
        --last;
    sound += first;
    count = last - first;

    // The middle one of the pitches it has along the way
    std::vector<double> found;
    constexpr int looks = 24;
    const auto needed = (int) (rate / 16.0) + 4;
    for (int i = 0; i < looks && count > needed; ++i)
        if (const auto hz = findPitch (sound + (std::int64_t) (count - needed) * i / (looks - 1), needed, rate); hz > 0.0)
            found.push_back (hz);
    const auto isPitched = found.size() >= (size_t) looks / 4;
    auto usual = 80.0;
    if (isPitched)
    {
        std::nth_element (found.begin(), found.begin() + (std::ptrdiff_t) found.size() / 2, found.end());
        usual = found[found.size() / 2];
    }
    const auto period = rate / usual, room = count - 3.0 * period;
    if (room < 0.0)
        return nullptr;

    const auto frames = juce::jlimit (2, 256, (int) (room / period));
    std::vector<float> cycles;
    cycles.reserve ((size_t) frames * Wavetable::size);
    auto lastStart = -1.0, length = period;
    for (int f = 0; f < frames; ++f)
    {
        const auto near = room * f / (frames - 1);

        // Its pitch may wander, so the length is measured again near what it was
        if (isPitched)
        {
            auto best = -2.0;
            auto bestLength = period;
            for (auto l = period * 0.84; l <= period * 1.19; l *= 1.004)
                if (const auto alike = compare (sound, count, near, near + l, l, 96) - 0.15 * std::abs (l / length - 1.0); alike > best)
                {
                    best = alike;
                    bestLength = l;
                }
            length = best > 0.5 ? bestLength : period;
        }

        // Started where it lines up with the one before
        auto start = near;
        if (lastStart >= 0.0)
        {
            auto best = -2.0;
            for (int i = 0; i < 64; ++i)
                if (const auto at = near + length * i / 64.0; at + 2.0 * length < count)
                    if (const auto alike = compare (sound, count, lastStart, at, length, 128); alike > best)
                    {
                        best = alike;
                        start = at;
                    }
        }
        lastStart = start;

        // One cycle, fading into the one after it so it can go round and round
        for (int i = 0; i < Wavetable::size; ++i)
        {
            const auto x = (double) i / Wavetable::size;
            const auto fade = (float) (x * x * (3.0 - 2.0 * x));
            const auto a = readAt (sound, count, start + x * length), b = readAt (sound, count, start + (x + 1.0) * length);
            cycles.push_back (b + (a - b) * fade);
        }
    }

    return std::make_shared<Wavetable> (cycles, false, (float) usual, (float) (count / rate));
}

} // namespace deadbeat
