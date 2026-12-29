#include "EffectPicture.h"
#include "EffectParts.h"
#include <numeric>

namespace deadbeat
{

using namespace parts;

namespace
{
    using Kind = EffectPicture::Panel::Kind;
    using Changes = std::initializer_list<std::pair<const char*, float>>;
    constexpr double rate = 48000.0;
    constexpr int width = 180;                             // points along a picture

    struct Stopped {};

    // Plays things through one effect
    struct Bench
    {
        Bench (EffectType t, const EffectValues& v, double b, int key, const EffectPicture::IsCancelled& c) : type (t), values (v), bpm (b), songKey (key), isCancelled (c) {}

        float get (const char* key) const      { return values[index (key)]; }
        size_t index (const char* key) const
        {
            const auto& params = EffectInfo::get (type).params;
            for (size_t i = 0; i < params.size(); ++i)
                if (juce::String (params[i].key) == key)
                    return i;
            jassertfalse;
            return 0;
        }

        // Lines its sound back up with what went in
        juce::AudioBuffer<float> play (const std::vector<float>& in, Changes changes = {}, double startBeat = 0.0) const
        {
            auto v = values;
            for (const auto& [key, value] : changes)
                v[index (key)] = value;
            const auto effect = Effect::create (type, rate);
            effect->songKey = songKey;
            const auto late = effect->getLatency(), length = (int) in.size();
            juce::AudioBuffer<float> out (2, length + late);
            out.clear();
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, 0, in.data(), length);
            constexpr int block = 256;
            std::array<std::array<float, block>, 2> quiet {};
            for (int i = 0; i < 20; ++i)                  // an effect fades in when it starts, so that's over with before anything's measured
            {
                quiet = {};
                effect->process (quiet[0].data(), quiet[1].data(), block, v, true, bpm, startBeat);
            }
            for (int at = 0; at < length + late; at += block)
            {
                if (at % (block * 32) == 0 && isCancelled != nullptr && isCancelled())
                    throw Stopped();
                effect->process (out.getWritePointer (0, at), out.getWritePointer (1, at), juce::jmin (block, length + late - at), v, true, bpm,
                                 startBeat + juce::jmax (0, at - late) * bpm / 60.0 / rate);
            }
            juce::AudioBuffer<float> lined (2, length);
            for (int c = 0; c < 2; ++c)
                lined.copyFrom (c, 0, out, c, late, length);
            return lined;
        }

        const EffectType type;
        const EffectValues values;
        const double bpm;
        const int songKey;
        const EffectPicture::IsCancelled& isCancelled;
    };

    float toDb (float level)    { return juce::Decibels::gainToDecibels (level, -100.0f); }
    double getHz (double along) { return 20.0 * std::pow (1000.0, along); }

    std::vector<float> makeSine (double hz, float level, double seconds)
    {
        std::vector<float> x ((size_t) (seconds * rate));
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = level * (float) std::sin (2.0 * pi * std::fmod (hz * (double) i / rate, 1.0));
        return x;
    }

    std::vector<float> makeNoise (float level, double seconds)
    {
        juce::Random random (7);
        std::vector<float> x ((size_t) (seconds * rate));
        for (auto& v : x)
            v = level * (2.0f * random.nextFloat() - 1.0f);
        return x;
    }

    // Two drum hits, each with a snap and a body
    std::vector<float> makeHits (double seconds, double every)
    {
        std::vector<float> x ((size_t) (seconds * rate));
        for (size_t i = 0; i < x.size(); ++i)
        {
            const auto t = std::fmod ((double) i / rate, every);
            x[i] = (float) ((0.55 * std::exp (-t * 60.0) + 0.42 * std::exp (-t * 9.0)) * std::sin (2.0 * pi * 190.0 * t));
        }
        return x;
    }

    // Average strength at each frequency
    std::vector<float> getPower (const float* data, int length, int order, bool window)
    {
        const auto size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> work ((size_t) size * 2), power ((size_t) size / 2 + 1);
        for (int at = 0; at + size <= length || at == 0; at += size / 2)
        {
            std::fill (work.begin(), work.end(), 0.0f);
            for (int i = 0; i < juce::jmin (size, length - at); ++i)
                work[(size_t) i] = data[at + i] * (window ? 0.5f - 0.5f * std::cos (2.0f * (float) pi * (float) i / (float) size) : 1.0f);
            fft.performRealOnlyForwardTransform (work.data(), true);
            for (size_t i = 0; i < power.size(); ++i)
                power[i] += work[2 * i] * work[2 * i] + work[2 * i + 1] * work[2 * i + 1];
            if (! window)
                break;
        }
        return power;
    }

