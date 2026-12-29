#include "DynamicEq.h"
#include "Filters.h"
#include "Loudness.h"

namespace deadbeat
{

//==============================================================================
void SoundScope::write (const float* before, const float* after, int count)
{
    auto at = position.load (std::memory_order_relaxed);
    for (int i = 0; i < count; ++i, ++at)
    {
        in[at % size].store (before[i], std::memory_order_relaxed);
        out[at % size].store (after[i], std::memory_order_relaxed);
    }
    position.store (at, std::memory_order_release);
}

void SoundScope::clear()
{
    for (auto* side : { &in, &out })
        for (auto& x : *side)
            x.store (0.0f, std::memory_order_relaxed);
    for (auto& m : moved)
        m.store (0.0f, std::memory_order_relaxed);
}

void SoundScope::read (const std::array<std::atomic<float>, size>& from, float* to, int count) const
{
    const auto end = position.load (std::memory_order_acquire);
    for (int i = 0; i < count; ++i)
        to[i] = from[(end - (std::uint32_t) (count - i)) % size].load (std::memory_order_relaxed);
}

//==============================================================================
namespace dyn
{

EffectInfo makeInfo()
{
    using U = EffectParam::Unit;
    static std::deque<std::string> words;                                  // names have to outlive everything
    const auto say = [] (const juce::String& s) { return words.emplace_back (s.toStdString()).c_str(); };
    const juce::StringArray offOn { "Off", "On" };

    EffectInfo info { "dynamicEq", "Dynamic EQ", {}, mix };
    constexpr std::array<float, numBands> places { 100, 400, 2500, 8000, 1000, 5000 };
    constexpr std::array<int, numBands> shapes { lowShelf, bell, bell, highShelf, bell, bell };
    for (int b = 0; b < numBands; ++b)
    {
        const auto add = [&] (const char* key, const char* label, float low, float high, float initial, float middle, U unit, juce::StringArray choices = {})
        {
            info.params.push_back ({ say (key + juce::String (b + 1)), say ("Band " + juce::String (b + 1) + " " + label), low, high, initial, middle, unit, choices });
        };
        add ("on", "on", 0, 1, b < 4 ? 1.0f : 0.0f, 0.5f, U::choice, offOn);
        add ("shape", "shape", 0, 2, (float) shapes[(size_t) b], 1, U::choice, { "Low shelf", "Bell", "High shelf" });
        add ("freq", "freq", 20, 20000, places[(size_t) b], 632, U::hz);
        add ("gain", "gain", -18, 18, 0, 0, U::dB);
        add ("width", "width", 0.1f, 12, b < 4 && shapes[(size_t) b] != bell ? 0.7f : 1.0f, 1.2f, U::plain);
        add ("moves", "dynamics", 0, 1, 0, 0.5f, U::choice, offOn);
        add ("when", "when", 0, 1, 0, 0.5f, U::choice, { "Above", "Below" });
        add ("threshold", "threshold", -80, 0, -24, -30, U::dB);
        add ("ratio", "ratio", 0.5f, 20, 3, 3, U::ratio);
        add ("attack", "attack", 0.1f, 500, 10, 20, U::ms);
        add ("release", "release", 10, 5000, 120, 250, U::ms);
    }

    juce::StringArray slopeNames;
    for (const auto s : slopes)
        slopeNames.add (juce::String (s) + " dB");
    const std::vector<EffectParam> rest {
        { "lowCut",        "Low cut",         lowCutOff, 2000, lowCutOff, 120, U::hz },
        { "lowSlope",      "Low cut slope",   0, 6, 3, 3, U::choice, slopeNames },
        { "highCut",       "High cut",        200, highCutOff, highCutOff, 5000, U::hz },
        { "highSlope",     "High cut slope",  0, 6, 1, 3, U::choice, slopeNames },
        { "wide",          "Whole dynamics",  0, 1, 0, 0.5f, U::choice, offOn },
        { "wideThreshold", "Whole threshold", -80, 0, -18, -30, U::dB },
        { "wideRatio",     "Whole ratio",     0.5f, 20, 2, 3, U::ratio },
        { "wideAttack",    "Whole attack",    0.1f, 500, 20, 20, U::ms },
        { "wideRelease",   "Whole release",   10, 5000, 200, 250, U::ms },
        { "channels",      "Works on",        0, 4, 0, 2, U::choice, { "Stereo", "Middle", "Sides", "Left", "Right" } },
        { "linear",        "Linear phase",    0, 1, 0, 0.5f, U::choice, offOn },
        { "match",         "Match loudness",  0, 1, 0, 0.5f, U::choice, offOn },
        { "listen",        "Listen",          0, 7, 0, 3.5f, U::choice, { "Off", "Band 1", "Band 2", "Band 3", "Band 4", "Band 5", "Band 6", "Changes" } },
        { "output",        "Output",          -18, 18, 0, 0, U::dB },
        { "mix",           "Mix",             0, 100, 100, 50, U::percent } };
    info.params.insert (info.params.end(), rest.begin(), rest.end());
    jassert ((int) info.params.size() == count && count <= maxEffectParams);
    return info;
}

// Where a frequency falls against a filter's own. The quick filters are squeezed a little towards the top, and linear phase isn't.
static double getPlace (double hz, double centre, double rate, bool isLinear)
{
    if (isLinear)
        return hz / centre;
    const auto bend = [rate] (double f) { return std::tan (parts::pi * juce::jlimit (0.0001, 0.4999, f / rate)); };
    return bend (hz) / bend (centre);
}

// How much more power gets through, for a gain of a squared
static double getPower (int shape, double w, double a, double q)
{
    const auto square = [] (double x) { return x * x; };
    if (shape == bell)
        return (square (1.0 - w * w) + square (a * w / q)) / (square (1.0 - w * w) + square (w / (a * q)));
    if (shape == lowShelf)
        w *= std::sqrt (a);
    else
        w = std::sqrt (a) / juce::jmax (1.0e-9, w);                        // a high shelf is a low one mirrored
    return (square (a * a - w * w) + square (a * w / q)) / (square (1.0 - w * w) + square (w / q));
}

static double toDb (double power)    { return 10.0 * std::log10 (juce::jmax (1.0e-20, power)); }

double getBand (const EffectValues& v, int b, double hz, double rate, double moved)
{
    const auto get = [&] (int p) { return (double) v[(size_t) band (b, p)]; };
    if (get (on) < 0.5)
        return 0.0;
    return toDb (getPower (juce::roundToInt (get (shape)), getPlace (hz, get (freq), rate, v[linear] > 0.5f), std::pow (10.0, (get (gain) + moved) / 40.0), get (width)));
}

double getCuts (const EffectValues& v, double hz, double rate)
{
    double db = 0.0;
    const auto cut = [&] (bool low)
    {
        const auto order = slopes[(size_t) juce::roundToInt (v[low ? lowSlope : highSlope])] / 6;
        const auto w = getPlace (hz, v[low ? lowCut : highCut], rate, v[linear] > 0.5f);
        db -= toDb (1.0 + std::pow (low ? 1.0 / juce::jmax (1.0e-6, w) : w, 2.0 * order));
    };
    if (v[lowCut] > lowCutOff)
        cut (true);
    if (v[highCut] < highCutOff)
        cut (false);
    return db;
}

double getCurve (const EffectValues& v, double hz, double rate, const Moves& moves)
{
    auto db = getCuts (v, hz, rate);
    for (int b = 0; b < numBands; ++b)
        db += getBand (v, b, hz, rate, moves[(size_t) b]);
    return db;
}

} // namespace dyn

//==============================================================================
namespace
{
    using namespace parts;

