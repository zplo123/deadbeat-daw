#include "EffectParts.h"

// Motion, and the weird ones.
namespace deadbeat::parts
{

namespace
{
    float sine (double phase)    { return (float) std::sin (2.0 * pi * phase); }

    class Chorus final : public Effect
    {
    public:
        Chorus() : Effect (EffectType::chorus) {}

    private:
        void allocate() override
        {
            for (auto& line : lines)
                line.allocate (0.05 * rate);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            base = 0.0f;
        }

        void run (float* left, float* right, int count) override
        {
            const auto speed = values[0] / rate;
            const auto target = (float) (values[2] * 0.001 * rate);
            Ramp middle { base == 0.0f ? target : base };
            middle.aim (target, count);
            const auto swing = juce::jmin (0.8f, values[1] * 0.008f) * (float) (juce::jmin (6.0f, values[2]) * 0.001 * rate);
            const auto wide = values[3] * 0.01f;

            for (int i = 0; i < count; ++i)
            {
                phase = wrap (phase + speed);
                const auto delay = middle.next();
                std::array<float, 2> out;
                for (size_t side = 0; side < 2; ++side)
                {
                    lines[side].write ((side == 0 ? left : right)[i]);
                    out[side] = 0.0f;
                    for (int v = 0; v < 3; ++v)
                        out[side] += lines[side].at (2.0f + delay * (1.0f + 0.13f * (float) v) + swing * (1.0f + sine (wrap (phase * (1.0 + 0.07 * v) + v / 3.0 + (double) side * 0.25))));
                    out[side] *= 0.5f;
                }
                const auto centre = 0.5f * (out[0] + out[1]), edge = 0.5f * wide * (out[0] - out[1]);
                left[i] = centre + edge;
                right[i] = centre - edge;
            }
            base = middle.value;
        }

        std::array<SmoothLine, 2> lines;
        double phase = 0.0;
        float base = 0.0f;
    };

    //==========================================================================
    class Flanger final : public Effect
    {
    public:
        Flanger() : Effect (EffectType::flanger) {}

    private:
        void allocate() override
        {
            for (auto& line : lines)
                line.allocate (0.025 * rate);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            base = 0.0f;
        }

        void run (float* left, float* right, int count) override
        {
            const auto speed = values[0] / rate;
            const auto target = (float) (values[2] * 0.001 * rate);
            Ramp middle { base == 0.0f ? target : base };
            middle.aim (target, count);
            const auto depth = values[1] * 0.0095f, again = values[3] * 0.01f;
            const auto apart = values[4] * 0.005;

            for (int i = 0; i < count; ++i)
            {
                phase = wrap (phase + speed);
                const auto delay = middle.next();
                for (size_t side = 0; side < 2; ++side)
                {
                    auto& data = (side == 0 ? left : right)[i];
                    auto& line = lines[side];
                    const auto echo = line.at (2.0f + delay * (1.0f + depth * sine (wrap (phase + (double) side * apart))));
                    line.write (data + again * echo);
                    data = echo;
                }
            }
            base = middle.value;
        }

        std::array<SmoothLine, 2> lines;
        double phase = 0.0;
        float base = 0.0f;
    };

    //==========================================================================
    class Phaser final : public Effect
    {
    public:
        Phaser() : Effect (EffectType::phaser) {}

    private:
        void clear() override    { state = {}; echo = {}; amount = {}; }

        void run (float* left, float* right, int count) override
        {
            constexpr size_t stages[] { 4, 6, 8, 12 };
            const auto numStages = stages[juce::roundToInt (values[4])];
            const auto again = values[3] * 0.01f;
            phase = wrap (phase + values[0] * count / rate);

            for (size_t side = 0; side < 2; ++side)
            {
                const auto hz = juce::jlimit (20.0, rate * 0.45, values[2] * std::exp2 (0.025 * values[1] * sine (wrap (phase + (double) side * values[5] * 0.005))));
                const auto t = std::tan (pi * hz / rate);
                const auto target = (float) ((t - 1.0) / (t + 1.0));
                Ramp a { amount[side] == 0.0f ? target : amount[side] };
                a.aim (target, count);
                auto* data = side == 0 ? left : right;
                for (int i = 0; i < count; ++i)
                {
                    const auto c = a.next();
                    auto x = data[i] + again * echo[side];
                    for (size_t s = 0; s < numStages; ++s)
                    {
                        auto& z = state[side][s];
                        const auto y = c * x + z;
                        z = x - c * y;
                        x = y;
                    }
                    echo[side] = x;
                    data[i] = x;
                }
                amount[side] = a.value;
            }
        }