    // The sum around each place, a little wider than the gap between them, or its strongest part
    std::vector<float> spread (const std::vector<float>& power, double octaves, bool strongest)
    {
        std::vector<float> all ((size_t) width);
        const auto perHz = (double) (power.size() - 1) * 2.0 / rate;
        for (int i = 0; i < width; ++i)
        {
            const auto hz = getHz (i / (width - 1.0));
            const auto from = hz * std::exp2 (-octaves * 0.5) * perHz, to = hz * std::exp2 (octaves * 0.5) * perHz;
            const auto first = juce::jlimit (0, (int) power.size() - 2, (int) from), last = juce::jlimit (first, (int) power.size() - 2, (int) to);
            if (first == last)
            {
                const auto place = juce::jlimit (0.0, (double) power.size() - 1.001, hz * perHz);
                const auto a = (size_t) place;
                all[(size_t) i] = power[a] + (float) (place - (double) a) * (power[a + 1] - power[a]);
                continue;
            }
            auto sum = 0.0f;
            for (int k = first; k <= last; ++k)
                sum = strongest ? juce::jmax (sum, power[(size_t) k]) : sum + power[(size_t) k];
            all[(size_t) i] = strongest ? sum : sum / (float) (last - first + 1);
        }
        return all;
    }

    // From a very short, quiet sound
    std::vector<float> getResponse (const Bench& bench, Changes changes = {})
    {
        std::vector<float> click (1 << 14);
        click[0] = 0.01f;
        const auto out = bench.play (click, changes);
        auto line = spread (getPower (out.getReadPointer (0), (int) click.size(), 14, false), 0.04, false);
        for (auto& v : line)
            v = toDb (std::sqrt (v) / click[0]);
        return line;
    }

    // From noise, for effects that add something of their own
    std::vector<float> getNoiseResponse (const Bench& bench, float level, Changes changes = {})
    {
        const auto in = makeNoise (level, 1.2);
        const auto out = bench.play (in, changes);
        const auto before = spread (getPower (in.data(), (int) in.size(), 12, true), 0.35, false), after = spread (getPower (out.getReadPointer (0), (int) in.size(), 12, true), 0.35, false);
        std::vector<float> line ((size_t) width);
        for (size_t i = 0; i < line.size(); ++i)
            line[i] = 0.5f * toDb (after[i] / juce::jmax (1.0e-12f, before[i])) ;
        return line;
    }

    EffectPicture::Panel makePanel (Kind kind, float low, float high, std::vector<std::vector<float>> lines, bool showsBefore = false, juce::String span = {})
    {
        EffectPicture::Panel p { kind };
        p.lines = std::move (lines);
        p.low = low;
        p.high = high;
        p.span = std::move (span);
        p.showsBefore = showsBefore;
        return p;
    }

    std::vector<float> take (const float* data, int length)
    {
        std::vector<float> line (width * 2);
        for (size_t i = 0; i < line.size(); ++i)
            line[i] = juce::jlimit (-1.5f, 1.5f, data[(size_t) (i * (size_t) length / line.size())]);
        return line;
    }

    EffectPicture::Panel getWave (const Bench& bench, double hz, double cycles, Changes changes = {})
    {
        const auto in = makeSine (hz, 0.6f, 0.5);
        const auto out = bench.play (in, changes);
        const auto shown = (int) (cycles * rate / hz);
        const auto start = (int) ((std::floor (0.45 * hz) - cycles) * rate / hz);
        return makePanel (Kind::wave, -1.05f, 1.05f, { take (in.data() + start, shown), take (out.getReadPointer (0, start), shown) }, true);
    }

    // The loudest moment of each part
    std::vector<float> getOutline (const float* data, int length, int points = width)
    {
        std::vector<float> line ((size_t) points);
        for (int i = 0; i < points; ++i)
        {
            const auto from = (int) ((std::int64_t) i * length / points), to = (int) ((std::int64_t) (i + 1) * length / points);
            for (int k = from; k < to; ++k)
                line[(size_t) i] = juce::jmax (line[(size_t) i], std::abs (data[k]));
        }
        return line;
    }