    // A new slope fades in over the old one
    struct FadingCut
    {
        Cut now, before;
        float fade = 1.0f;

        void clear()                                { now.states = before.states = {}; now.single = before.single = {}; fade = 1.0f; }

        void set (bool low, int order, double g)
        {
            if (order != now.order && fade >= 1.0f)
            {
                before = now;
                now.states = {};
                now.single = {};
                fade = 0.0f;
                now.set (low, order, g);
            }
            else
                now.set (low, now.order == order ? order : now.order, g);
        }

        void run (double* const* sides, int first, int last, int count, float step)
        {
            if (now.order == 0 && fade >= 1.0f)
                return;
            for (int i = 0; i < count; ++i)
            {
                for (int side = first; side < last; ++side)
                {
                    const auto in = sides[side][i], wanted = now.next ((size_t) side, in);
                    sides[side][i] = fade >= 1.0f ? wanted : wanted + (1.0 - fade) * (before.next ((size_t) side, in) - wanted);
                }
                fade = juce::jmin (1.0f, fade + step);
            }
        }
    };

    // How far a level is moved by crossing a threshold. A ratio over 1 brings it closer to there, and one under 1 takes it further away.
    float getMove (float level, float threshold, float ratio, bool below)
    {
        const auto slope = 1.0f - 1.0f / ratio;
        if (! below)
            return juce::jlimit (-36.0f, 12.0f, -slope * juce::jmax (0.0f, level - threshold));
        const auto awake = juce::jlimit (0.0f, 1.0f, (level + 90.0f) / 20.0f);          // or it would turn up the hiss between sounds
        return juce::jlimit (-36.0f, 12.0f * awake, slope * juce::jmax (0.0f, threshold - level));
    }