        std::array<std::array<float, 12>, 2> state {};
        std::array<float, 2> echo {}, amount {};
        double phase = 0.0;
    };

    //==========================================================================
    // Tremolo moves the volume in time with the song. Auto-pan does the same with the two sides taking turns.
    class Swing final : public Effect
    {
    public:
        explicit Swing (EffectType t) : Effect (t) {}

    private:
        void clear() override    { gains = { 1.0f, 1.0f }; }

        void run (float* left, float* right, int count) override
        {
            const auto beats = syncBeats[(size_t) juce::roundToInt (values[0])];
            const auto step = tempo / 60.0 / rate / beats;
            if (songBeat >= 0.0)
                phase = wrap (songBeat / beats);
            const auto depth = values[1] * 0.01f, glide = decay (0.0012, rate);
            const auto shape = juce::roundToInt (values[2]);
            const auto level = [shape] (double p)
            {
                switch (shape)
                {
                    case 0:  return 0.5f + 0.5f * (float) std::cos (2.0 * pi * p);
                    case 1:  return (float) std::abs (2.0 * p - 1.0);
                    case 2:  return p < 0.5 ? 1.0f : 0.0f;
                    default: return (float) (1.0 - p);
                }
            };

            for (int i = 0; i < count; ++i)
            {
                phase = wrap (phase + step);
                const auto l = level (phase), r = type == EffectType::autoPan ? 1.0f - l : l;
                gains[0] += (1.0f - glide) * (1.0f - depth * (1.0f - l) - gains[0]);
                gains[1] += (1.0f - glide) * (1.0f - depth * (1.0f - r) - gains[1]);
                left[i] *= gains[0];
                right[i] *= gains[1];
            }
        }

        std::array<float, 2> gains { 1.0f, 1.0f };
        double phase = 0.0;
    };

    //==========================================================================
    class PitchShift final : public Effect
    {
    public:
        PitchShift() : Effect (EffectType::pitchShift) {}

    private:
        void allocate() override
        {
            for (auto& s : shifters)
                s.allocate (rate);
        }

        void clear() override
        {
            for (auto& s : shifters)
                s.clear();
        }

        void run (float* left, float* right, int count) override
        {
            const auto ratio = std::exp2 ((values[0] + values[1] * 0.01f) / 12.0f), window = (float) (values[2] * 0.001 * rate);
            for (int i = 0; i < count; ++i)
            {
                left[i] = shifters[0].next (left[i], ratio, window);
                right[i] = shifters[1].next (right[i], ratio, window);
            }
        }

        std::array<Shifter, 2> shifters;
    };

    //==========================================================================
    class RingMod final : public Effect
    {
    public:
        RingMod() : Effect (EffectType::ringMod) {}

    private:
        void run (float* left, float* right, int count) override
        {
            const auto shape = juce::roundToInt (values[1]);
            const auto wave = [shape] (double p)
            {
                // The square is rounded off, as a sharp one is mostly fizz
                return shape == 0 ? sine (p) : shape == 1 ? (float) (4.0 * std::abs (p - 0.5) - 1.0) : std::tanh (5.0f * sine (p));
            };
            const auto apart = 1.0 + values[2] * 0.0008;
            for (int i = 0; i < count; ++i)
            {
                phases[0] = wrap (phases[0] + values[0] / apart / rate);
                phases[1] = wrap (phases[1] + values[0] * apart / rate);
                left[i] *= wave (phases[0]);
                right[i] *= wave (phases[1]);
            }
        }

        std::array<double, 2> phases {};
    };

