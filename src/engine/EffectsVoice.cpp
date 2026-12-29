#include "VoicePitch.h"

namespace deadbeat::parts
{

namespace
{
    // Moves a voice's pitch and its character separately.
    //
    // The voice is cut into grains two cycles long, each around one push of the vocal cords. Playing the grains closer together
    // or further apart changes the note. Playing each one faster or slower changes the size of the throat it came from.
    class AltarBoy final : public Effect
    {
    public:
        AltarBoy() : Effect (EffectType::altarBoy) {}

    private:
        enum { pitch, formant, link, mode, drive };
        enum { transpose, quantize, robot };
        static constexpr double robotNote = 72.0;          // the C above middle C

        struct Grain { double start = 0.0, centre = 0.0; float half = 0.0f, speed = 1.0f, gain = 0.0f; };
        struct Heard { double when = -1.0e9; float cycle = 0.0f; };

        void allocate() override
        {
            hold = juce::roundToInt ((isLive ? 0.005 : 0.024) * rate);
            latency = hold + bender.allocate (sliceSize);
            for (auto& line : lines)
                line.allocate (0.25 * rate);
            force.allocate (0.25 * rate);
            voice.allocate (rate);
            hop = juce::roundToInt (0.005 * rate);
        }

        void clear() override
        {
            for (auto& line : lines)
                line.clear();
            force.clear();
            voice.clear();
            bender.clear();
            blockers = {};
            heard.fill ({});
            numGrains = newest = 0;
            clock = 0;
            sinceHop = 0;
            strength = 0.0f;
            nextStart = 0.0;
            lastCentre = -1.0;
            held = -1;
            grit.value = back.value = 1.0f;
        }

        void run (float* left, float* right, int count) override
        {
            const auto settle = 1.0f - decay (0.0004, rate);
            for (int i = 0; i < count; ++i)
            {
                ++clock;
                lines[0].write (left[i]);
                lines[1].write (right[i]);
                const auto both = 0.5f * (left[i] + right[i]);
                voice.write (both);
                force.write (strength += settle * (both * both - strength));
                if (++sinceHop >= hop)
                {
                    sinceHop = 0;
                    const auto cycle = voice.find (heard[newest].cycle > 0.0f);
                    newest = (newest + 1) % heard.size();
                    heard[newest] = { (double) clock - 0.5 * ((double) voice.getSpan ((size_t) cycle) + cycle), cycle };       // the middle of what was compared
                }

                const auto now = (double) (clock - 1);
                while (nextStart <= now)
                    addGrain();

                auto l = 0.0f, r = 0.0f;
                for (size_t n = 0; n < numGrains;)
                {
                    const auto& g = grains[n];
                    const auto along = (float) (now - g.start) * g.speed;             // into the piece of voice it's playing
                    if (along >= 2.0f * g.half)
                    {
                        grains[n] = grains[--numGrains];
                        continue;
                    }
                    const auto at = juce::jlimit (2.0f, (float) lines[0].mask - 4.0f, (float) ((double) clock - g.centre) + g.half - along);
                    const auto window = g.gain * (0.5f - 0.5f * std::cos ((float) pi * along / g.half));
                    l += window * lines[0].at (at);
                    r += window * lines[1].at (at);
                    ++n;
                }
                left[i] = l;
                right[i] = r;
            }
            saturate (left, right, count);
        }

        float getCycle (double when) const
        {
            const auto* later = &heard[newest];
            for (size_t ago = 1; ago < heard.size() && later->when > when; ++ago)
            {
                const auto& earlier = heard[(newest + heard.size() - ago) % heard.size()];
                if (earlier.when <= when)
                {
                    const auto along = (float) ((when - earlier.when) / juce::jmax (1.0, later->when - earlier.when));
                    if (earlier.cycle > 0.0f && later->cycle > 0.0f && std::abs (later->cycle - earlier.cycle) < 0.2f * earlier.cycle)
                        return earlier.cycle + along * (later->cycle - earlier.cycle);
                    return along < 0.5f ? earlier.cycle : later->cycle;
                }
                later = &earlier;
            }
            return later->cycle;
        }

