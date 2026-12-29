#include "Treatment.h"
#include "VoicePitch.h"
#include <juce_dsp/juce_dsp.h>

// Makes a sound longer or shorter at the same pitch, in one of two ways.
//
// One voice, or one drum: nearly all of it is left exactly as it was. Every so often a whole number of its cycles is skipped or played
// twice, at the best place there is nearby, so there's nothing to hear.
//
// Anything with several notes at once has no cycle to skip, so it's taken apart into frequencies, and each is carried on for as long as
// it needs to be. What keeps that from sounding hollow is that every frequency's phase follows from its louder neighbours, in time or in
// frequency, whichever is the stronger (Průša and Holighaus, "Phase Vocoder Done Right", 2017).

namespace deadbeat
{

namespace
{
    std::shared_ptr<SampleData> makeStretched (const SampleData& from, double speed)
    {
        auto made = std::make_shared<SampleData>();
        made->path = from.path;
        made->name = from.name;
        made->rate = from.rate;
        made->speed = from.speed * speed;
        made->audio.setSize (from.audio.getNumChannels(), juce::jmax (1, juce::roundToInt (from.audio.getNumSamples() / speed)));
        made->audio.clear();
        return made;
    }

    bool isStopped (const IsCancelled& isCancelled)    { return isCancelled != nullptr && isCancelled(); }

    //==========================================================================
    class Splicer
    {
    public:
        Splicer (const SampleData& s, double speedToUse) : from (s), speed (speedToUse), length (s.audio.getNumSamples()),
            fade (make4 (0.008 * s.rate)), most (make4 (0.016 * s.rate)), wait (make4 (0.014 * s.rate)), margin (4 * (fade + most + wait))
        {
            mono.assign ((size_t) (length + 2 * margin), 0.0f);
            for (int c = 0; c < s.audio.getNumChannels(); ++c)
                juce::FloatVectorOperations::add (mono.data() + margin, s.audio.getReadPointer (c), length);
            rough.assign (mono.size() / coarse + 1, 0.0f);
            for (size_t i = 0; i < mono.size(); ++i)
                rough[i / coarse] += mono[i] / coarse;
            monoEnergy = add (mono);
            roughEnergy = add (rough);

            // Where something new starts, which mustn't be skipped, played twice or faded
            const auto step = make4 (0.002 * s.rate);
            auto before = 0.0;
            for (int at = 0; at + step <= length; at += step)
            {
                const auto now = std::sqrt (getEnergy (at, step) / step), next = std::sqrt (getEnergy (juce::jmin (at + step, length), step) / step);
                const auto loud = juce::jmax (now, next);
                if (loud > 3.0 * before + 1.0e-3 && (starts.empty() || at - starts.back() > (int) (0.03 * s.rate)))
                    starts.push_back (at);
                before = juce::jmax (now, before * 0.90);
            }
        }

        SamplePtr run (const IsCancelled& isCancelled)
        {
            auto made = makeStretched (from, speed);
            const auto total = made->audio.getNumSamples();
            int out = 0, in = 0;                          // the next sample to write, and where it comes from
            while (out < total)
            {
                if (isStopped (isCancelled))
                    return nullptr;

                // How long until it's too far from where it should be
                const auto late = in - out * speed;       // above 0 when it's ahead
                const auto limit = 0.5 * most;
                const auto until = speed == 1.0 ? (double) total : speed < 1.0 ? (limit - late) / (1.0 - speed) : (limit + late) / (speed - 1.0);
                const auto straight = juce::jlimit (0, total - out, (int) until);
                copy (*made, out, in, straight);
                out += straight;
                in += straight;
                if (out >= total)
                    break;

                const auto [after, jump, likeness] = findSplice (in, in - out * speed);
                copy (*made, out, in, after);
                out += after;
                in += after;
                blend (*made, out, in, in + jump, likeness);
                out += fade;
                in += jump + fade;
            }
            return made;
        }

    private:
        static constexpr int coarse = 4;
        struct Splice { int after = 0, jump = 0; float likeness = 0.0f; };

        static int make4 (double samples)    { return juce::jmax (coarse, juce::roundToInt (samples) / coarse * coarse); }

        static std::vector<double> add (const std::vector<float>& of)
        {
            std::vector<double> sums (of.size() + 1, 0.0);
            for (size_t i = 0; i < of.size(); ++i)
                sums[i + 1] = sums[i] + (double) of[i] * of[i];
            return sums;
        }