    //==========================================================================
    // Finds the note being sung and plays it back at the nearest one in the key.
    //
    // The voice is read from a delay line, faster or slower than it went in. Every so often that runs one cycle of the
    // voice too far ahead or behind, and it skips one, which can't be heard because each cycle is like the last.
    class AutoTune final : public Effect
    {
    public:
        AutoTune() : Effect (EffectType::autoTune) {}

    private:
        enum { tune, speed, key };
        static constexpr double lowest = 65.0, highest = 1100.0;
        static constexpr float soonest = 2.0f;

        void allocate() override
        {
            latency = juce::roundToInt ((isLive ? 0.004 : 0.02) * rate);       // live, it moves about: this is the usual
            for (auto& line : lines)
                line.allocate (0.08 * rate);
            mono.allocate (0.08 * rate);
            hop = juce::roundToInt (0.005 * rate);

            // The search is done at about 12 kHz, then finished at the full rate
            factor = juce::jmax (1, juce::roundToInt (rate / 12000.0));
            const auto slowRate = rate / factor;
            window = (size_t) (0.025 * slowRate);
            maxLag = (size_t) std::ceil (slowRate / lowest);
            minLag = (size_t) (slowRate / highest);
            slow.allocate ((double) (window + maxLag + 8));
            recent.resize (juce::jmax (window + maxLag + 2, (size_t) (0.04 * rate) + 64));
            difference.resize (maxLag + 2);
        }

        void clear() override
        {
            for (auto* line : { (Line*) &lines[0], (Line*) &lines[1], &mono, &slow })
                line->clear();
            gathered = 0.0f;
            numGathered = sinceHop = 0;
            place = isLive ? soonest : (float) latency + 1.0f;
            fade = 1.0f;
            period = 0.0f;
            shift = 0.0;
            ratio = 1.0f;
            held = -1;
            heard.fill ({});
            newest = 0;
            clock = 0;
        }

        void run (float* left, float* right, int count) override
        {
            const auto home = (float) latency + 1.0f;
            aim();
            for (int i = 0; i < count; ++i)
            {
                ++clock;
                lines[0].write (left[i]);
                lines[1].write (right[i]);
                const auto both = 0.5f * (left[i] + right[i]);
                mono.write (both);
                gathered += both;
                if (++numGathered == factor)
                {
                    slow.write (std::exchange (gathered, 0.0f) / (float) factor);
                    numGathered = 0;
                }
                if (++sinceHop >= hop)
                {
                    sinceHop = 0;
                    follow();
                    aim();
                }

                place += 1.0f - ratio;
                if (fade >= 1.0f && isLive)
                    keepClose();
                else if (fade >= 1.0f)
                {
                    if (period > 0.0f && std::abs (place - home) > 0.5f * period)
                        skip (place > home ? -period : period, period);
                    else if (period <= 0.0f && std::abs (place - home) > 0.5f)
                        skip (home - place, (float) (0.006 * rate));     // back in time, while there's no note to skip cycles of
                }

                // The pitch can jump part way through a fade, and there's nothing to read from the future
                place = juce::jmax (place, soonest);
                left[i] = lines[0].at (place);
                right[i] = lines[1].at (place);
                if (fade < 1.0f)
                {
                    const auto old = juce::jmax (place + behind, soonest);
                    fade = juce::jmin (1.0f, fade + fadeStep);
                    left[i] += (1.0f - fade) * (lines[0].at (old) - left[i]);
                    right[i] += (1.0f - fade) * (lines[1].at (old) - right[i]);
                }
            }
        }

        // Live, it stays within a cycle of what's being sung right now, instead of waiting to see what comes next
        void keepClose()
        {
            const auto length = 0.5f * period;
            const auto closest = soonest + juce::jmax (0.0f, ratio - 1.0f) * length;       // so it can't catch up with the present mid-fade
            if (period <= 0.0f)
            {
                if (place > soonest + 0.5f)
                    skip (soonest - place, (float) (0.004 * rate));
            }
            else if (place < closest)
                skip (period, length);
            else if (place > closest + period)
                skip (-period, length);
        }

