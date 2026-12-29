#include "DynamicEq.h"
#include "EffectParts.h"
#include <bit>

namespace deadbeat
{

using namespace parts;

//==============================================================================
std::uint32_t EffectSettings::newId()
{
    static std::atomic<std::uint32_t> last { 0 };
    return ++last;
}

EffectSettings::EffectSettings (EffectType t) : type (t), id (newId())
{
    const auto& params = EffectInfo::get (type).params;
    for (size_t i = 0; i < params.size(); ++i)
        values[i] = params[i].initial;
    if (type == EffectType::shaper)
        rack.set (ShaperSettings::fromPreset ("Sidechain"));
}

EffectSettings::EffectSettings (EffectType t, std::initializer_list<std::pair<int, float>> changes) : EffectSettings (t)
{
    for (const auto& [index, value] : changes)
        values[(size_t) index] = value;
}

//==============================================================================
void StereoDelayLine::allocate (int maxDelay)
{
    const auto size = juce::nextPowerOfTwo (maxDelay + 1);
    for (auto& side : buffer)
        side.assign ((size_t) size, 0.0f);
    mask = size - 1;
    position = 0;
    setDelay (delay);
}

void StereoDelayLine::clear()
{
    for (auto& side : buffer)
        std::fill (side.begin(), side.end(), 0.0f);
}

void StereoDelayLine::forget()
{
    for (int i = 1; i <= delay; ++i)
        buffer[0][(size_t) ((position - i) & mask)] = buffer[1][(size_t) ((position - i) & mask)] = 0.0f;
}

void StereoDelayLine::process (float* left, float* right, int numSamples)
{
    if (delay == 0)
        return;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto from = (size_t) ((position - delay) & mask);
        buffer[0][(size_t) position] = std::exchange (left[i], buffer[0][from]);
        buffer[1][(size_t) position] = std::exchange (right[i], buffer[1][from]);
        position = (position + 1) & mask;
    }
}

//==============================================================================
void Effect::prepare (double sampleRate)
{
    rate = sampleRate;
    allocate();
    clear();
    dryDelay.allocate (latency);
    dryDelay.setDelay (latency);
    fresh = true;
    presence = wet = 0.0f;
    idle = true;
    quietFor = 0.0;
}

bool Effect::smooth (const EffectValues& target, int numSamples)
{
    if (std::exchange (fresh, false))
    {
        values = target;
        return true;
    }

    const auto& params = EffectInfo::get (type).params;
    const auto amount = 1.0f - decay (0.015, rate / numSamples);
    auto changed = false;

    for (size_t i = 0; i < params.size(); ++i)
    {
        if (values[i] == target[i])
            continue;

        const auto next = values[i] + amount * (target[i] - values[i]);
        const auto close = std::abs (target[i] - next) < 1.0e-4f * (params[i].high - params[i].low);
        values[i] = close || params[i].unit == EffectParam::Unit::choice ? target[i] : next;
        changed = true;
    }
    return changed;
}

// Takes out anything that isn't a sensible number, and says whether there was any. One of those would stay in a filter for good.
static bool tame (float* data, int count)
{
    constexpr std::uint32_t tooMuch = 0x49800000;       // a million, as a float's bits. Infinity and not-a-number are above it.
    std::uint32_t most = 0;
    for (int i = 0; i < count; ++i)
        most = juce::jmax (most, std::bit_cast<std::uint32_t> (data[i]) & 0x7fffffffu);
    if (most < tooMuch)
        return false;
    for (int i = 0; i < count; ++i)
        if ((std::bit_cast<std::uint32_t> (data[i]) & 0x7fffffffu) >= tooMuch)
            data[i] = 0.0f;
    return true;
}