        double getEnergy (int at, int count) const
        {
            const auto a = (size_t) juce::jlimit (0, (int) mono.size(), at + margin), b = (size_t) juce::jlimit (0, (int) mono.size(), at + margin + count);
            return monoEnergy[b] - monoEnergy[a];
        }

        static double match (const std::vector<float>& of, const std::vector<double>& energy, int a, int b, int count)
        {
            if (juce::jmin (a, b) < 0 || juce::jmax (a, b) + count >= (int) of.size())
                return 0.0;
            const auto *x = of.data() + a, *y = of.data() + b;
            float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
            for (int i = 0; i + 3 < count; i += 4)
            {
                s0 += x[i] * y[i];
                s1 += x[i + 1] * y[i + 1];
                s2 += x[i + 2] * y[i + 2];
                s3 += x[i + 3] * y[i + 3];
            }
            const auto both = (energy[(size_t) (a + count)] - energy[(size_t) a]) * (energy[(size_t) (b + count)] - energy[(size_t) b]);
            return (double) (s0 + s1 + s2 + s3) / std::sqrt (both + 1.0e-12);
        }

        bool isNearStart (int first, int last) const
        {
            const auto next = std::lower_bound (starts.begin(), starts.end(), first - (int) (0.001 * from.rate));
            return next != starts.end() && *next < last;
        }

        // The best moment in the next while, and the best distance to jump, which has to leave it on the other side of where it should be
        Splice findSplice (int in, double late) const
        {
            Splice best;
            auto most1 = -1.0e30;
            const auto sign = speed > 1.0 ? 1 : -1;
            const auto shortest = make4 (0.0009 * from.rate), longest = make4 (std::abs (late)) + most / 2;
            for (int after = 0; after <= wait; after += wait / 7 / coarse * coarse)
            {
                const auto here = in + after;
                const auto quiet = getEnergy (here, fade) / (getEnergy (here - fade, 3 * fade) / 3.0 + 1.0e-9);
                for (int size = shortest; size <= longest; size += coarse)
                {
                    const auto there = here + sign * size;
                    auto score = match (rough, roughEnergy, (here + margin) / coarse, (there + margin) / coarse, fade / coarse) - 0.04 * juce::jmin (2.0, quiet);
                    score += 0.06 * juce::jmin (1.0, size / (0.6 * most));       // further is better, as it's then longer until the next
                    if (isNearStart (juce::jmin (here, there), juce::jmax (here, there) + fade))
                        score -= 2.0;
                    if (score > most1)
                    {
                        most1 = score;
                        best.after = after;
                        best.jump = sign * size;
                    }
                }
            }

            const auto here = in + best.after, near = best.jump;
            auto exact = -1.0e30;
            for (int d = -coarse; d <= coarse; ++d)
                if (const auto score = match (mono, monoEnergy, here + margin, here + near + d + margin, fade); score > exact)
                {
                    exact = score;
                    best.jump = near + d;
                }
            best.likeness = (float) juce::jlimit (0.0, 1.0, exact);
            return best;
        }

        void copy (SampleData& to, int out, int in, int count) const
        {
            const auto first = juce::jmax (0, -in), last = juce::jmin (count, length - in, to.audio.getNumSamples() - out);
            if (last > first)
                for (int c = 0; c < to.audio.getNumChannels(); ++c)
                    to.audio.copyFrom (c, out + first, from.audio, c, in + first, last - first);
        }

        // From one to the other at a steady loudness, however alike they are
        void blend (SampleData& to, int out, int a, int b, float likeness) const
        {
            for (int c = 0; c < to.audio.getNumChannels(); ++c)
            {
                const auto* in = from.audio.getReadPointer (c);
                auto* data = to.audio.getWritePointer (c);
                for (int i = 0; i < fade && out + i < to.audio.getNumSamples(); ++i)
                {
                    const auto up = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) fade), down = 1.0f - up;
                    const auto x = juce::isPositiveAndBelow (a + i, length) ? in[a + i] : 0.0f, y = juce::isPositiveAndBelow (b + i, length) ? in[b + i] : 0.0f;
                    data[out + i] = (down * x + up * y) / std::sqrt (up * up + down * down + 2.0f * up * down * likeness);
                }
            }
        }