        void skip (float by, float length)
        {
            place += by;
            behind = -by;
            fade = 0.0f;
            fadeStep = 1.0f / juce::jmax (1.0f, length);
        }

        // What's coming out now went in a while ago, so it's moved by what was found then. Otherwise a quick vibrato gets
        // corrected late, and comes through.
        void aim()
        {
            const auto playing = (double) clock - place;
            const auto* later = &heard[newest];
            ratio = (float) std::exp2 (later->shift / 12.0);
            period = later->period;
            for (size_t back = 1; back < heard.size() && later->when > playing; ++back)
            {
                const auto& earlier = heard[(newest + heard.size() - back) % heard.size()];
                const auto along = juce::jlimit (0.0, 1.0, (playing - earlier.when) / juce::jmax (1.0, later->when - earlier.when));
                ratio = (float) std::exp2 ((earlier.shift + along * (later->shift - earlier.shift)) / 12.0);
                period = along < 0.5 ? earlier.period : later->period;
                later = &earlier;
            }
        }

        // Every 5 ms: which note is it, and where should it be?
        void follow()
        {
            const auto cycle = findPeriod();
            newest = (newest + 1) % heard.size();
            if (cycle <= 0.0f)
            {
                held = -1;
                shift = 0.0;
                heard[newest] = { (double) clock - 0.01 * rate, 0.0, 0.0f };
                return;
            }

            const auto note = 69.0 + 12.0 * std::log2 (rate / cycle / 440.0);
            const auto choice = juce::roundToInt (values[key]);
            const auto notes = choice == 0 ? songKey : choice == 1 ? 0xfff : notesOf ((choice - 2) % 12, choice < 14);
            const auto fits = [notes] (int n) { return ((notes >> ((n + 120) % 12)) & 1) != 0; };
            auto nearest = juce::roundToInt (note);
            auto distance = 100.0;
            for (int n = (int) note - 12; n <= (int) note + 13; ++n)
                if (fits (n) && std::abs (note - n) < distance)
                {
                    distance = std::abs (note - n);
                    nearest = n;
                }
            // A note right between two doesn't flicker
            if (held < 0 || ! fits (held) || std::abs (note - held) > std::abs (note - nearest) + 0.2)
                held = nearest;

            const auto wanted = juce::jlimit (-7.0, 7.0, (held - note) * values[tune] * 0.01);
            const auto slowness = juce::square (1.0 - values[speed] * 0.01) * 0.3;
            shift = slowness < 1.0e-4 ? wanted : wanted + (shift - wanted) * std::exp (-hop / rate / slowness);
            heard[newest] = { (double) clock - 0.5 * ((double) getSpan ((size_t) cycle) + cycle), shift, cycle };     // the middle of what was compared
        }

        size_t getSpan (size_t lag) const    { return juce::jlimit ((size_t) (0.006 * rate), (size_t) (0.02 * rate), lag * 2); }

        static int notesOf (int root, bool minor)
        {
            const auto scale = minor ? 0b010110101101 : 0b101010110101;    // bit 0 is the root
            return ((scale << root) | (scale >> (12 - root))) & 0xfff;
        }