    // Filters sound by turning it into its frequencies and back, a piece at a time with the pieces fading into each other, so nothing
    // is shifted in time against anything else. What it costs is having to wait for the sound that's still to come.
    class LinearFilter
    {
    public:
        void allocate (double rate)
        {
            const auto order = rate < 60000.0 ? 13 : rate < 120000.0 ? 14 : 15;
            fft = std::make_unique<juce::dsp::FFT> (order);
            size = 1 << order;
            hop = size / 8;
            for (auto* v : { &history, &spectrum, &scratch })
                v->assign ((size_t) size, {});
            sum.assign ((size_t) (hop * 2), {});
            gains.assign ((size_t) size, 1.0f);
            window.resize ((size_t) (hop * 2));
            for (size_t i = 0; i < window.size(); ++i)
                window[i] = 0.5f - 0.5f * (float) std::cos (2.0 * pi * ((double) i + 0.5) / (double) window.size());
            // Several of these shouldn't all have their work to do at the same moment
            static std::atomic<int> turn { 0 };
            offset = (turn++ * 5 % 32) * hop / 32;
            clear();
        }

        void clear()
        {
            for (auto* v : { &history, &sum })
                std::fill (v->begin(), v->end(), std::complex<float>());
            filled = offset;
        }

        int getLatency() const                      { return size / 2 + hop; }
        int getHop() const                          { return hop; }
        int getNumBins() const                      { return size / 2 + 1; }
        double getFrequency (int bin, double rate) const    { return bin * rate / size; }

        // From a gain for each bin to a filter that's short enough
        template <typename Get>
        void design (Get&& gainAt)
        {
            for (int i = 0; i <= size / 2; ++i)
                scratch[(size_t) i] = gainAt (i);
            for (int i = 1; i < size / 2; ++i)
                scratch[(size_t) (size - i)] = scratch[(size_t) i];
            fft->perform (scratch.data(), spectrum.data(), true);
            const auto reach = size / 2 - hop;
            for (int i = 0; i < size; ++i)
            {
                const auto far = juce::jmin (i, size - i);
                const auto c = far >= reach ? 0.0f : 0.5f + 0.5f * (float) std::cos (pi * far / reach);
                spectrum[(size_t) i] = spectrum[(size_t) i].real() * c;
            }
            fft->perform (spectrum.data(), scratch.data(), false);
            for (size_t i = 0; i < gains.size(); ++i)
                gains[i] = scratch[i].real();
        }

        // Both sides go through at once, as the two halves of a complex number. Calls `turn` before each piece.
        template <typename Turn>
        void run (double* left, double* right, int count, Turn&& turn)
        {
            for (int i = 0; i < count; ++i)
            {
                history[(size_t) (size - hop + filled)] = { (float) left[i], (float) right[i] };
                const auto out = sum[(size_t) filled];
                left[i] = out.real();
                right[i] = out.imag();
                if (++filled == hop)
                {
                    turn();
                    piece();
                    filled = 0;
                }
            }
        }