void Effect::process (float* left, float* right, int numSamples, const EffectValues& target, bool on, double bpm, double beat)
{
    const auto loudest = [&]
    {
        const auto l = juce::FloatVectorOperations::findMinAndMax (left, numSamples), r = juce::FloatVectorOperations::findMinAndMax (right, numSamples);
        return juce::jmax (-l.getStart(), l.getEnd(), juce::jmax (-r.getStart(), r.getEnd()));
    };

    tame (left, numSamples);
    tame (right, numSamples);
    const auto silentInput = loudest() < 1.0e-6f;

    // Nothing in and nothing left ringing, so save the CPU
    if (silentInput && quietFor > tailSeconds * rate)
    {
        presence = on ? 1.0f : 0.0f;
        idle = ! on;
        rest (numSamples, bpm / 60.0 / rate);
        return;
    }

    if (std::exchange (tempo, bpm) != bpm)
        fresh = true;

    const auto mixParam = EffectInfo::get (type).mixParam;

    for (int done = 0; done < numSamples; done += sliceSize)
    {
        songBeat = beat < 0.0 ? -1.0 : beat + done * bpm / 60.0 / rate;
        const auto count = juce::jmin (sliceSize, numSamples - done);
        auto* l = left + done;
        auto* r = right + done;

        if (! on && presence == 0.0f)
        {
            dryDelay.process (l, r, count);   // keeps its place in time while switched off
            rest (count, bpm / 60.0 / rate);
            continue;
        }

        if (smooth (target, count))
            update();

        float dryLeft[sliceSize], dryRight[sliceSize];
        std::copy_n (l, count, dryLeft);
        std::copy_n (r, count, dryRight);
        dryDelay.process (dryLeft, dryRight, count);
        run (l, r, count);

        // If it ever breaks, it starts over instead of going silent until it's removed
        const auto brokeLeft = tame (l, count), brokeRight = tame (r, count);
        if (brokeLeft || brokeRight)
        {
            clear();
            std::copy_n (dryLeft, count, l);
            std::copy_n (dryRight, count, r);
        }

        const auto step = (float) (count / (0.01 * rate));   // fades on or off over 10 ms
        presence = juce::jlimit (0.0f, 1.0f, on ? presence + step : presence - step);
        const auto newWet = presence * (mixParam < 0 ? 1.0f : values[(size_t) mixParam] * 0.01f);

        if (wet != 1.0f || newWet != 1.0f)
        {
            Ramp amount { wet };
            amount.aim (newWet, count);
            for (int i = 0; i < count; ++i)
            {
                const auto w = amount.next();
                l[i] = dryLeft[i] + w * (l[i] - dryLeft[i]);
                r[i] = dryRight[i] + w * (r[i] - dryRight[i]);
            }
        }
        wet = newWet;

        if (presence == 0.0f)
        {
            clear();   // so switching it back on doesn't replay an old tail
            fresh = true;
        }
    }

    idle = presence == 0.0f;
    quietFor = silentInput && loudest() < 1.0e-5f ? quietFor + numSamples : 0.0;
}

//==============================================================================
double Biquad::getMagnitude (double frequency, double sampleRate) const
{
    const auto z = std::polar (1.0, -2.0 * pi * frequency / sampleRate);
    return std::abs ((b0 + z * (b1 + z * b2)) / (1.0 + z * (a1 + z * a2)));
}

EqFilters designEq (const EffectValues& v, double rate)
{
    EqFilters f;

    // Two filters each make the cuts 24 dB per octave, with no bump at the corner
    if (v[eq::lowCut] > eq::lowCutOff)
    {
        f[0] = makeCut (true, v[eq::lowCut], 0.5412, rate);
        f[1] = makeCut (true, v[eq::lowCut], 1.3066, rate);
    }

    f[2] = makeShelf (true, v[eq::lowFreq], v[eq::lowGain], rate);
    f[3] = makeBell (v[eq::freq1], v[eq::gain1], v[eq::q1], rate);
    f[4] = makeBell (v[eq::freq2], v[eq::gain2], v[eq::q2], rate);
    f[5] = makeShelf (false, v[eq::highFreq], v[eq::highGain], rate);

    if (v[eq::highCut] < eq::highCutOff)
    {
        f[6] = makeCut (false, v[eq::highCut], 0.5412, rate);
        f[7] = makeCut (false, v[eq::highCut], 1.3066, rate);
    }
    return f;
}