    EffectPicture::Panel getHits (const Bench& bench, double seconds, double every, const juce::String& span)
    {
        const auto in = makeHits (seconds, every);
        const auto out = bench.play (in);
        return makePanel (Kind::hits, 0.0f, 1.0f, { getOutline (in.data(), (int) in.size()), getOutline (out.getReadPointer (0), (int) in.size()) }, true, span);
    }

    // How loud steady notes come out, for each of several loudnesses
    std::vector<std::vector<float>> getLevels (const Bench& bench, const std::vector<double>& notes, int steps, Changes changes)
    {
        constexpr double each = 0.2;
        const auto length = (int) (each * rate);
        std::vector<float> in ((size_t) (steps * length));
        for (int s = 0; s < steps; ++s)
        {
            const auto level = juce::Decibels::decibelsToGain (-60.0f + 60.0f * (float) s / (float) (steps - 1), -100.0f) / (float) notes.size();
            for (int i = 0; i < length; ++i)
                for (const auto hz : notes)
                    in[(size_t) (s * length + i)] += level * (float) std::sin (2.0 * pi * std::fmod (hz * (s * length + i) / rate, 1.0));
        }
        const auto out = bench.play (in, changes);
        std::vector<std::vector<float>> lines;
        for (const auto hz : notes)
        {
            auto& line = lines.emplace_back();
            for (int s = 0; s < steps; ++s)
            {
                auto a = 0.0, b = 0.0;
                const auto from = s * length + length / 2;
                for (int i = from; i < from + length / 2; ++i)
                {
                    const auto angle = 2.0 * pi * std::fmod (hz * i / rate, 1.0);
                    a += out.getSample (0, i) * std::sin (angle);
                    b += out.getSample (0, i) * std::cos (angle);
                }
                line.push_back (toDb ((float) (std::hypot (a, b) * 4.0 / length * (double) notes.size())));
            }
        }
        return lines;
    }

    EffectPicture::Panel getEchoes (const Bench& bench, double seconds, const juce::String& span)
    {
        auto in = std::vector<float> ((size_t) (seconds * rate));
        const auto burst = makeNoise (1.0f, 0.004);
        std::copy (burst.begin(), burst.end(), in.begin());
        const auto out = bench.play (in);
        auto top = 1.0e-3f;
        for (int c = 0; c < 2; ++c)
            top = juce::jmax (top, out.getMagnitude (c, 0, (int) in.size()));
        std::vector<std::vector<float>> lines;
        for (int c = 0; c < 2; ++c)
        {
            lines.push_back (getOutline (out.getReadPointer (c), (int) in.size()));
            for (auto& v : lines.back())
                v = juce::jlimit (0.0f, 1.0f, 1.0f + toDb (v / juce::jmax (1.0f, top)) / 60.0f);
        }
        return makePanel (Kind::echoes, 0.0f, 1.0f, std::move (lines), false, span);
    }

    // Sharp and flat of a steady note
    EffectPicture::Panel getDrift (const Bench& bench, Changes changes)
    {
        constexpr double seconds = 2.6, hz = 1000.0;
        const auto out = bench.play (makeSine (hz, 0.3f, seconds), changes);
        constexpr int hop = 240;
        std::vector<double> angles;
        for (int at = (int) (0.3 * rate); at + hop <= out.getNumSamples(); at += hop)
        {
            auto a = 0.0, b = 0.0;
            for (int i = at; i < at + hop; ++i)
            {
                const auto angle = 2.0 * pi * std::fmod (hz * i / rate, 1.0);
                a += out.getSample (0, i) * std::cos (angle);
                b += out.getSample (0, i) * std::sin (angle);
            }
            angles.push_back (std::atan2 (a, b));
        }
        std::vector<float> line;
        for (size_t i = 1; i < angles.size(); ++i)
        {
            const auto moved = std::remainder (angles[i] - angles[i - 1], 2.0 * pi) / (2.0 * pi * hop) * rate;
            line.push_back ((float) (1200.0 * std::log2 (juce::jmax (0.5, 1.0 + moved / hz))));
        }
        auto smooth = line;
        for (size_t i = 0; i < line.size(); ++i)
        {
            const auto from = i < 2 ? 0 : i - 2, to = juce::jmin (line.size(), i + 3);
            smooth[i] = std::accumulate (line.begin() + (std::ptrdiff_t) from, line.begin() + (std::ptrdiff_t) to, 0.0f) / (float) (to - from);
        }
        return makePanel (Kind::drift, -60.0f, 60.0f, { std::move (smooth) }, false, juce::String (seconds - 0.3, 1) + " s");
    }