        // How long one cycle of the voice is, in samples, or 0 if it isn't a clear note. This is the YIN method.
        float findPeriod()
        {
            const auto length = window + maxLag + 1;
            for (size_t i = 0; i < length; ++i)
                recent[i] = slow.read (length - i);

            const auto* latest = recent.data() + length - window;
            auto energy = 0.0f;
            for (size_t j = 0; j < window; ++j)
                energy += latest[j] * latest[j];
            if (energy < 1.0e-7f * (float) window)
                return 0.0f;

            auto total = 0.0f;
            for (size_t lag = 1; lag <= maxLag + 1; ++lag)
            {
                const auto d = compare (latest, latest - lag, window);
                total += d;
                difference[lag] = total > 0.0f ? d * (float) lag / total : 1.0f;
            }

            // The first dip that's deep enough, rather than the deepest, which can be several cycles long
            auto best = minLag;
            for (auto lag = minLag; lag <= maxLag; ++lag)
            {
                if (difference[lag] < 0.12f)
                {
                    best = lag;
                    while (best < maxLag && difference[best + 1] < difference[best])
                        ++best;
                    break;
                }
                if (difference[lag] < difference[best])
                    best = lag;
            }
            if (difference[best] > (heard[newest].period > 0.0f ? 0.4f : 0.25f))
                return 0.0f;

            // Again at the full rate, just around there
            const auto around = (size_t) best * (size_t) factor, reach = (size_t) factor + 1;
            const auto span = getSpan (around);
            const auto full = juce::jmin (recent.size(), span + around + reach + 2);
            for (size_t i = 0; i < full; ++i)
                recent[i] = mono.read (full - i);
            const auto* now = recent.data() + full - span;
            const auto at = [&] (size_t lag) { return compare (now, now - lag, span); };
            auto closest = around > reach + 2 ? around - reach : (size_t) 2;
            auto least = at (closest);
            for (auto lag = closest + 1; lag <= around + reach; ++lag)
                if (const auto d = at (lag); d < least)
                {
                    least = d;
                    closest = lag;
                }
            const auto before = at (closest - 1), after = at (closest + 1), bend = before - 2.0f * least + after;
            return (float) closest + (bend > 0.0f ? juce::jlimit (-1.0f, 1.0f, 0.5f * (before - after) / bend) : 0.0f);
        }

        static float compare (const float* a, const float* b, size_t count)
        {
            std::array<float, 4> sums {};
            size_t j = 0;
            for (; j + 4 <= count; j += 4)
                for (size_t k = 0; k < 4; ++k)
                    sums[k] += (a[j + k] - b[j + k]) * (a[j + k] - b[j + k]);
            return sums[0] + sums[1] + sums[2] + sums[3];
        }

        struct Heard { double when = -1.0e9, shift = 0.0; float period = 0.0f; };

        std::array<SmoothLine, 2> lines;
        Line mono, slow;
        std::array<Heard, 12> heard {};
        size_t newest = 0;
        juce::int64 clock = 0;
        std::vector<float> recent, difference;
        size_t window = 1, minLag = 1, maxLag = 1;
        int factor = 1, numGathered = 0, hop = 1, sinceHop = 0, held = -1;
        float gathered = 0.0f, place = 0.0f, behind = 0.0f, fade = 1.0f, fadeStep = 1.0f, period = 0.0f, ratio = 1.0f;
        double shift = 0.0;
    };

    //==========================================================================
    // Near the end of each bar, or however often, one slice of sound repeats until the bar is over.
    class Stutter final : public Effect
    {
    public:
        Stutter() : Effect (EffectType::stutter) {}

    private:
        void allocate() override
        {
            for (auto& s : slice)
                s.assign ((size_t) (3.1 * rate), 0.0f);   // one beat at the slowest tempo
        }

        void clear() override    { kept = -1; written = 0; }

        void run (float* left, float* right, int count) override
        {
            constexpr double windows[] { 1.0, 2.0, 4.0, 8.0, 16.0 };
            const auto every = windows[juce::roundToInt (values[1])], length = juce::jmin (every, syncBeats[(size_t) juce::roundToInt (values[0])]);
            const auto perSample = tempo / 60.0 / rate;
            const auto start = every - juce::jmax (length, every * values[2] * 0.01);
            const auto samples = juce::jmin ((double) slice[0].size() - 1.0, length / perSample);
            const auto soften = 0.002 * rate;
            const auto keep = std::exp2 (-values[3] * 0.03f);
            if (songBeat >= 0.0)
                clock = songBeat;

            for (int i = 0; i < count; ++i, clock += perSample)
            {
                const auto window = (std::int64_t) std::floor (clock / every + 1.0e-9);
                const auto into = clock - (double) window * every - start;
                if (into < 0.0 || values[2] <= 0.0f)
                {
                    // Eases back in after a repeat was cut short
                    recover = juce::jmin (1.0, recover + 1.0 / soften);
                    left[i] *= (float) recover;
                    right[i] *= (float) recover;
                    continue;
                }

                const auto turn = (int) (into / length);
                const auto at = juce::jmin (samples, (into - turn * length) / perSample);
                const auto edge = (float) juce::jlimit (0.0, 1.0, juce::jmin (at / soften, (samples - at) / soften));

                if (turn == 0)
                {
                    if (std::exchange (kept, window) != window)
                        written = 0;
                    const auto place = juce::jmin (slice[0].size() - 1, (size_t) at);
                    slice[0][place] = left[i];
                    slice[1][place] = right[i];
                    written = juce::jmax (written, place + 1);
                    const auto end = (float) juce::jlimit (0.0, 1.0, (samples - at) / soften);
                    left[i] *= end * (float) recover;
                    right[i] *= end * (float) recover;
                    recover = juce::jmin (1.0, recover + 1.0 / soften);
                }
                else if (kept == window)
                {
                    const auto gain = edge * std::pow (keep, (float) turn);
                    const auto place = juce::jmin (slice[0].size() - 1, (size_t) at);
                    const auto there = place < written;
                    left[i] = there ? gain * slice[0][place] : 0.0f;
                    right[i] = there ? gain * slice[1][place] : 0.0f;
                    recover = 0.0;
                }
            }
        }