namespace
{
    class Equalizer final : public Effect
    {
    public:
        Equalizer() : Effect (EffectType::eq) {}

    private:
        void clear() override     { state = {}; }
        void update() override    { filters = designEq (values, rate); }

        void run (float* left, float* right, int count) override
        {
            for (int side = 0; side < 2; ++side)
            {
                auto* data = side == 0 ? left : right;
                for (size_t f = 0; f < filters.size(); ++f)
                {
                    const auto c = filters[f];
                    auto [s1, s2] = state[(size_t) side][f];
                    for (int i = 0; i < count; ++i)
                    {
                        const double in = data[i], out = c.b0 * in + s1;
                        s1 = c.b1 * in - c.a1 * out + s2;
                        s2 = c.b2 * in - c.a2 * out;
                        data[i] = (float) out;
                    }
                    state[(size_t) side][f] = { s1, s2 };
                }
            }
        }

        EqFilters filters;
        std::array<std::array<std::pair<double, double>, 8>, 2> state {};
    };

    //==========================================================================
    class Compressor final : public Effect
    {
    public:
        Compressor() : Effect (EffectType::compressor) {}

    private:
        enum { threshold, ratio, attack, release, knee, makeup };

        void clear() override     { taken = 0.0f; }

        void update() override
        {
            attackDecay = decay (values[attack] * 0.001, rate);
            releaseDecay = decay (values[release] * 0.001, rate);
            slope = 1.0f - 1.0f / values[ratio];
        }

        void run (float* left, float* right, int count) override
        {
            const auto halfKnee = values[knee] * 0.5f;

            for (int i = 0; i < count; ++i)
            {
                // Both sides share one level, so the stereo image doesn't wander
                const auto loudness = 20.0f * std::log10 (juce::jmax (1.0e-6f, std::abs (left[i]), std::abs (right[i])));
                const auto over = loudness - values[threshold];
                const auto wanted = over <= -halfKnee ? 0.0f
                                  : over >= halfKnee  ? slope * over
                                                      : slope * (over + halfKnee) * (over + halfKnee) / (4.0f * halfKnee);
                const auto keep = wanted > taken ? attackDecay : releaseDecay;
                taken = wanted + keep * (taken - wanted);
                const auto gain = decibels (values[makeup] - taken);
                left[i] *= gain;
                right[i] *= gain;
            }
            reduction.push (taken);
        }

        float taken = 0.0f, attackDecay = 0.0f, releaseDecay = 0.0f, slope = 0.0f;
    };

    //==========================================================================
    // Runs at four times the sample rate, so the harmonics it adds don't fold back as harsh noise.
    class Saturator final : public Effect
    {
    public:
        Saturator() : Effect (EffectType::saturator) {}

    private:
        enum { drive, style, tone, output };

        void allocate() override
        {
            oversampling.initProcessing ((size_t) sliceSize);
            latency = juce::roundToInt (oversampling.getLatencyInSamples());
        }

        void clear() override
        {
            oversampling.reset();
            toneFilter = {};
            blockerIn = blockerOut = {};
            volume.value = 0.0f;
        }

        void update() override
        {
            for (auto& f : toneFilter)
                f.setFrequency (values[tone], rate);
        }

        template <typename Shape>
        void shape (juce::dsp::AudioBlock<float> block, float gain, Shape&& curve)
        {
            for (size_t side = 0; side < 2; ++side)
            {
                auto* data = block.getChannelPointer (side);
                for (size_t i = 0; i < block.getNumSamples(); ++i)
                    data[i] = curve (gain * data[i]);
            }
        }