    EffectPicture draw (const Bench& bench)
    {
        using E = EffectType;
        EffectPicture picture;
        auto& panels = picture.panels;
        const auto beat = 60.0 / bench.bpm;
        switch (bench.type)
        {
            case E::threeBand:
                panels = { makePanel (Kind::response, -25.0f, 15.0f, { getResponse (bench) }) };
                break;
            case E::tilt:
                panels = { makePanel (Kind::response, -13.0f, 13.0f, { getResponse (bench) }) };
                break;
            case E::filter:
            {
                std::vector<std::vector<float>> lines { getResponse (bench, { { "wobble", 0.0f } }) };
                if (const auto wobble = bench.get ("wobble"); wobble > 0.0f)      // as far down as it goes
                    lines.push_back (getResponse (bench, { { "wobble", 0.0f }, { "cutoff", juce::jmax (20.0f, bench.get ("cutoff") * std::exp2 (-0.05f * wobble)) } }));
                panels = { makePanel (Kind::response, -36.0f, 24.0f, std::move (lines)) };
                break;
            }
            case E::exciter:
                panels = { makePanel (Kind::response, -12.0f, 24.0f, { getNoiseResponse (bench, 0.25f) }) };
                break;

            case E::compressor:
                panels = { makePanel (Kind::levels, -60.0f, 0.0f, getLevels (bench, { 1000.0 }, 31, { { "attack", 1.0f }, { "release", 40.0f } })), getHits (bench, 0.8, 0.4, "0.8 s") };
                break;
            case E::limiter:
                panels = { makePanel (Kind::levels, -60.0f, 0.0f, getLevels (bench, { 1000.0 }, 31, { { "release", 20.0f } })), getHits (bench, 0.8, 0.4, "0.8 s") };
                break;
            case E::multiband:
                panels = { makePanel (Kind::levels, -60.0f, 0.0f, getLevels (bench, { 45.0, 700.0, 7000.0 }, 21, { { "time", 30.0f } })) };
                break;
            case E::transient:
                panels = { getHits (bench, 0.8, 0.4, "0.8 s") };
                break;

            case E::saturator:
            case E::distortion:
            case E::clipper:
            case E::bitcrusher:
                panels = { getWave (bench, 220.0, 2.0) };
                break;
            case E::tape:
                panels = { getWave (bench, 220.0, 2.0, { { "wow", 0.0f }, { "flutter", 0.0f } }), getDrift (bench, { { "hiss", 0.0f }, { "mix", 100.0f } }) };
                break;

            case E::delay:
            case E::pingPong:
                panels = { getEchoes (bench, 8.0 * beat, "2 bars") };
                break;
            case E::reverb:
            case E::convolver:
            case E::shimmer:
                panels = { getEchoes (bench, bench.type == E::convolver ? 2.0 : 4.0, bench.type == E::convolver ? "2 s" : "4 s") };
                break;

            case E::eq:
            case E::shaper:
            case E::ott:
            case E::gate:
            case E::stutter:
            case E::vinyl:
            case E::altarBoy:
            case E::vocoder:
            case E::ringMod:
            case E::pitchShift:
            case E::autoTune:
            case E::chorus:
            case E::flanger:
            case E::phaser:
            case E::tremolo:
            case E::autoPan:
                break;
        }
        return picture;
    }
}

bool EffectPicture::exists (EffectType type)
{
    using E = EffectType;
    constexpr std::array without { E::eq, E::dynamicEq, E::tonal, E::loudness, E::ott, E::gate, E::stutter, E::vinyl, E::altarBoy, E::vocoder,
                                    E::ringMod, E::pitchShift, E::autoTune, E::chorus, E::flanger, E::phaser, E::tremolo, E::autoPan, E::comb };
    return std::find (without.begin(), without.end(), type) == without.end();
}

EffectPicture EffectPicture::measure (EffectType type, const EffectValues& values, double bpm, int songKey, const IsCancelled& isCancelled)
{
    const juce::ScopedNoDenormals quick;
    try
    {
        return draw ({ type, values, bpm, songKey, isCancelled });
    }
    catch (const Stopped&)
    {
        return {};
    }
}

} // namespace deadbeat
