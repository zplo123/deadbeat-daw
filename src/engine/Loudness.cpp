#include "Loudness.h"

namespace deadbeat
{

using namespace parts;

//==============================================================================
TruePeak::TruePeak()
{
    // A sinc for each quarter of the way between two samples, under a Kaiser window
    const auto bessel = [] (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
            sum += term *= (x * 0.5 / k) * (x * 0.5 / k);
        return sum;
    };
    constexpr double beta = 7.0, half = taps * 0.5;
    for (size_t p = 0; p < phases; ++p)
    {
        const auto between = (double) (p + 1) / (phases + 1);
        double sum = 0.0;
        std::array<double, taps> h;
        for (size_t i = 0; i < taps; ++i)
        {
            const auto x = (double) i - (half - 1.0) - between;                       // the two in the middle are either side of it
            h[i] = std::sin (pi * x) / (pi * x) * bessel (beta * std::sqrt (juce::jmax (0.0, 1.0 - x * x / (half * half)))) / bessel (beta);
            sum += h[i];
        }
        for (size_t i = 0; i < taps; ++i)
            filters[p][i] = (float) (h[i] / sum);
    }
}

float TruePeak::next (float in)
{
    past[at] = past[at + taps] = in;
    at = (at + 1) % taps;
    const auto* oldest = past.data() + at;
    auto most = std::abs (oldest[taps / 2 - 1]);
    for (const auto& f : filters)
    {
        auto sum = 0.0f;
        for (size_t i = 0; i < taps; ++i)
            sum += f[i] * oldest[i];
        most = juce::jmax (most, std::abs (sum));
    }
    return most;
}

//==============================================================================
void LoudnessMeter::prepare (double sampleRate)
{
    rate = sampleRate;
    blockSize = juce::roundToInt (rate * 0.1);
    weight.prepare (rate);
    reset();
}

void LoudnessMeter::reset()
{
    weight.clear();
    for (auto& p : peaks)
        p.clear();
    now = {};
    power = 0.0;
    blockPeak = 0.0f;
    filled = 0;
    blocks = {};
    blockPeaks = {};
    numBlocks = 0;
    spread = shortSpread = {};
    energy = shortEnergy = {};
}

bool LoudnessMeter::add (const float* left, const float* right, int count)
{
    auto isNew = false;
    while (count > 0)
    {
        const auto n = juce::jmin (count, blockSize - filled);
        power += weight.add (left, right, n);
        for (int i = 0; i < n; ++i)
            blockPeak = juce::jmax (blockPeak, peaks[0].next (left[i]), peaks[1].next (right[i]));
        left += n;
        right += n;
        count -= n;
        filled += n;
        if (filled == blockSize)
        {
            finishBlock();
            isNew = true;
        }
    }
    return isNew;
}

void LoudnessMeter::finishBlock()
{
    const auto at = (size_t) (numBlocks++ % (std::int64_t) blocks.size());
    blocks[at] = power / blockSize;
    blockPeaks[at] = blockPeak;
    now.peak = juce::Decibels::gainToDecibels (blockPeak, nothing);
    power = 0.0;
    blockPeak = 0.0f;
    filled = 0;

    const auto average = [&] (size_t n)
    {
        double sum = 0.0;
        for (size_t i = 0; i < n; ++i)
            sum += blocks[(at + blocks.size() - i) % blocks.size()];
        return sum / (double) n;
    };
    const auto place = [] (double lufs) { return juce::jlimit (0, bins - 1, (int) ((lufs + 70.0) * 10.0)); };
    const auto count = [&] (double mean, std::array<int, bins>& numbers, std::array<double, bins>& sums)
    {
        const auto lufs = KWeight::toLufs (mean);
        if (lufs > -70.0)                                                             // quieter than that is never counted
        {
            const auto bin = (size_t) place (lufs);
            ++numbers[bin];
            sums[bin] += mean;
        }
        return (float) lufs;
    };
    // The level of everything louder than so far under the level of all of it
    const auto getGate = [&] (const std::array<int, bins>& numbers, const std::array<double, bins>& sums, double under)
    {
        double sum = 0.0;
        std::int64_t n = 0;
        for (size_t i = 0; i < bins; ++i)
        {
            sum += sums[i];
            n += numbers[i];
        }
        return n == 0 ? bins : place (KWeight::toLufs (sum / (double) n) - under);
    };

    if (numBlocks >= 4)
    {
        now.momentary = count (average (4), spread, energy);
        now.maxMomentary = juce::jmax (now.maxMomentary, now.momentary);
        double sum = 0.0;
        std::int64_t n = 0;
        for (auto i = (size_t) getGate (spread, energy, 10.0); i < bins; ++i)
        {
            sum += energy[i];
            n += spread[i];
        }
        now.integrated = n > 0 ? (float) KWeight::toLufs (sum / (double) n) : nothing;
    }
    if (numBlocks >= (std::int64_t) blocks.size())
    {
        now.shortTerm = count (average (blocks.size()), shortSpread, shortEnergy);
        now.maxShort = juce::jmax (now.maxShort, now.shortTerm);
        const auto gate = (size_t) getGate (shortSpread, shortEnergy, 20.0);
        const auto n = std::accumulate (shortSpread.begin() + (std::ptrdiff_t) juce::jmin (gate, (size_t) bins), shortSpread.end(), (std::int64_t) 0);
        const auto find = [&] (double part)
        {
            auto left = (std::int64_t) ((double) (n - 1) * part + 0.5);
            for (auto i = gate; i < bins; ++i)
                if ((left -= shortSpread[i]) < 0)
                    return (float) i * 0.1f;
            return 0.0f;
        };
        now.range = n > 0 ? find (0.95) - find (0.10) : 0.0f;
    }
    now.peakLately = juce::Decibels::gainToDecibels (*std::max_element (blockPeaks.begin(), blockPeaks.end()), nothing);
    now.maxPeak = juce::jmax (now.maxPeak, now.peak);
}

//==============================================================================
LoudnessMeter::Reading LoudnessScope::get() const
{
    std::array<float, 9> r;
    for (size_t i = 0; i < r.size(); ++i)
        r[i] = reading[i].load (std::memory_order_relaxed);
    return { r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8] };
}

