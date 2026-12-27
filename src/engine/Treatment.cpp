#include "Treatment.h"
#include <juce_dsp/juce_dsp.h>
#include <numeric>

namespace deadbeat
{

namespace
{
    std::shared_ptr<SampleData> makeLike (const SampleData& from, int length)
    {
        auto made = std::make_shared<SampleData>();
        made->path = from.path;
        made->name = from.name;
        made->rate = from.rate;
        made->speed = from.speed;
        made->audio.setSize (from.audio.getNumChannels(), juce::jmax (1, length));
        made->audio.clear();
        return made;
    }

    // Overlapping windows of the sound, turned into spectra and back. Four cover every sample.
    class Frames
    {
    public:
        explicit Frames (const SampleData& s) : source (s.audio), size (s.rate > 50000.0 ? 4096 : 2048), hop (size / 4), bins (size / 2 + 1),
            count (s.audio.getNumSamples() / hop + 4), fft (juce::roundToInt (std::log2 (size))), window ((size_t) size)
        {
            for (int i = 0; i < size; ++i)
                window[(size_t) i] = std::sin (juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) size);
        }

        int getStart (int frame) const    { return (frame - 3) * hop; }

        // Real and imaginary parts in turn
        void read (int channel, int start, std::vector<float>& spectrum)
        {
            spectrum.assign ((size_t) size * 2, 0.0f);
            const auto* in = source.getReadPointer (channel);
            for (int i = juce::jmax (0, -start); i < juce::jmin (size, source.getNumSamples() - start); ++i)
                spectrum[(size_t) i] = in[start + i] * window[(size_t) i];
            fft.performRealOnlyForwardTransform (spectrum.data(), true);
        }

        void add (std::vector<float>& spectrum, juce::AudioBuffer<float>& to, int channel, int start)
        {
            fft.performRealOnlyInverseTransform (spectrum.data());
            auto* out = to.getWritePointer (channel);
            for (int i = juce::jmax (0, -start); i < juce::jmin (size, to.getNumSamples() - start); ++i)
                out[start + i] += 0.5f * spectrum[(size_t) i] * window[(size_t) i];
        }

        const juce::AudioBuffer<float>& source;
        const int size, hop, bins, count;

    private:
        juce::dsp::FFT fft;
        std::vector<float> window;
    };

    void addPower (const std::vector<float>& spectrum, float* power, int bins)
    {
        for (int b = 0; b < bins; ++b)
        {
            const auto re = spectrum[(size_t) b * 2], im = spectrum[(size_t) b * 2 + 1];
            power[b] += re * re + im * im;
        }
    }

    // How strong the noise is in every bin. Empty if there's nothing to learn from.
    std::vector<float> learnNoise (Frames& frames, double rate, double from, double to, const IsCancelled& isCancelled)
    {
        const auto channels = frames.source.getNumChannels(), length = frames.source.getNumSamples();
        std::vector<float> spectrum, power ((size_t) frames.bins);
        const auto measure = [&] (int start)
        {
            std::fill (power.begin(), power.end(), 0.0f);
            for (int c = 0; c < channels; ++c)
            {
                frames.read (c, start, spectrum);
                addPower (spectrum, power.data(), frames.bins);
            }
        };

        std::vector<int> chosen;
        if (to > from)
        {
            const auto first = (int) (from * rate), last = (int) (to * rate) - frames.size;
            for (int start = first; start <= last; start += frames.hop * 2)
                chosen.push_back (start);
            if (chosen.empty())
                chosen.push_back (juce::jlimit (0, juce::jmax (0, length - frames.size), (first + last) / 2));
        }
        else
        {
            // The quietest moments, leaving out true silence, where a gate or an editor has been
            std::vector<std::pair<float, int>> loudness;
            const auto low = juce::jmax (1, (int) (60.0 * frames.size / rate));
            for (int start = 0; start + frames.size <= length; start += frames.hop * 2)
            {
                auto cut = false;
                for (int part = 0; part < 8 && ! cut; ++part)
                    cut = frames.source.getMagnitude (start + part * frames.size / 8, frames.size / 8) < 1.0e-6f;
                if (cut)
                    continue;
                if (isCancelled != nullptr && isCancelled())
                    return {};
                measure (start);
                loudness.push_back ({ std::accumulate (power.begin() + low, power.end(), 0.0f), start });
            }
            std::sort (loudness.begin(), loudness.end());
            const auto wanted = juce::jlimit ((size_t) 8, (size_t) 400, loudness.size() / 12);
            for (size_t i = 0; i < juce::jmin (wanted, loudness.size()); ++i)
                chosen.push_back (loudness[i].second);
        }

        if (chosen.empty())
            return {};
        std::vector<float> noise ((size_t) frames.bins);
        for (const auto start : chosen)
        {
            measure (start);
            for (size_t b = 0; b < noise.size(); ++b)
                noise[b] += power[b] / (float) chosen.size();
        }

        // Smoother than one short moment would say it is, but hum keeps its peaks
        auto smooth = noise;
        for (int b = 0; b < frames.bins; ++b)
        {
            auto sum = 0.0f, weight = 0.0f;
            for (int k = juce::jmax (0, b - 3); k <= juce::jmin (frames.bins - 1, b + 3); ++k)
            {
                const auto w = 4.0f - (float) std::abs (k - b);
                sum += w * noise[(size_t) k];
                weight += w;
            }
            smooth[(size_t) b] = juce::jmax (noise[(size_t) b], sum / weight) + 1.0e-14f;
        }
        return smooth;
    }