    private:
        void piece()
        {
            fft->perform (history.data(), spectrum.data(), false);
            for (size_t i = 0; i < gains.size(); ++i)
                spectrum[i] *= gains[i];
            fft->perform (spectrum.data(), scratch.data(), true);
            std::copy (sum.begin() + hop, sum.end(), sum.begin());
            std::fill (sum.begin() + hop, sum.end(), std::complex<float>());
            const auto from = size / 2 - hop;
            for (int i = 0; i < hop * 2; ++i)
                sum[(size_t) i] += window[(size_t) i] * scratch[(size_t) (from + i)];
            std::copy (history.begin() + hop, history.end(), history.begin());
        }

        std::unique_ptr<juce::dsp::FFT> fft;
        std::vector<std::complex<float>> history, spectrum, scratch, sum;
        std::vector<float> gains, window;
        int size = 0, hop = 0, filled = 0, offset = 0;
    };

    //==========================================================================
    class DynamicEq final : public Effect
    {
    public:
        explicit DynamicEq (bool isLinear) : Effect (EffectType::dynamicEq), linear (isLinear) {}

        bool fits (const EffectValues& v) const override        { return isLive || (v[dyn::linear] > 0.5f) == linear; }
        const SoundScope* getSound() const override             { return isLive ? nullptr : &scope; }

    private:
        struct Band
        {
            Svf filter, part;
            std::array<Svf::State, 2> states {}, partStates {}, soloStates {};
            float there = 0.0f, peak = 0.0f, moved = 0.0f;                // how far it has faded in, and what the sound does to it
            int shape = dyn::bell;
            double g = 0.0;
        };

        void allocate() override
        {
            linear = linear && ! isLive;
            latency = 0;
            if (linear)
            {
                exact.allocate (rate);
                still.assign ((size_t) exact.getNumBins(), 1.0);
                latency = exact.getLatency();
            }
            original.allocate (latency);
            original.setDelay (latency);
            before.prepare (rate);
            after.prepare (rate);
            scope.rate = rate;
        }

        void clear() override
        {
            for (auto& b : bands)
            {
                b.states = b.partStates = b.soloStates = {};
                b.peak = b.moved = 0.0f;
                b.filter = {};
                b.there = -1.0f;                                          // starts where it's set to be
            }
            lows.clear();
            highs.clear();
            original.clear();
            if (linear)
                exact.clear();
            before.clear();
            after.clear();
            powerIn = powerOut = 0.0;
            matched = 1.0f;
            widePeak = wideMoved = 0.0f;
            volume.value = -1.0f;
            past = {};
            stale = true;
            scope.clear();
        }

        float get (int b, int p) const                          { return values[(size_t) dyn::band (b, p)]; }
        double bend (double hz) const                           { return parts::bend (hz, rate); }

        void update() override
        {
            stale = true;
            for (int i = 0; i < dyn::numBands; ++i)
            {
                auto& b = bands[(size_t) i];
                if (b.there <= 0.0f)
                    b.shape = juce::roundToInt (get (i, dyn::shape));
                b.g = bend (get (i, dyn::freq));
                b.part.setPart (b.shape, b.g, get (i, dyn::width));
            }
            const auto order = [&] (bool low)
            {
                const auto isOff = low ? values[dyn::lowCut] <= dyn::lowCutOff : values[dyn::highCut] >= dyn::highCutOff;
                return isOff ? 0 : dyn::slopes[(size_t) juce::roundToInt (values[low ? dyn::lowSlope : dyn::highSlope])] / 6;
            };
            lows.set (true, order (true), bend (values[dyn::lowCut]));
            highs.set (false, order (false), bend (values[dyn::highCut]));
        }

