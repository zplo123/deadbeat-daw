#include "VoicePitch.h"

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
        static constexpr float soonest = 2.0f;

        void allocate() override
        {
            latency = juce::roundToInt ((isLive ? 0.004 : 0.02) * rate);       // live, it moves about: this is the usual
            for (auto& line : lines)
                line.allocate (0.08 * rate);
            voice.allocate (rate);
            hop = juce::roundToInt (0.005 * rate);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            voice.clear();
            sinceHop = 0;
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
                voice.write (0.5f * (left[i] + right[i]));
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
            const auto cycle = voice.find (heard[newest].period > 0.0f);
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
            heard[newest] = { (double) clock - 0.5 * ((double) voice.getSpan ((size_t) cycle) + cycle), shift, cycle };     // the middle of what was compared
        }

        static int notesOf (int root, bool minor)
        {
            const auto scale = minor ? 0b010110101101 : 0b101010110101;    // bit 0 is the root
            return ((scale << root) | (scale >> (12 - root))) & 0xfff;
        }

        struct Heard { double when = -1.0e9, shift = 0.0; float period = 0.0f; };

        std::array<SmoothLine, 2> lines;
        VoicePitch voice;
        std::array<Heard, 12> heard {};
        size_t newest = 0;
        juce::int64 clock = 0;
        int hop = 1, sinceHop = 0, held = -1;
        float place = 0.0f, behind = 0.0f, fade = 1.0f, fadeStep = 1.0f, period = 0.0f, ratio = 1.0f;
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
            // The dents in it go by faster than the lap, and are what bends the pitch: up to about a semitone at the most
            drift.aim ((float) (rate * values[warp] * 0.01 * (0.0036 * sine (lap) + 0.0021 * sine (wrap (lap * 3.0 + 0.2)) + 0.0009 * sine (wrap (lap * 7.0 + 0.55)))), count);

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
    // Measures a voice in narrow bands, and gives a built-in chord the same shape from moment to moment.
    //
    // The chord is evened out first, so a band is only ever as loud as it was in the voice, whatever notes are playing. Sounds with no
    // note in them, such as S and T, are made from noise instead, or the words couldn't be made out.
    class Vocoder final : public Effect
    {
    public:
        Vocoder() : Effect (EffectType::vocoder) {}

    private:
        enum { note, chord, breath, tone };
        static constexpr size_t numBands = 32, numAiry = 16, numSaws = 12;

        // The same bandpass, twice over, in every band at once
        template <size_t count>
        struct Bank
        {
            void clear()    { for (auto* s : { &a1, &a2, &b1, &b2 }) s->fill (0.0f); }

            void next (const float* first, const float* second, const float* third, const float* width, float in, std::array<float, count>& out)
            {
                for (size_t i = 0; i < count; ++i)
                {
                    const auto v3 = in - a2[i], v1 = first[i] * a1[i] + second[i] * v3, v2 = a2[i] + second[i] * a1[i] + third[i] * v3;
                    a1[i] = 2.0f * v1 - a1[i];
                    a2[i] = 2.0f * v2 - a2[i];
                    out[i] = width[i] * v1;
                }
                for (size_t i = 0; i < count; ++i)
                {
                    const auto v3 = out[i] - b2[i], v1 = first[i] * b1[i] + second[i] * v3, v2 = b2[i] + second[i] * b1[i] + third[i] * v3;
                    b1[i] = 2.0f * v1 - b1[i];
                    b2[i] = 2.0f * v2 - b2[i];
                    out[i] = width[i] * v1;
                }
            }

            std::array<float, count> a1 {}, a2 {}, b1 {}, b2 {};
        };
        using Row = std::array<float, numBands>;

        void allocate() override
        {
            for (size_t b = 0; b < numBands; ++b)
            {
                const auto hz = juce::jmin (rate * 0.42, 90.0 * std::pow (122.0, (double) b / (numBands - 1)));
                const auto g = std::tan (pi * hz / rate), k = 1.0 / 6.0;
                width[b] = (float) k;
                first[b] = (float) (1.0 / (1.0 + g * (g + k)));
                second[b] = (float) (g * first[b]);
                third[b] = (float) (g * second[b]);
                rises[b] = 1.0f - decay (0.001, rate);
                falls[b] = 1.0f - decay (juce::jmax (0.005, 1.0 / hz), rate);           // a low band needs longer, or it would buzz along with the voice
                airy[b] = (float) juce::jlimit (0.0, 1.0, std::log2 (hz / 1800.0));
            }
            settle = 1.0f - decay (0.0003, rate);
            learn = 1.0f - decay (0.01, rate);              // quick enough to take the beating of the chord out as well
            for (auto& f : split)
                f.setFrequency (3500.0, rate);
            top.setFrequency (8000.0, rate);
        }

        void clear() override
        {
            voice.clear();
            chords[0].clear();
            chords[1].clear();
            hush.clear();
            for (auto* r : { &loud, &smooth })
                r->fill (0.0f);
            power.fill (0.02f);
            airPower.fill (0.02f);
            for (auto& f : split)
                f.state = 0.0f;
            top.state = 0.0f;
            low = high = airiness = 0.0f;
            level = 0.0f;
        }

        void update() override
        {
            for (size_t b = 0; b < numBands; ++b)
                weights[b] = decibels ((float) (((double) b / (numBands - 1) - 0.5) * 0.3 * values[tone]));
        }

        void run (float* left, float* right, int count) override
        {
            static constexpr std::array<std::array<int, 4>, 5> kinds { { { 0, 0, 0, 0 }, { 0, 7, 12, 0 }, { 0, 3, 7, 12 }, { 0, 4, 7, 12 }, { -12, 0, 12, 0 } } };
            const auto& notes = kinds[(size_t) juce::roundToInt (values[chord])];

            // Three saws to a note, slightly apart in pitch and spread from side to side
            std::array<float, numSaws> steps, toLeft, toRight;
            for (size_t i = 0; i < numSaws; ++i)
            {
                const auto place = (float) (i % 3) - 1.0f, lean = i / 3 % 2 == 0 ? place : -place;
                steps[i] = (float) (440.0 * std::exp2 ((std::round (values[note]) + notes[i / 3] - 69 + 0.05 * place + 0.015 * (double) (i / 3)) / 12.0) / rate);
                toLeft[i] = 0.3f * (1.0f - 0.75f * lean);
                toRight[i] = 0.3f * (1.0f + 0.75f * lean);
            }

            const auto air = values[breath] * 0.01f;
            const auto quick = 1.0f - decay (0.006, rate), up = 1.0f - decay (0.03, rate), down = 1.0f - decay (0.4, rate);
            for (int i = 0; i < count; ++i)
            {
                const auto in = 0.5f * (left[i] + right[i]);

                // Whether it's a note or a hiss, by how much of it is high up
                const auto below = split[1].low (split[0].low (in)), above = in - below;
                low += quick * (below * below - low);
                high += quick * (above * above - high);
                const auto wanted = juce::jlimit (0.0f, 1.0f, (high / (low + high + 1.0e-9f) - 0.3f) * 3.0f);
                airiness += quick * (wanted - airiness);

                // Evens a performance out by about half, as every word needs to be heard
                const auto size = in * in;
                level += (size > level ? up : down) * (size - level);
                const auto even = std::pow (juce::jmax (level, 1.0e-6f) / 0.01f, -0.22f);

                std::array<float, 2> sum {};
                for (size_t s = 0; s < numSaws; ++s)
                {
                    // Saws with their corners rounded, so high notes stay clean
                    auto& p = phases[s];
                    p += steps[s];
                    p -= p >= 1.0f ? 1.0f : 0.0f;
                    const auto start = p / steps[s] - 1.0f, end = (p - 1.0f) / steps[s] + 1.0f;
                    const auto saw = 2.0f * p - 1.0f + (start < 0.0f ? start * start : 0.0f) - (end > 0.0f ? end * end : 0.0f);
                    sum[0] += toLeft[s] * saw;
                    sum[1] += toRight[s] * saw;
                }

                Row heard, l, r;
                std::array<float, numAiry> hiss;
                voice.next (first.data(), second.data(), third.data(), width.data(), in, heard);
                chords[0].next (first.data(), second.data(), third.data(), width.data(), sum[0], l);
                chords[1].next (first.data(), second.data(), third.data(), width.data(), sum[1], r);
                constexpr auto offset = numBands - numAiry;
                hush.next (first.data() + offset, second.data() + offset, third.data() + offset, width.data() + offset, 0.5f * random.next(), hiss);

                for (size_t b = 0; b < numBands; ++b)
                {
                    const auto x = std::abs (heard[b]);
                    loud[b] += (x > loud[b] ? rises[b] : falls[b]) * (x - loud[b]);
                    smooth[b] += settle * (loud[b] - smooth[b]);
                    power[b] += learn * (0.5f * (l[b] * l[b] + r[b] * r[b]) - power[b]);
                }
                for (size_t b = 0; b < numAiry; ++b)
                    airPower[b] += learn * (hiss[b] * hiss[b] - airPower[b]);
                if (sinceLearned++ % 16 == 0)
                {
                    for (size_t b = 0; b < numBands; ++b)
                        flat[b] = 1.0f / std::sqrt (power[b] + 2.0e-5f);                // where there's no note, nothing is made of the little there is
                    for (size_t b = 0; b < numAiry; ++b)
                        airFlat[b] = 1.0f / std::sqrt (airPower[b] + 1.0e-6f);
                }

                float outL = 0.0f, outR = 0.0f;
                for (size_t b = 0; b < numBands; ++b)
                {
                    const auto breathy = b < offset ? 0.0f : airy[b] * juce::jmax (airiness, 0.7f * air);
                    const auto loudness = weights[b] * smooth[b], sung = loudness * (1.0f - breathy) * flat[b];
                    const auto blown = b < offset ? 0.0f : loudness * breathy * airFlat[b - offset] * hiss[b - offset];
                    outL += sung * l[b] + blown;
                    outR += sung * r[b] + blown;
                }

                // The very top of an S comes straight from the voice
                const auto crisp = 0.6f * airiness * top.high (in);
                left[i] = even * (1.15f * outL + crisp);
                right[i] = even * (1.15f * outR + crisp);
            }
        }

        Row first {}, second {}, third {}, width {}, rises {}, falls {}, airy {}, weights {}, loud {}, smooth {}, power {}, flat {};
        std::array<float, numAiry> airPower {}, airFlat {};
        Bank<numBands> voice;
        std::array<Bank<numBands>, 2> chords;
        Bank<numAiry> hush;
        std::array<float, numSaws> phases { 0.0f, 0.31f, 0.67f, 0.13f, 0.48f, 0.82f, 0.22f, 0.57f, 0.91f, 0.07f, 0.39f, 0.74f };
        std::array<OnePole, 2> split;
        OnePole top;
        Noise random;
        float settle = 0.0f, learn = 0.0f, low = 0.0f, high = 0.0f, airiness = 0.0f, level = 0.0f;
        unsigned sinceLearned = 0;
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