void LoudnessScope::set (const LoudnessMeter::Reading& r)
{
    const std::array<float, 9> all { r.momentary, r.shortTerm, r.integrated, r.range, r.peak, r.peakLately, r.maxMomentary, r.maxShort, r.maxPeak };
    for (size_t i = 0; i < all.size(); ++i)
        reading[i].store (all[i], std::memory_order_relaxed);
}

// What each service turns music to, as they've said. They change these now and then.
const std::vector<loud::Target>& loud::targets()
{
    static const std::vector<Target> all { { "Spotify", -14, -1 }, { "Spotify Loud", -11, -2 }, { "YouTube", -14, -1 }, { "Apple Music", -16, -1 }, { "Tidal", -14, -1 },
                                           { "Amazon Music", -14, -2 }, { "Deezer", -15, -1 }, { "TV (EBU R 128)", -23, -1 }, { "TV (ATSC A/85)", -24, -2 }, { "My own", -9, -1 } };
    return all;
}

loud::Target loud::getTarget (const EffectValues& v)
{
    auto t = targets()[(size_t) juce::jlimit (0, (int) targets().size() - 1, juce::roundToInt (v[target]))];
    if (&t.name[0] == &targets().back().name[0])
        return { t.name, v[level], v[ceiling] };
    return t;
}

//==============================================================================
namespace
{
    // Only listens. The sound goes through untouched.
    class Loudness final : public Effect
    {
    public:
        Loudness() : Effect (EffectType::loudness) {}
        const LoudnessScope* getLoudness() const override    { return isLive ? nullptr : &scope; }

    private:
        void allocate() override                             { meter.prepare (rate); }

        void startOver()
        {
            meter.reset();
            scope.set (meter.get());
            scope.count = 0;
            for (auto& s : scope.spread)
                s.store (0, std::memory_order_relaxed);
        }

        void rest (int, double) override                     { listen(); }

        // Starting the song is starting over, unless it's been told not to
        void listen()
        {
            const auto playing = songBeat >= 0.0;
            if (scope.wantsReset.exchange (false) || (playing && ! wasPlaying && values[loud::restart] > 0.5f))
                startOver();
            wasPlaying = playing;
        }

        void run (float* left, float* right, int count) override
        {
            if (isLive)
                return;
            listen();
            if (! meter.add (left, right, count))
                return;
            const auto& now = meter.get();
            const auto at = scope.count.load (std::memory_order_relaxed);
            auto& moment = scope.history[at % LoudnessScope::size];
            moment.shortTerm.store (now.shortTerm, std::memory_order_relaxed);
            moment.momentary.store (now.momentary, std::memory_order_relaxed);
            moment.peak.store (now.peak, std::memory_order_relaxed);
            for (size_t i = 0; i < scope.spread.size(); ++i)
                scope.spread[i].store (meter.getSpread()[i], std::memory_order_relaxed);
            scope.set (now);
            scope.count.store (at + 1, std::memory_order_release);
        }

        LoudnessMeter meter;
        LoudnessScope scope;
        bool wasPlaying = false;
    };
}

std::shared_ptr<Effect> parts::makeLoudness()    { return std::make_shared<Loudness>(); }

} // namespace deadbeat