    // Half the exponential integral from v up, as an amount of gain
    float integralGain (float v)
    {
        if (v < 1.0f)
        {
            const auto x = juce::jmax (v, 1.0e-6f);
            return std::exp (0.5f * (-std::log (x) - 0.57721566f + x * (0.99999193f + x * (-0.24991055f + x * (0.05519968f + x * (-0.00976004f + x * 0.00107857f))))));
        }
        if (v > 20.0f)
            return 1.0f;
        const auto top = v * v + 2.334733f * v + 0.250621f, bottom = v * v + 3.330657f * v + 1.681534f;
        return std::exp (0.5f * top / bottom * std::exp (-v) / v);
    }
}

SamplePtr removeNoise (const SampleData& from, double amount, double noiseFrom, double noiseTo, const IsCancelled& isCancelled)
{
    Frames frames (from);
    const auto length = from.audio.getNumSamples(), channels = from.audio.getNumChannels();
    auto result = makeLike (from, length);
    auto noise = learnNoise (frames, from.rate, noiseFrom, noiseTo, isCancelled);
    if (isCancelled != nullptr && isCancelled())
        return nullptr;
    if (noise.empty())
    {
        result->audio.makeCopyOf (from.audio);
        result->drawOutline();
        return result;
    }

    // Each bin's gain comes from how far it stands above the noise, and from how it was a moment ago, which is what stops the leftovers
    // from twinkling (Ephraim and Malah's method). Running it backwards too keeps the starts of words as whole as their ends.
    const auto over = (float) (1.0 + amount);
    for (auto& n : noise)
        n = 1.0f / (n * over);
    const auto floor = juce::Decibels::decibelsToGain ((float) (-40.0 * amount), -100.0f);
    constexpr int block = 256, ahead = 24;
    const auto bins = (size_t) frames.bins;
    std::vector<float> above ((block + ahead) * bins), extra (above.size()), gains ((block + ahead) * bins), before (bins, 0.0f), after (bins), row (bins);
    std::vector<std::vector<float>> spectra ((size_t) ((block + ahead) * channels));

    const auto step = [&] (const float* ratio, const float* more, std::vector<float>& state, float* gain, bool isSecond)
    {
        for (size_t b = 0; b < bins; ++b)
        {
            const auto y = juce::jmin (ratio[b], 1.0e6f);
            // It lets go quickly once there's only noise again, so none of it trails after a word
            const auto memory = more[b] > 0.0f ? 0.97f : 0.6f;
            const auto x = juce::jmax (0.0032f, memory * state[b] + (1.0f - memory) * more[b]);
            const auto w = x / (1.0f + x);
            const auto g = juce::jmin (1.0f, w * integralGain (w * juce::jmax (0.4f, y)));    // or the bins beside a hum would let some of it through
            state[b] = g * g * y;
            gain[b] = isSecond ? juce::jmax (gain[b], g) : g;
        }
    };

    for (int start = 0; start < frames.count; start += block)
    {
        if (isCancelled != nullptr && isCancelled())
            return nullptr;
        const auto last = juce::jmin (block + ahead, frames.count - start), core = juce::jmin ((int) block, last);
        std::fill (above.begin(), above.end(), 0.0f);
        for (int f = 0; f < last; ++f)
        {
            auto* ratio = above.data() + (size_t) f * bins;
            for (int c = 0; c < channels; ++c)
            {
                auto& spectrum = spectra[(size_t) (f * channels + c)];
                frames.read (c, frames.getStart (start + f), spectrum);
                addPower (spectrum, ratio, frames.bins);
            }
            for (size_t b = 0; b < bins; ++b)
                ratio[b] *= noise[b];
        }

        // One bin standing out for a moment is only noise. A voice lifts the ones around it as well.
        for (int f = 0; f < last; ++f)
        {
            const auto firstRow = juce::jmax (0, f - 1), lastRow = juce::jmin (last - 1, f + 1);
            for (int b = 0; b < frames.bins; ++b)
            {
                const auto low = juce::jmax (0, b - 2), high = juce::jmin (frames.bins - 1, b + 2);
                auto sum = 0.0f;
                for (int r = firstRow; r <= lastRow; ++r)
                    for (int k = low; k <= high; ++k)
                        sum += above[(size_t) r * bins + (size_t) k];
                const auto around = sum / (float) ((lastRow - firstRow + 1) * (high - low + 1));
                const auto at = (size_t) f * bins + (size_t) b;
                extra[at] = juce::jlimit (0.0f, 1.0f, around - 1.0f) * juce::jlimit (0.0f, 1.0e6f, above[at] - 1.0f);
            }
        }

        auto state = before;
        for (int f = 0; f < last; ++f)
        {
            step (above.data() + (size_t) f * bins, extra.data() + (size_t) f * bins, state, gains.data() + (size_t) f * bins, false);
            if (f == core - 1)
                before = state;
        }
        std::fill (after.begin(), after.end(), 0.0f);
        for (int f = last; --f >= 0;)
            step (above.data() + (size_t) f * bins, extra.data() + (size_t) f * bins, after, gains.data() + (size_t) f * bins, true);

        for (int f = 0; f < core; ++f)
        {
            const auto* gain = gains.data() + (size_t) f * bins;
            for (size_t b = 0; b < bins; ++b)
                row[b] = juce::jmax (floor, 0.25f * gain[b == 0 ? 1 : b - 1] + 0.5f * gain[b] + 0.25f * gain[b + 1 == bins ? bins - 2 : b + 1]);
            for (int c = 0; c < channels; ++c)
            {
                auto& spectrum = spectra[(size_t) (f * channels + c)];
                for (size_t b = 0; b < bins; ++b)
                {
                    spectrum[b * 2] *= row[b];
                    spectrum[b * 2 + 1] *= row[b];
                }
                frames.add (spectrum, result->audio, c, frames.getStart (start + f));
            }
        }
    }
    result->drawOutline();
    return result;
}