        // How loud each band is, and how far that moves it
        void listenIn (double* const* sides, int first, int last, int count)
        {
            const auto seconds = count / rate;
            for (int i = 0; i < dyn::numBands; ++i)
            {
                auto& b = bands[(size_t) i];
                if (get (i, dyn::on) < 0.5f || get (i, dyn::moves) < 0.5f)
                {
                    b.moved *= decay (0.02, 1.0 / seconds);
                    if (std::abs (b.moved) < 0.01f)
                        b.moved = 0.0f;
                    b.peak = 0.0f;
                    continue;
                }
                const auto fall = decay (juce::jmax (0.004, 1.0 / get (i, dyn::freq)), rate);
                for (int n = 0; n < count; ++n)
                {
                    auto now = 0.0f;
                    for (int side = first; side < last; ++side)
                        now = juce::jmax (now, (float) std::abs (b.part.next (b.partStates[(size_t) side], sides[side][n])));
                    b.peak = juce::jmax (now, b.peak * fall);
                }
                const auto wanted = getMove (20.0f * std::log10 (juce::jmax (1.0e-6f, b.peak)), get (i, dyn::threshold), get (i, dyn::ratio), get (i, dyn::when) > 0.5f);
                const auto away = std::abs (wanted) > std::abs (b.moved);
                b.moved = wanted + decay (get (i, away ? dyn::attack : dyn::release) * 0.001, 1.0 / seconds) * (b.moved - wanted);
            }
        }

        void run (float* left, float* right, int count) override
        {
            float mono[sliceSize], monoOut[sliceSize], dryLeft[sliceSize], dryRight[sliceSize];
            for (int i = 0; i < count; ++i)
                mono[i] = 0.5f * (left[i] + right[i]);
            std::copy_n (left, count, dryLeft);
            std::copy_n (right, count, dryRight);
            const auto matching = values[dyn::match] > 0.5f;
            if (matching)
                powerIn += before.add (dryLeft, dryRight, count);
            original.process (dryLeft, dryRight, count);

            // Which half of the sound it works on
            const auto channels = juce::roundToInt (values[dyn::channels]);
            const auto split = channels == dyn::middle || channels == dyn::sides;
            const auto first = channels == dyn::sides || channels == dyn::right ? 1 : 0, last = channels == dyn::middle || channels == dyn::left ? 1 : 2;
            double one[sliceSize], two[sliceSize];
            double* sides[] { one, two };
            for (int i = 0; i < count; ++i)
            {
                one[i] = split ? 0.5 * (left[i] + right[i]) : left[i];
                two[i] = split ? 0.5 * (left[i] - right[i]) : right[i];
            }

            listenIn (sides, first, last, count);
            const auto step = (float) (count / (0.012 * rate));
            for (int i = 0; i < dyn::numBands; ++i)
            {
                auto& b = bands[(size_t) i];
                const auto newShape = juce::roundToInt (get (i, dyn::shape));
                const auto wanted = get (i, dyn::on) > 0.5f && b.shape == newShape ? 1.0f : 0.0f;
                b.there = b.there < 0.0f ? wanted : b.there + juce::jlimit (-step, step, wanted - b.there);
                if (b.there == 0.0f && b.shape != newShape)
                {
                    b.shape = newShape;
                    b.part.setPart (b.shape, b.g, get (i, dyn::width));
                }
            }

            const auto listening = juce::roundToInt (values[dyn::listen]);
            const auto solo = listening >= 1 && listening <= dyn::numBands ? listening - 1 : -1;
            if (linear)
            {
                exact.run (one, two, count, [&] { redraw (solo); });
                for (int side = 0; side < 2; ++side)                       // the half it leaves alone still has to wait for the other
                    if (side < first || side >= last)
                        for (int i = 0; i < count; ++i)
                            sides[side][i] = solo >= 0 ? 0.0 : ! split ? (side == 0 ? dryLeft[i] : dryRight[i])
                                                             : 0.5 * (side == 0 ? dryLeft[i] + dryRight[i] : dryLeft[i] - dryRight[i]);
            }
            else if (solo >= 0)
            {
                auto& b = bands[(size_t) solo];
                for (int side = 0; side < 2; ++side)
                    for (int i = 0; i < count; ++i)
                        sides[side][i] = side < first || side >= last ? 0.0 : b.part.next (b.soloStates[(size_t) side], sides[side][i]);
            }
            else
                runQuick (sides, first, last, count, step);

            for (int i = 0; i < count; ++i)
            {
                left[i] = (float) (split ? one[i] + two[i] : one[i]);
                right[i] = (float) (split ? one[i] - two[i] : two[i]);
            }

            if (solo < 0)
                runWhole (left, right, count);

            // Louder nearly always sounds better, so this makes it a fair comparison
            if (matching)
            {
                powerOut += after.add (left, right, count);
                const auto keep = (double) decay (0.7, rate / count);
                powerIn *= keep;
                powerOut *= keep;
                if (powerIn > 3.0e-3 && powerOut > 1.0e-5)
                    matched += (1.0f - decay (0.15, rate / count)) * (juce::jlimit (0.125f, 8.0f, (float) std::sqrt (powerIn / powerOut)) - matched);
            }
            else
                matched += (1.0f - decay (0.05, rate / count)) * (1.0f - matched);

            const auto wanted = decibels (values[dyn::output]) * matched;
            if (volume.value < 0.0f)
                volume.value = wanted;
            volume.aim (wanted, count);
            const auto onlyChange = listening == dyn::listenToChange;
            for (int i = 0; i < count; ++i)
            {
                const auto g = volume.next();
                left[i] = onlyChange ? left[i] - dryLeft[i] : g * left[i];
                right[i] = onlyChange ? right[i] - dryRight[i] : g * right[i];
                monoOut[i] = 0.5f * (left[i] + right[i]);
            }

            if (! isLive)
            {
                scope.write (mono, monoOut, count);
                for (size_t i = 0; i < bands.size(); ++i)
                    scope.moved[i].store (bands[i].moved, std::memory_order_relaxed);
                scope.moved.back().store (wideMoved, std::memory_order_relaxed);
            }
        }