        void run (float* left, float* right, int count) override
        {
            float* sides[] { left, right };
            juce::dsp::AudioBlock<float> block (sides, 2, (size_t) count);
            auto up = oversampling.processSamplesUp (block);
            const auto gain = decibels (values[drive]);

            switch (juce::roundToInt (values[style]))
            {
                case 0:  shape (up, gain, [] (float x) { return std::tanh (x); }); break;
                case 1:
                {
                    // Leaning to one side gives the even harmonics a tube does
                    static const auto lean = std::tanh (0.4f), scale = 1.0f / (1.0f - lean * lean);
                    shape (up, gain, [] (float x) { return scale * (std::tanh (x + 0.4f) - lean); });
                    break;
                }
                case 2:  shape (up, gain, [] (float x) { return juce::jlimit (-1.0f, 1.0f, x); }); break;
                default: shape (up, gain, [] (float x) { return std::sin (x); }); break;
            }
            oversampling.processSamplesDown (block);

            // Drive makes things louder, so take some of it back
            const auto target = decibels (values[output] - values[drive] * 0.5f);
            if (volume.value == 0.0f)
                volume.value = target;
            volume.aim (target, count);

            const auto blocker = 1.0f - (float) (2.0 * pi * 8.0 / rate);
            const auto filtering = values[tone] < 19999.0f;
            for (int i = 0; i < count; ++i)
            {
                const auto g = volume.next();
                for (size_t side = 0; side < 2; ++side)
                {
                    const auto in = sides[side][i];
                    blockerOut[side] = in - blockerIn[side] + blocker * blockerOut[side];   // removes the offset from Tube
                    blockerIn[side] = in;
                    sides[side][i] = g * (filtering ? toneFilter[side].low (blockerOut[side]) : blockerOut[side]);
                }
            }
        }

        juce::dsp::Oversampling<float> oversampling { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true };
        std::array<OnePole, 2> toneFilter;
        std::array<float, 2> blockerIn {}, blockerOut {};
        Ramp volume;
    };

    //==========================================================================
    class Delay final : public Effect
    {
    public:
        Delay() : Effect (EffectType::delay)    { tailSeconds = longest + 0.5; }

    private:
        enum { time, feedback, lowCut, highCut };
        static constexpr double longest = 6.0;   // half a bar at the slowest tempo

        void allocate() override
        {
            for (auto& line : lines)
                line.allocate (longest * rate);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            for (auto* filters : { &lows, &highs })
                for (auto& f : *filters)
                    f.state = 0.0f;
            current = 0;
            fade = 1.0f;
        }

        void update() override
        {
            static constexpr double beats[] { 0.125, 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0 };
            wanted = (size_t) juce::jlimit (1.0, longest * rate, beats[juce::roundToInt (values[time])] * 60.0 / tempo * rate);
            for (size_t side = 0; side < 2; ++side)
            {
                lows[side].setFrequency (values[lowCut], rate);
                highs[side].setFrequency (values[highCut], rate);
            }
        }

        void run (float* left, float* right, int count) override
        {
            if (current == 0)
                current = next = wanted;

            // A new time fades in over the old one, rather than bending the pitch
            if (fade >= 1.0f && wanted != current)
            {
                next = wanted;
                fade = 0.0f;
            }

            const auto fadeStep = (float) (1.0 / (0.03 * rate));
            const auto amount = values[feedback] * 0.01f;
            float* sides[] { left, right };

            for (int i = 0; i < count; ++i)
            {
                if (fade < 1.0f && (fade += fadeStep) >= 1.0f)
                    current = next;

                for (size_t side = 0; side < 2; ++side)
                {
                    auto echo = lines[side].read (current);
                    if (fade < 1.0f)
                        echo += fade * (lines[side].read (next) - echo);

                    echo = highs[side].low (lows[side].high (echo));
                    lines[side].write (sides[side][i] + amount * echo);
                    sides[side][i] = echo;
                }
            }
        }

        std::array<Line, 2> lines;
        std::array<OnePole, 2> lows, highs;
        size_t wanted = 1, current = 0, next = 1;
        float fade = 1.0f;
    };

    //==========================================================================
    class Reverb final : public Effect
    {
    public:
        Reverb() : Effect (EffectType::reverb) {}

    private:
        void allocate() override                                       { tank.allocate (rate); }
        void clear() override                                          { tank.clear(); }
        void update() override                                         { tank.update (values[0], values[1], values[2], values[3], values[4], values[5]); }
        void run (float* left, float* right, int count) override       { tank.run (left, right, count); }
        Tank tank;
    };