        std::array<std::vector<float>, 2> slice;
        std::int64_t kept = -1;
        size_t written = 0;
        double clock = 0.0, recover = 1.0;
    };

    //==========================================================================
    class Vinyl final : public Effect
    {
    public:
        Vinyl() : Effect (EffectType::vinyl) {}

    private:
        enum { crackle, hiss, warp, wear };

        void allocate() override
        {
            latency = juce::roundToInt (0.008 * rate);
            for (auto& line : lines)
                line.allocate (2.0 * latency + 8.0);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            state = {};
            company = {};
            pop = {};
            offset = 0.0f;
        }

        void update() override
        {
            const auto worn = values[wear] * 0.01;
            filters = { makeCut (false, juce::jmin (rate * 0.45, 19000.0 * std::pow (0.16, worn)), 0.7071, rate), makeCut (true, 20.0 + 160.0 * worn * worn, 0.7071, rate) };
            dust = makeBand (2400.0, 0.6, rate);
        }

        void run (float* left, float* right, int count) override
        {
            // One lap of a 33 rpm record takes 1.8 seconds
            lap = wrap (lap + count / rate / 1.8);
            Ramp drift { offset };
            drift.aim ((float) (rate * 0.0065 * juce::square (values[warp] * 0.01) * (0.8 * sine (lap) + 0.2 * sine (wrap (lap * 3.0)))), count);

            const auto often = (float) (juce::square (values[crackle] * 0.01) * 28.0 / rate), popLevel = 0.05f + 0.2f * values[crackle] * 0.01f;
            const auto soft = juce::square (values[hiss] * 0.01f) * 0.03f;
            const auto fall = decay (0.0007, rate);
            for (int i = 0; i < count; ++i)
            {
                const auto here = company.next (juce::jmax (std::abs (left[i]), std::abs (right[i])), rate);
                const auto at = (float) latency + drift.next() + 1.0f;
                for (size_t side = 0; side < 2; ++side)
                {
                    auto& data = (side == 0 ? left : right)[i];
                    lines[side].write (data);
                    auto y = lines[side].at (at);
                    for (size_t f = 0; f < filters.size(); ++f)
                        y = state[side][f].next (filters[f], y);

                    if (0.5f + 0.5f * random.next() < often)
                        pop[side] += juce::square (random.next()) * random.next() * popLevel * 6.0f;
                    pop[side] *= fall;
                    data = y + here * (state[side][2].next (dust, random.next() * soft + pop[side]));
                }
            }
            offset = drift.value;
        }

        std::array<SmoothLine, 2> lines;
        std::array<Biquad, 2> filters;
        Biquad dust;
        std::array<std::array<BiquadState, 3>, 2> state {};
        std::array<float, 2> pop {};
        Presence company;
        Noise random;
        double lap = 0.0;
        float offset = 0.0f;
    };

    //==========================================================================
    // Measures the sound in bands, and shapes a built-in chord with them.
    class Vocoder final : public Effect
    {
    public:
        Vocoder() : Effect (EffectType::vocoder) {}