        // How far apart to play a voice with this cycle
        float getSpacing (float cycle)
        {
            const auto toCycle = [this] (double note) { return (float) (rate / (440.0 * std::exp2 ((note - 69.0) / 12.0))); };
            const auto kind = juce::roundToInt (values[mode]);
            if (kind == robot)
                return toCycle (robotNote + values[pitch]);
            if (kind == transpose)
                return cycle * std::exp2 (-values[pitch] / 12.0f);

            const auto note = 69.0 + 12.0 * std::log2 (rate / cycle / 440.0);
            if (held < 0 || std::abs (note - held) > 0.7)                 // a note right between two doesn't flicker
                held = juce::roundToInt (note);
            return toCycle (held + values[pitch]);
        }

        void addGrain()
        {
            const auto shift = values[formant] + (values[link] > 0.5f ? values[pitch] : 0.0f);
            const auto speed = std::exp2 (juce::jlimit (-24.0f, 24.0f, shift) / 12.0f);
            const auto start = nextStart;
            const auto cycle = getCycle (start - hold);

            // Breath and consonants have no note, so they're only made bigger or smaller
            const auto isNote = cycle > 0.0f;
            const auto whole = isNote ? cycle : (float) (0.008 * rate);
            const auto apart = isNote ? juce::jlimit ((float) (rate / 4000.0), (float) (rate / 20.0), getSpacing (cycle)) : whole / speed;
            const auto half = juce::jmin (whole, 8.0f * apart * speed);
            if (! isNote)
                held = -1;

            const auto wanted = start + half / speed - hold;
            const auto latest = juce::jmin (start + half, start + half * (2.0f / speed - 1.0f)) - 3.0;          // any later isn't here yet
            auto centre = juce::jmin (wanted, latest);
            if (isNote)
            {
                if (lastCentre >= 0.0)
                {
                    centre = lastCentre + std::round ((wanted - lastCentre) / whole) * whole;
                    centre += 0.2 * (findPush (centre, 0.12 * whole) - centre);
                }
                else
                    centre = findPush (centre - 0.5 * whole, 0.5 * whole);
                if (centre > latest)
                    centre -= std::ceil ((centre - latest) / whole) * whole;
                lastCentre = centre;
            }
            else
                lastCentre = -1.0;

            if (numGrains < grains.size())
                grains[numGrains++] = { start, centre, half, speed, isNote ? std::sqrt (apart * speed / whole) : 1.0f };
            nextStart = start + apart;
        }

        // Where the voice is strongest nearby, which is just after the vocal cords close
        double findPush (double around, double reach) const
        {
            constexpr int steps = 12;
            auto best = around;
            auto most = -1.0f;
            for (int i = -steps; i <= steps; ++i)
            {
                const auto place = around + reach * i / steps;
                const auto delay = (double) clock - place;
                if (delay < 2.0 || delay > (double) force.mask - 2.0)
                    continue;
                if (const auto f = force.read ((float) delay); f > most * 1.0001f)
                {
                    most = f;
                    best = place;
                }
            }
            return best;
        }

        // A tube that's driven harder and harder, without getting much louder
        void saturate (float* left, float* right, int count)
        {
            static const auto lean = std::tanh (0.35f), scale = 1.0f / (1.0f - lean * lean);
            const auto amount = juce::jmin (1.0f, values[drive] * 0.1f), push = decibels (values[drive] * 0.36f);
            grit.aim (push, count);
            back.aim (std::pow (push, -1.0f + 0.35f * amount), count);
            for (int i = 0; i < count; ++i)
            {
                const auto g = grit.next();
                left[i] *= g;
                right[i] *= g;
            }
            bender.run (left, right, count, [=] (float x) { return x + amount * (scale * (std::tanh (x + 0.35f) - lean) - x); });

            const auto keep = Blocker::keepFor (rate);
            for (int i = 0; i < count; ++i)
            {
                const auto g = back.next();
                left[i] = g * blockers[0].next (left[i], keep);
                right[i] = g * blockers[1].next (right[i], keep);
            }
        }

        std::array<SmoothLine, 2> lines;
        Line force;                                        // how strong the voice is
        VoicePitch voice;
        Bender bender { 1 };
        std::array<Blocker, 2> blockers {};
        std::array<Heard, 16> heard {};
        std::array<Grain, 40> grains {};
        size_t numGrains = 0, newest = 0;
        juce::int64 clock = 0;
        double nextStart = 0.0, lastCentre = -1.0;
        int hold = 0, hop = 1, sinceHop = 0, held = -1;
        float strength = 0.0f;
        Ramp grit { 1.0f }, back { 1.0f };
    };
}

std::shared_ptr<Effect> makeVoice (EffectType type)
{
    return type == EffectType::altarBoy ? std::make_shared<AltarBoy>() : nullptr;
}

} // namespace deadbeat::parts