        void runQuick (double* const* sides, int first, int last, int count, float step)
        {
            const auto fade = step / (float) count;
            lows.run (sides, first, last, count, fade);
            for (int i = 0; i < dyn::numBands; ++i)
            {
                auto& b = bands[(size_t) i];
                const auto db = b.there * (get (i, dyn::gain) + b.moved);
                auto f = b.filter;
                b.filter.setBand (b.shape, b.g, db, get (i, dyn::width));
                if (std::abs (db) < 0.001f && std::abs (f.m0 - 1.0) < 0.001 && std::abs (f.m1) < 0.001 && std::abs (f.m2) < 0.001)
                    continue;

                // What comes out of it moves in a line, or a shelf would step its gain
                const auto each = 1.0 / count, d0 = (b.filter.m0 - f.m0) * each, d1 = (b.filter.m1 - f.m1) * each, d2 = (b.filter.m2 - f.m2) * each;
                for (int side = first; side < last; ++side)
                {
                    auto filter = b.filter;
                    filter.m0 = f.m0;
                    filter.m1 = f.m1;
                    filter.m2 = f.m2;
                    auto state = b.states[(size_t) side];
                    for (int n = 0; n < count; ++n)
                    {
                        filter.m0 += d0;
                        filter.m1 += d1;
                        filter.m2 += d2;
                        sides[side][n] = filter.next (state, sides[side][n]);
                    }
                    b.states[(size_t) side] = state;
                }
            }
            highs.run (sides, first, last, count, fade);
        }