    private:
        enum { note, chord, breath, speed, tone, output };
        static constexpr size_t numBands = 20;

        void clear() override
        {
            voice = carrier = {};
            loudness = {};
        }

        void update() override
        {
            for (size_t b = 0; b < numBands; ++b)
            {
                const auto along = (double) b / (numBands - 1);
                bands[b] = makeBand (juce::jmin (rate * 0.45, 110.0 * std::pow (80.0, along)), 4.2, rate);
                weights[b] = decibels ((float) ((along - 0.5) * 0.3 * values[tone]));
            }
        }

        void run (float* left, float* right, int count) override
        {
            static constexpr std::array<std::array<int, 4>, 5> chords { { { 0, 0, 0, 0 }, { 0, 7, 12, 7 }, { 0, 3, 7, 12 }, { 0, 4, 7, 12 }, { -12, 0, 12, 0 } } };
            const auto& notes = chords[(size_t) juce::roundToInt (values[chord])];
            std::array<double, 4> steps;
            for (size_t i = 0; i < steps.size(); ++i)
                steps[i] = 440.0 * std::exp2 ((std::round (values[note]) + notes[i] - 69 + (i % 2 == 0 ? 0.04 : -0.05)) / 12.0) / rate;

            const auto follow = decay (values[speed] * 0.001 * 0.5, rate);
            const auto air = values[breath] * 0.01f, level = decibels (values[output]) * 14.0f;

            for (int i = 0; i < count; ++i)
            {
                const auto in = 0.5f * (left[i] + right[i]);
                float sound = 0.0f;
                for (size_t v = 0; v < steps.size(); ++v)
                {
                    // A saw with its corner rounded, so high notes stay clean
                    auto& p = phases[v];
                    p = wrap (p + steps[v]);
                    auto saw = (float) (2.0 * p - 1.0);
                    if (p < steps[v])              { const auto t = (float) (p / steps[v]) - 1.0f; saw += t * t; }
                    else if (p > 1.0 - steps[v])   { const auto t = (float) ((p - 1.0) / steps[v]) + 1.0f; saw -= t * t; }
                    sound += 0.25f * saw;
                }
                const auto rush = random.next();
                sound = sound * (1.0f - 0.7f * air) + 0.5f * air * rush;

                float out = 0.0f;
                for (size_t b = 0; b < numBands; ++b)
                {
                    const auto x = std::abs (voice[b][1].next (bands[b], voice[b][0].next (bands[b], in)));
                    loudness[b] = x + follow * (loudness[b] - x);

                    // The top bands get noise mixed in, which is what makes an S sound like one
                    const auto source = b + 5 > numBands ? 0.4f * sound + 0.35f * rush : sound;
                    out += weights[b] * loudness[b] * carrier[b][1].next (bands[b], carrier[b][0].next (bands[b], source));
                }
                left[i] = right[i] = level * out;
            }
        }

        std::array<Biquad, numBands> bands;
        std::array<float, numBands> weights {}, loudness {};
        std::array<std::array<BiquadState, 2>, numBands> voice {}, carrier {};
        std::array<double, 4> phases { 0.0, 0.3, 0.55, 0.8 };
        Noise random;
    };
}

std::shared_ptr<Effect> makeMotion (EffectType type)
{
    switch (type)
    {
        case EffectType::chorus:      return std::make_shared<Chorus>();
        case EffectType::flanger:     return std::make_shared<Flanger>();
        case EffectType::phaser:      return std::make_shared<Phaser>();
        case EffectType::tremolo:
        case EffectType::autoPan:     return std::make_shared<Swing> (type);
        case EffectType::pitchShift:  return std::make_shared<PitchShift>();
        case EffectType::ringMod:     return std::make_shared<RingMod>();
        case EffectType::stutter:     return std::make_shared<Stutter>();
        case EffectType::vinyl:       return std::make_shared<Vinyl>();
        case EffectType::vocoder:     return std::make_shared<Vocoder>();
        case EffectType::autoTune:    return std::make_shared<AutoTune>();
        default:                      return nullptr;
    }
}

} // namespace deadbeat::parts