        const SampleData& from;
        const double speed;
        const int length, fade, most, wait, margin;
        std::vector<float> mono, rough;
        std::vector<double> monoEnergy, roughEnergy;
        std::vector<int> starts;
    };

    //==========================================================================
    class Spectral
    {
    public:
        Spectral (const SampleData& s, double speedToUse) : from (s), speed (speedToUse), size (s.rate > 50000.0 ? 8192 : 4096), hop (size / 4), bins (size / 2 + 1),
            channels (s.audio.getNumChannels()), fft (juce::roundToInt (std::log2 (size))), window ((size_t) size)
        {
            for (int i = 0; i < size; ++i)
                window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        }

        SamplePtr run (const IsCancelled& isCancelled)
        {
            auto made = makeStretched (from, speed);
            const auto total = made->audio.getNumSamples();
            const auto n = (size_t) bins;
            std::vector<Channel> all ((size_t) channels);
            for (auto& c : all)
                for (auto* v : { &c.size, &c.phase, &c.turn, &c.sizeBefore, &c.turnBefore, &c.made })
                    v->assign (n, 0.0f);
            std::vector<int> leads (n, 0);
            std::vector<float> loud (n), loudBefore (n, 0.0f);
            std::vector<char> done (n);
            std::vector<std::pair<float, int>> heap;
            const auto stretchBy = (float) (1.0 / speed);
            juce::Random random (1);

            for (int frame = 0; frame * hop < total + size / 2; ++frame)
            {
                if (frame % 64 == 0 && isStopped (isCancelled))
                    return nullptr;
                const auto middle = juce::roundToInt (frame * hop * speed);
                for (int c = 0; c < channels; ++c)
                    measure (all[(size_t) c], c, middle);

                auto top = 0.0f;
                for (size_t b = 0; b < n; ++b)
                {
                    leads[b] = channels > 1 && all[1].size[b] > all[0].size[b] ? 1 : 0;
                    loud[b] = all[(size_t) leads[b]].size[b];
                    top = juce::jmax (top, loud[b], loudBefore[b]);
                }

                // From the loudest down, each bin gets its phase from itself a moment ago or from the bin beside it
                const auto least = top * 1.0e-6f;
                heap.clear();
                for (size_t b = 0; b < n; ++b)
                {
                    done[b] = loud[b] <= least;
                    if (done[b])
                        for (auto& c : all)
                            c.made[b] = random.nextFloat() * juce::MathConstants<float>::twoPi;
                    else if (frame > 0)
                        heap.push_back ({ loudBefore[b], (int) b });
                }
                if (frame == 0)
                    for (auto& c : all)
                        c.made = c.phase;
                std::make_heap (heap.begin(), heap.end());
                const auto spread = [&] (size_t b)
                {
                    // The other channel stays as far from this one as it was
                    const auto& lead = all[(size_t) leads[b]];
                    for (auto& c : all)
                        if (&c != &lead)
                            c.made[b] = lead.made[b] + c.phase[b] - lead.phase[b];
                    done[b] = 1;
                    heap.push_back ({ loud[b], (int) b + bins });       // from here on it's a neighbour
                    std::push_heap (heap.begin(), heap.end());
                };
                while (! heap.empty())
                {
                    const auto [strength, which] = heap.front();
                    std::pop_heap (heap.begin(), heap.end());
                    heap.pop_back();
                    if (which < bins)
                    {
                        const auto b = (size_t) which;
                        if (done[b])
                            continue;
                        auto& lead = all[(size_t) leads[b]];
                        lead.made[b] = wrap (lead.made[b] + (float) hop * 0.5f * (lead.turn[b] + lead.turnBefore[b]));
                        spread (b);
                        continue;
                    }
                    const auto b = which - bins;
                    for (const auto next : { b - 1, b + 1 })
                        if (next >= 0 && next < bins && ! done[(size_t) next])
                        {
                            auto& lead = all[(size_t) leads[(size_t) next]];
                            lead.made[(size_t) next] = lead.made[(size_t) b] + stretchBy * wrap (lead.phase[(size_t) next] - lead.phase[(size_t) b]);
                            spread ((size_t) next);
                        }
                }

                for (int c = 0; c < channels; ++c)
                    write (all[(size_t) c], made->audio.getWritePointer (c), frame * hop - size / 2, total);
                std::swap (loud, loudBefore);
                for (auto& c : all)
                {
                    std::swap (c.size, c.sizeBefore);
                    std::swap (c.turn, c.turnBefore);
                }
            }
            return made;
        }

    private:
        struct Channel { std::vector<float> size, phase, turn, sizeBefore, turnBefore, made; };

        static float wrap (float phase)    { return phase - juce::MathConstants<float>::twoPi * std::round (phase / juce::MathConstants<float>::twoPi); }

        // The middle of the window goes first, so phases are measured from there
        void read (int channel, int middle)
        {
            work.assign ((size_t) size * 2, 0.0f);
            const auto* in = from.audio.getReadPointer (channel);
            const auto start = middle - size / 2, length = from.audio.getNumSamples();
            for (int i = juce::jmax (0, -start); i < juce::jmin (size, length - start); ++i)
                work[(size_t) ((i + size / 2) & (size - 1))] = in[start + i] * window[(size_t) i];
            fft.performRealOnlyForwardTransform (work.data(), true);
        }

        void measure (Channel& c, int channel, int middle)
        {
            const auto back = hop / 2;
            read (channel, middle - back);
            old.resize ((size_t) bins);
            for (int b = 0; b < bins; ++b)
                old[(size_t) b] = std::atan2 (work[(size_t) b * 2 + 1], work[(size_t) b * 2]);
            read (channel, middle);
            for (int b = 0; b < bins; ++b)
            {
                const auto re = work[(size_t) b * 2], im = work[(size_t) b * 2 + 1];
                const auto at = (size_t) b;
                c.size[at] = std::sqrt (re * re + im * im);
                c.phase[at] = std::atan2 (im, re);
                const auto usual = juce::MathConstants<float>::twoPi * (float) ((std::int64_t) b * back % size) / (float) size;
                c.turn[at] = (float) (juce::MathConstants<double>::twoPi * b / size) + wrap (c.phase[at] - old[at] - usual) / (float) back;
            }
        }

        void write (const Channel& c, float* out, int start, int total)
        {
            work.assign ((size_t) size * 2, 0.0f);
            for (int b = 0; b < bins; ++b)
            {
                work[(size_t) b * 2] = c.size[(size_t) b] * std::cos (c.made[(size_t) b]);
                work[(size_t) b * 2 + 1] = c.size[(size_t) b] * std::sin (c.made[(size_t) b]);
            }
            fft.performRealOnlyInverseTransform (work.data());
            const auto level = 1.0f / (0.375f * (float) size / (float) hop);
            for (int i = juce::jmax (0, -start); i < juce::jmin (size, total - start); ++i)
                out[start + i] += level * window[(size_t) i] * work[(size_t) ((i + size / 2) & (size - 1))];
        }

        const SampleData& from;
        const double speed;
        const int size, hop, bins, channels;
        juce::dsp::FFT fft;
        std::vector<float> window, work, old;
    };

    // Whether nearly everything loud in it has one clear pitch
    bool isOneVoice (const SampleData& s)
    {
        parts::VoicePitch voice;
        voice.allocate (s.rate);
        voice.clear();
        const auto length = s.audio.getNumSamples(), hop = juce::jmax (1, juce::roundToInt (0.01 * s.rate));
        const auto every = juce::jmax (1, length / hop / 3000);          // no need to go through all of a long one
        auto clear = 0.0, all = 0.0;
        for (int at = 0, turn = 0; at + hop <= length; at += hop, ++turn)
        {
            auto energy = 0.0f;
            for (int i = 0; i < hop; ++i)
            {
                const auto x = 0.5f * (s.audio.getSample (0, at + i) + s.audio.getSample (s.audio.getNumChannels() - 1, at + i));
                voice.write (x);
                energy += x * x;
            }
            if ((turn / 20) % every != 0)
                continue;
            const auto weight = std::sqrt (energy / (float) hop);
            all += weight;
            if (weight > 0.0f && voice.find (false) > 0.0f)
                clear += weight;
        }
        return all <= 0.0 || clear > 0.6 * all;
    }
}

SamplePtr stretch (const SampleData& from, double speed, const IsCancelled& isCancelled, Material material)
{
    if (material == Material::unknown)
        material = isOneVoice (from) ? Material::voice : Material::music;
    auto made = material == Material::music ? Spectral (from, speed).run (isCancelled) : Splicer (from, speed).run (isCancelled);
    if (made != nullptr)
        std::const_pointer_cast<SampleData> (made)->drawOutline();
    return made;
}

} // namespace deadbeat