// Takes short pieces of the sound and lays them closer together or further apart. Each one is moved a little, to where it carries on best
// from the last, so a voice keeps its pitch and its tone.
SamplePtr stretch (const SampleData& from, double speed, const IsCancelled& isCancelled)
{
    const auto length = from.audio.getNumSamples(), channels = from.audio.getNumChannels();
    auto result = makeLike (from, juce::roundToInt (length / speed));
    result->speed = from.speed * speed;

    constexpr int coarse = 4;
    const auto hop = juce::roundToInt (0.02 * from.rate) / coarse * coarse, reach = juce::roundToInt (0.015 * from.rate) / coarse * coarse;
    std::vector<float> fade ((size_t) hop);
    for (int i = 0; i < hop; ++i)
        fade[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) hop);

    // One channel to compare with, and a quick rough copy of it. Silence all round means nothing reads past an end.
    const auto margin = 2 * (hop + reach) + coarse;
    std::vector<float> mono ((size_t) (length + 2 * margin), 0.0f), rough (mono.size() / coarse + 1, 0.0f);
    for (int c = 0; c < channels; ++c)
        juce::FloatVectorOperations::add (mono.data() + margin, from.audio.getReadPointer (c), length);
    for (size_t i = 0; i < mono.size(); ++i)
        rough[i / coarse] += mono[i];
    const auto sumSquares = [] (const std::vector<float>& of)
    {
        std::vector<double> sums (of.size() + 1, 0.0);
        for (size_t i = 0; i < of.size(); ++i)
            sums[i + 1] = sums[i] + (double) of[i] * of[i];
        return sums;
    };
    const auto monoEnergy = sumSquares (mono), roughEnergy = sumSquares (rough);
    const auto match = [] (const std::vector<float>& of, const std::vector<double>& energy, int a, int b, int count)
    {
        const auto *x = of.data() + a, *y = of.data() + b;
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (int i = 0; i + 3 < count; i += 4)
        {
            s0 += x[i] * y[i];
            s1 += x[i + 1] * y[i + 1];
            s2 += x[i + 2] * y[i + 2];
            s3 += x[i + 3] * y[i + 3];
        }
        return (double) (s0 + s1 + s2 + s3) / std::sqrt (energy[(size_t) (b + count)] - energy[(size_t) b] + 1.0e-7);
    };

    auto last = 0;                                        // where the piece before this one came from
    for (int piece = 0; piece * hop < result->audio.getNumSamples() + hop; ++piece)
    {
        if (piece % 256 == 0 && isCancelled != nullptr && isCancelled())
            return nullptr;

        const auto ideal = juce::jlimit (-hop, length, (int) std::llround ((double) (piece - 1) * hop * speed));
        auto at = piece == 0 ? -hop : ideal;
        if (piece > 0)
        {
            // The first half of this piece fades in over what would have come next
            const auto next = juce::jlimit (-hop - reach, length + reach, last + hop);
            const auto search = [&] (const std::vector<float>& of, const std::vector<double>& energy, int middle, int range, int step)
            {
                auto best = middle;
                auto most = -1.0e30;
                for (int d = 0; d <= range; d += step)
                    for (const auto place : { middle - d, middle + d })
                        if (const auto score = match (of, energy, (next + margin) / step, (place + margin) / step, hop / step); score > most + 1.0e-9)
                        {
                            most = score;
                            best = place;
                        }
                return best;
            };
            at = search (rough, roughEnergy, ideal, reach, coarse);
            at = search (mono, monoEnergy, at, 2 * coarse, 1);
        }
        last = at;

        const auto to = (piece - 1) * hop;
        for (int c = 0; c < channels; ++c)
        {
            const auto* in = from.audio.getReadPointer (c);
            auto* out = result->audio.getWritePointer (c);
            for (int i = 0; i < 2 * hop; ++i)
                if (juce::isPositiveAndBelow (at + i, length) && juce::isPositiveAndBelow (to + i, result->audio.getNumSamples()))
                    out[to + i] += in[at + i] * (i < hop ? fade[(size_t) i] : fade[(size_t) (2 * hop - 1 - i)]);
        }
    }
    result->drawOutline();
    return result;
}

//==============================================================================
Treatment::Treatment (const AudioFile& a, double bpm) : audio (a), speed (a.getSpeed (bpm))
{
    if (audio.clean > 0.0)
        cleanKey = key = audio.path + "|" + juce::String (audio.clean, 3) + "|" + juce::String (audio.noiseFrom, 3) + "|" + juce::String (audio.noiseTo, 3);
    if (std::abs (speed - 1.0) > 1.0e-6)
        key = (cleanKey.isEmpty() ? audio.path : cleanKey) + "|x" + juce::String (speed, 7);
}

SamplePtr Treatment::apply (SamplePtr sound, const IsCancelled& isCancelled) const
{
    if (sound != nullptr && cleanKey.isNotEmpty())
        sound = removeNoise (*sound, audio.clean, audio.noiseFrom, audio.noiseTo, isCancelled);
    if (sound != nullptr && key != cleanKey)
        sound = stretch (*sound, speed, isCancelled);
    return sound;
}

} // namespace deadbeat