        // The bands are heard this long before the sound they're in comes out, so they can be moved exactly as it does
        void redraw (int solo)
        {
            for (size_t i = past.size() - 1; i > 0; --i)
                past[i] = past[i - 1];
            for (size_t b = 0; b < bands.size(); ++b)
                past[0][b] = bands[b].moved;
            const auto all = std::exchange (stale, false) || std::exchange (soloed, solo) != solo;
            auto changed = all;
            for (size_t b = 0; b < bands.size(); ++b)
            {
                const auto move = 0.5f * (past[3][b] + past[4][b]);
                if (std::abs (move - drawn[b]) > 0.03f || (move == 0.0f && drawn[b] != 0.0f))
                {
                    drawn[b] = move;
                    changed = true;
                }
            }
            if (! changed)
                return;

            if (solo >= 0)
            {
                const double centre = get (solo, dyn::freq), q = get (solo, dyn::width);
                const auto shape = juce::roundToInt (get (solo, dyn::shape));
                return exact.design ([&] (int bin)
                {
                    const auto w = juce::jmax (1.0, exact.getFrequency (bin, rate)) / centre;
                    if (shape == dyn::bell)
                        return (float) (1.0 / std::sqrt (1.0 + q * q * (w - 1.0 / w) * (w - 1.0 / w)));
                    const auto far = shape == dyn::lowShelf ? w : 1.0 / w;
                    return (float) (1.0 / std::sqrt (1.0 + far * far * far * far));
                });
            }

            const auto isMoving = [&] (int b) { return get (b, dyn::on) > 0.5f && get (b, dyn::moves) > 0.5f; };
            const auto apply = [&] (int b, double& power, double hz)
            {
                const auto i = (size_t) b;
                power *= dyn::getPower (shapes[i], hz / centres[i], boosts[i], widths[i]);
            };
            for (int b = 0; b < dyn::numBands; ++b)
            {
                const auto i = (size_t) b;
                shapes[i] = juce::roundToInt (get (b, dyn::shape));
                centres[i] = get (b, dyn::freq);
                widths[i] = get (b, dyn::width);
                boosts[i] = std::pow (10.0, (get (b, dyn::gain) + drawn[i]) / 40.0);
            }
            if (all)
            {
                auto v = values;
                v[dyn::linear] = 1.0f;
                for (int bin = 0; bin < (int) still.size(); ++bin)
                {
                    const auto hz = juce::jmax (1.0, exact.getFrequency (bin, rate));
                    auto power = std::pow (10.0, juce::jmax (-140.0, dyn::getCuts (v, hz, rate)) * 0.1);
                    for (int b = 0; b < dyn::numBands; ++b)
                        if (get (b, dyn::on) > 0.5f && ! isMoving (b))
                            apply (b, power, hz);
                    still[(size_t) bin] = power;
                }
            }
            exact.design ([&] (int bin)
            {
                auto power = still[(size_t) bin];
                for (int b = 0; b < dyn::numBands; ++b)
                    if (isMoving (b))
                        apply (b, power, juce::jmax (1.0, exact.getFrequency (bin, rate)));
                return (float) std::sqrt (power);
            });
        }

        void runWhole (float* left, float* right, int count)
        {
            const auto isOn = values[dyn::wide] > 0.5f;
            if (! isOn && wideMoved == 0.0f)
                return;
            const auto fall = decay (0.02, rate);
            for (int i = 0; i < count; ++i)
                widePeak = juce::jmax (std::abs (left[i]), std::abs (right[i]), widePeak * fall);
            const auto wanted = isOn ? getMove (20.0f * std::log10 (juce::jmax (1.0e-6f, widePeak)), values[dyn::wideThreshold], values[dyn::wideRatio], false) : 0.0f;
            const auto away = std::abs (wanted) > std::abs (wideMoved);
            Ramp gain { decibels (wideMoved) };
            wideMoved = wanted + decay ((isOn ? values[away ? dyn::wideAttack : dyn::wideRelease] : 20.0f) * 0.001, rate / count) * (wideMoved - wanted);
            if (! isOn && std::abs (wideMoved) < 0.01f)
                wideMoved = 0.0f;
            gain.aim (decibels (wideMoved), count);
            for (int i = 0; i < count; ++i)
            {
                const auto g = gain.next();
                left[i] *= g;
                right[i] *= g;
            }
        }

        bool linear;
        LinearFilter exact;
        StereoDelayLine original;
        std::array<Band, dyn::numBands> bands;
        FadingCut lows, highs;
        KWeight before, after;
        double powerIn = 0.0, powerOut = 0.0;
        float matched = 1.0f, widePeak = 0.0f, wideMoved = 0.0f;
        Ramp volume;
        std::array<std::array<float, dyn::numBands>, 5> past {};
        std::array<float, dyn::numBands> drawn {};
        std::vector<double> still;                                        // power for each bin, from everything but the bands that move
        bool stale = true;
        int soloed = -1;
        std::array<int, dyn::numBands> shapes {};
        std::array<double, dyn::numBands> centres {}, widths {}, boosts {};
        SoundScope scope;
    };
}

std::shared_ptr<Effect> parts::makeDynamicEq (bool linear)    { return std::make_shared<DynamicEq> (linear); }

} // namespace deadbeat