    //==========================================================================
    // Looks 1.5 ms ahead, so the gain is already down when a peak arrives and nothing gets past the ceiling.
    class Limiter final : public Effect
    {
    public:
        Limiter() : Effect (EffectType::limiter) {}

    private:
        enum { gain, ceiling, release };

        void allocate() override
        {
            latency = juce::roundToInt (0.0015 * rate);
            window.resize ((size_t) latency + 1);
            box.resize ((size_t) latency);
            ahead.allocate (latency);
            ahead.setDelay (latency);
        }

        void clear() override
        {
            std::fill (box.begin(), box.end(), 1.0);
            sum = (double) box.size();
            boxAt = first = used = 0;
            time = 0;
            held = 1.0f;
            ahead.clear();
        }

        void update() override    { releaseDecay = decay (values[release] * 0.001, rate); }

        void run (float* left, float* right, int count) override
        {
            const auto drive = decibels (values[gain]), top = decibels (values[ceiling]);
            auto lowest = 1.0f;

            for (int i = 0; i < count; ++i)
            {
                left[i] *= drive;
                right[i] *= drive;
                const auto peak = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                const auto needed = peak > top ? top / peak : 1.0f;

                // Smallest gain needed by anything in the window, kept as a queue of rising values
                if (used > 0 && window[first].first + latency < time)
                {
                    first = (first + 1) % window.size();
                    --used;
                }
                while (used > 0 && window[(first + used - 1) % window.size()].second >= needed)
                    --used;
                window[(first + used++) % window.size()] = { time++, needed };

                const auto smallest = window[first].second;
                held = smallest < held ? smallest : smallest + releaseDecay * (held - smallest);

                // Averaging over the look-ahead turns sudden drops into short slopes
                sum += held - box[boxAt];
                box[boxAt] = held;
                boxAt = (boxAt + 1) % box.size();
                const auto g = (float) (sum / (double) box.size());

                ahead.process (left + i, right + i, 1);
                left[i] = juce::jlimit (-top, top, g * left[i]);
                right[i] = juce::jlimit (-top, top, g * right[i]);
                lowest = juce::jmin (lowest, g);
            }
            reduction.push (-20.0f * std::log10 (juce::jmax (1.0e-6f, lowest)));
        }

        std::vector<std::pair<std::int64_t, float>> window;
        std::vector<double> box;
        StereoDelayLine ahead;
        size_t first = 0, used = 0, boxAt = 0;
        std::int64_t time = 0;
        double sum = 1.0;
        float held = 1.0f, releaseDecay = 0.0f;
    };
}

std::shared_ptr<Effect> Effect::create (EffectType type, double sampleRate, bool live)
{
    return create (EffectSettings (type), sampleRate, live);
}

std::shared_ptr<Effect> Effect::create (const EffectSettings& settings, double sampleRate, bool live)
{
    std::shared_ptr<Effect> effect;
    switch (const auto type = settings.type)
    {
        case EffectType::eq:          effect = std::make_shared<Equalizer>(); break;
        case EffectType::compressor:  effect = std::make_shared<Compressor>(); break;
        case EffectType::saturator:   effect = std::make_shared<Saturator>(); break;
        case EffectType::delay:       effect = std::make_shared<Delay>(); break;
        case EffectType::reverb:      effect = std::make_shared<Reverb>(); break;
        case EffectType::limiter:     effect = std::make_shared<Limiter>(); break;
        case EffectType::shaper:      effect = makeShaper(); break;
        case EffectType::comb:        effect = makeComb(); break;
        case EffectType::tonal:       effect = makeTonal(); break;
        case EffectType::loudness:    effect = makeLoudness(); break;
        case EffectType::dynamicEq:   effect = makeDynamicEq (settings.values[dyn::linear] > 0.5f); break;
        default:
            for (auto* make : { makeTone, makeDirt, makeSpace, makeMotion, makeVoice })
                if (effect == nullptr)
                    effect = make (type);
    }
    effect->isLive = live;
    effect->prepare (sampleRate);
    return effect;
}

} // namespace deadbeat
