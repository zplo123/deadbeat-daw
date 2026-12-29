#include "Synth.h"
#include "TableStore.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <smmintrin.h>

namespace deadbeat
{

namespace
{
    __m128 all (float v)                       { return _mm_set1_ps (v); }
    __m128 lerp (__m128 a, __m128 b, __m128 t) { return _mm_add_ps (a, _mm_mul_ps (_mm_sub_ps (b, a), t)); }

    // Four samples' worth of settings, shared by every unison voice
    struct Quad
    {
        const float* a;
        const float* b;           // the frames either side of the place in the table
        __m128 blend;
        float warp, jump;         // jump is how far the wave leaps where sync restarts it
    };

    __m128 bendTime (int type, __m128 x, float amount)
    {
        const auto one = all (1.0f);
        switch (type)
        {
            case Warp::bend:
            {
                const auto squared = _mm_mul_ps (x, x);
                return lerp (x, _mm_mul_ps (squared, squared), all (amount));
            }
            case Warp::sync:
            {
                const auto t = _mm_mul_ps (x, all (1.0f + 4.0f * amount));
                return _mm_sub_ps (t, _mm_floor_ps (t));
            }
            case Warp::squeeze:
            {
                const auto corner = 0.5f - 0.4f * amount;
                const auto early = _mm_mul_ps (x, all (0.5f / corner));
                const auto late = _mm_add_ps (all (0.5f), _mm_mul_ps (_mm_sub_ps (x, all (corner)), all (0.5f / (1.0f - corner))));
                return _mm_blendv_ps (late, early, _mm_cmplt_ps (x, all (corner)));
            }
            case Warp::crush:
            {
                const auto steps = 48.0f - 43.0f * amount;
                return _mm_mul_ps (_mm_floor_ps (_mm_mul_ps (x, all (steps))), all (1.0f / steps));
            }
            case Warp::fm:
            {
                // A quick sine, pushing the time forwards and back
                const auto t = _mm_sub_ps (_mm_add_ps (x, x), one);
                const auto size = _mm_andnot_ps (all (-0.0f), t);
                const auto sine = _mm_mul_ps (_mm_mul_ps (all (-4.0f), t), _mm_sub_ps (one, size));
                const auto moved = _mm_add_ps (x, _mm_mul_ps (sine, all (0.3f * amount)));
                return _mm_sub_ps (moved, _mm_floor_ps (moved));
            }
            default:
                return x;
        }
    }

    // How much faster than usual a warp can play part of the wave, which decides how much detail is safe
    float warpSpeed (int type, float amount)
    {
        switch (type)
        {
            case Warp::bend:       return 1.0f + 3.0f * amount;
            case Warp::sync:       return 1.0f + 4.0f * amount;
            case Warp::squeeze:    return 0.5f / (0.5f - 0.4f * amount);
            case Warp::fm:         return 1.0f + 1.9f * amount;
            default:               return 1.0f;
        }
    }

    float read (const float* frame, float x)
    {
        const auto t = x * (float) Wavetable::size;
        const auto i = (int) t;
        return frame[i] + (frame[i + 1] - frame[i]) * (t - (float) i);
    }

    // One unison voice. It writes whole groups of four, so the buffers have room for a few extra.
    template <int type, bool blending>
    void addWave (const Quad* quads, int numSamples, std::uint32_t phase, std::uint32_t step, std::int32_t ramp, float leftGain, float rightGain, float* left, float* right)
    {
        const auto r = (std::uint32_t) ramp;
        auto phases = _mm_setr_epi32 ((int) phase, (int) (phase + step), (int) (phase + 2 * step + r), (int) (phase + 3 * step + 3 * r));
        auto steps = _mm_setr_epi32 ((int) (4 * step + 6 * r), (int) (4 * step + 10 * r), (int) (4 * step + 14 * r), (int) (4 * step + 18 * r));
        const auto ramps = _mm_set1_epi32 ((int) (16 * r));
        const auto gl = all (leftGain), gr = all (rightGain);
        const auto cycle = (float) step * (1.0f / 4294967296.0f);

        for (int i = 0; i < numSamples; i += 4, ++quads)
        {
            __m128i index;
            __m128 between, time {};

            if constexpr (type == Warp::none)
            {
                constexpr int bits = 32 - Wavetable::sizeBits;
                index = _mm_srli_epi32 (phases, bits);
                between = _mm_mul_ps (_mm_cvtepi32_ps (_mm_and_si128 (phases, _mm_set1_epi32 ((1 << bits) - 1))), all (1.0f / (float) (1 << bits)));
            }
            else
            {
                time = _mm_mul_ps (_mm_cvtepi32_ps (_mm_srli_epi32 (phases, 8)), all (1.0f / 16777216.0f));
                const auto t = _mm_mul_ps (bendTime (type, time, quads->warp), all ((float) Wavetable::size));
                index = _mm_cvttps_epi32 (t);
                between = _mm_sub_ps (t, _mm_cvtepi32_ps (index));
            }

            const auto low = (std::uint64_t) _mm_cvtsi128_si64 (index), high = (std::uint64_t) _mm_cvtsi128_si64 (_mm_unpackhi_epi64 (index, index));
            const auto read4 = [&] (const float* frame)
            {
                const auto pair = [frame] (std::uint64_t two)
                {
                    const auto first = _mm_castpd_ps (_mm_load_sd (reinterpret_cast<const double*> (frame + (std::uint32_t) two)));
                    return _mm_loadh_pi (first, reinterpret_cast<const __m64*> (frame + (two >> 32)));
                };
                const auto p = pair (low), q = pair (high);
                return lerp (_mm_shuffle_ps (p, q, _MM_SHUFFLE (2, 0, 2, 0)), _mm_shuffle_ps (p, q, _MM_SHUFFLE (3, 1, 3, 1)), between);
            };

            auto out = read4 (quads->a);
            if constexpr (blending)
                out = lerp (out, read4 (quads->b), quads->blend);

            if constexpr (type == Warp::sync)
            {
                // Rounds off the leap where the wave restarts, which would otherwise fold back as noise
                const auto one = all (1.0f), perCycle = all (1.0f / juce::jmax (1.0e-7f, cycle));
                const auto after = _mm_mul_ps (time, perCycle), before = _mm_mul_ps (_mm_sub_ps (time, one), perCycle);
                const auto justAfter = _mm_sub_ps (_mm_sub_ps (_mm_add_ps (after, after), _mm_mul_ps (after, after)), one);
                const auto justBefore = _mm_add_ps (_mm_add_ps (_mm_mul_ps (before, before), _mm_add_ps (before, before)), one);
                const auto rounding = _mm_or_ps (_mm_and_ps (justAfter, _mm_cmplt_ps (after, one)), _mm_and_ps (justBefore, _mm_cmpgt_ps (before, all (-1.0f))));
                out = _mm_add_ps (out, _mm_mul_ps (rounding, all (0.5f * quads->jump)));
            }

            _mm_storeu_ps (left + i, _mm_add_ps (_mm_loadu_ps (left + i), _mm_mul_ps (out, gl)));
            _mm_storeu_ps (right + i, _mm_add_ps (_mm_loadu_ps (right + i), _mm_mul_ps (out, gr)));
            phases = _mm_add_epi32 (phases, steps);
            steps = _mm_add_epi32 (steps, ramps);
        }
    }

    using WaveFunction = void (*) (const Quad*, int, std::uint32_t, std::uint32_t, std::int32_t, float, float, float*, float*);
    template <int type>
    constexpr std::array<WaveFunction, 2> bothWays { addWave<type, false>, addWave<type, true> };
    constexpr std::array<std::array<WaveFunction, 2>, 6> waveFunctions { bothWays<Warp::none>, bothWays<Warp::bend>, bothWays<Warp::sync>,
                                                                         bothWays<Warp::squeeze>, bothWays<Warp::crush>, bothWays<Warp::fm> };

    // Plays part of one grain, from where it's got to
    template <typename Buffer>
    void addGrain (const float* a, const float* b, float blend, float time, float speed, float length, float leftGain, float rightGain, Buffer& left, Buffer& right, int from, int to)
    {
        const auto two = all (2.0f), three = all (3.0f), size = all ((float) Wavetable::size), part = all (blend);
        const auto gl = all (leftGain), gr = all (rightGain), scale = all (2.0f / length), step = all (4.0f * speed);
        auto t = _mm_add_ps (all (time), _mm_mul_ps (all (speed), _mm_setr_ps (0.0f, 1.0f, 2.0f, 3.0f)));
        for (int i = from; i < to; i += 4, t = _mm_add_ps (t, step))
        {
            // Fades in and out so that two of them, half a grain apart, always add up to one
            const auto along = _mm_mul_ps (t, scale);
            const auto near = _mm_max_ps (_mm_setzero_ps(), _mm_min_ps (along, _mm_sub_ps (two, along)));
            const auto window = _mm_mul_ps (_mm_mul_ps (near, near), _mm_sub_ps (three, _mm_mul_ps (two, near)));

            const auto place = _mm_mul_ps (_mm_sub_ps (t, _mm_floor_ps (t)), size);
            const auto index = _mm_cvttps_epi32 (place);
            const auto between = _mm_sub_ps (place, _mm_cvtepi32_ps (index));
            alignas (16) int at[4];
            _mm_store_si128 (reinterpret_cast<__m128i*> (at), index);
            const auto read4 = [&] (const float* f)
            {
                return lerp (_mm_setr_ps (f[at[0]], f[at[1]], f[at[2]], f[at[3]]), _mm_setr_ps (f[at[0] + 1], f[at[1] + 1], f[at[2] + 1], f[at[3] + 1]), between);
            };
            const auto out = _mm_mul_ps (window, lerp (read4 (a), read4 (b), part));
            _mm_storeu_ps (left.data() + i, _mm_add_ps (_mm_loadu_ps (left.data() + i), _mm_mul_ps (out, gl)));
            _mm_storeu_ps (right.data() + i, _mm_add_ps (_mm_loadu_ps (right.data() + i), _mm_mul_ps (out, gr)));
        }
    }

    // Every other sample, without what's too high for the lower rate. The memories last from block to block.
    template <typename Buffer>
    void halveRate (__m128 (&memory)[3][2], Buffer& left, Buffer& right, int numSamples)
    {
        // Two chains of three all-pass filters, one for even samples and one for odd, with left and right side by side
        const __m128 amounts[] { _mm_setr_ps (0.06029739f, 0.06029739f, 0.21597144f, 0.21597144f),
                                 _mm_setr_ps (0.41259072f, 0.41259072f, 0.60435863f, 0.60435863f),
                                 _mm_setr_ps (0.77271565f, 0.77271565f, 0.92388614f, 0.92388614f) };
        for (size_t i = 0; i < (size_t) numSamples; ++i)
        {
            auto x = _mm_setr_ps (left[i * 2 + 1], right[i * 2 + 1], left[i * 2], right[i * 2]);
            for (int s = 0; s < 3; ++s)
            {
                const auto y = _mm_add_ps (_mm_mul_ps (amounts[s], _mm_sub_ps (x, memory[s][1])), memory[s][0]);
                memory[s][0] = x;
                memory[s][1] = y;
                x = y;
            }
            x = _mm_mul_ps (_mm_add_ps (x, _mm_movehl_ps (x, x)), all (0.5f));
            left[i] = _mm_cvtss_f32 (x);
            right[i] = _mm_cvtss_f32 (_mm_shuffle_ps (x, x, 1));
        }
    }

    // Adds one stereo pair to another while its volume glides
    template <typename Buffer>
    void addTo (Buffer& out, const Buffer& in, float from, float to, int numSamples)
    {
        const auto change = (to - from) / (float) numSamples;
        auto gain = _mm_setr_ps (from, from + change, from + 2.0f * change, from + 3.0f * change);
        const auto next = all (4.0f * change);
        for (int i = 0; i < numSamples; i += 4)
        {
            _mm_storeu_ps (out.data() + i, _mm_add_ps (_mm_loadu_ps (out.data() + i), _mm_mul_ps (_mm_loadu_ps (in.data() + i), gain)));
            gain = _mm_add_ps (gain, next);
        }
    }

    // Loud parts are squashed, like tanh
    float squash (float x)
    {
        x = juce::jlimit (-3.0f, 3.0f, x);
        return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
    }

    // A state variable filter, whose settings glide to where they're going. It adds to what's in out.
    template <bool steep, typename Stage, typename Stereo>
    void runStage (Stage& stage, const Stage& target, __m128& lastMade, float straight, float low, const Stereo& in, Stereo& out, int numSamples)
    {
        const auto part = all (1.0f / (float) numSamples);
        const auto change = [part] (__m128 from, __m128 to) { return _mm_mul_ps (_mm_sub_ps (to, from), part); };
        const auto d1 = change (stage.a1, target.a1), d2 = change (stage.a2, target.a2), d3 = change (stage.a3, target.a3), dBand = change (stage.band, target.band);
        const auto straights = all (straight), lows = all (low);
        auto z1 = stage.z1, z2 = stage.z2, a1 = stage.a1, a2 = stage.a2, a3 = stage.a3, band = stage.band, made = steep ? lastMade : _mm_setzero_ps();

        for (size_t i = 0; i < (size_t) numSamples; ++i)
        {
            // The second half hears the first one a sample late, so both can be worked out at once
            auto x = _mm_unpacklo_ps (_mm_load_ss (&in.left[i]), _mm_load_ss (&in.right[i]));
            if constexpr (steep)
                x = _mm_movelh_ps (x, made);

            const auto v3 = _mm_sub_ps (x, z2);
            const auto v1 = _mm_add_ps (_mm_mul_ps (a1, z1), _mm_mul_ps (a2, v3));
            const auto v2 = _mm_add_ps (z2, _mm_add_ps (_mm_mul_ps (a2, z1), _mm_mul_ps (a3, v3)));
            z1 = _mm_sub_ps (_mm_add_ps (v1, v1), z1);
            z2 = _mm_sub_ps (_mm_add_ps (v2, v2), z2);
            made = _mm_add_ps (_mm_mul_ps (straights, x), _mm_add_ps (_mm_mul_ps (band, v1), _mm_mul_ps (lows, v2)));

            const auto result = steep ? _mm_movehl_ps (made, made) : made;
            out.left[i] += _mm_cvtss_f32 (result);
            out.right[i] += _mm_cvtss_f32 (_mm_shuffle_ps (result, result, 1));

            a1 = _mm_add_ps (a1, d1);
            a2 = _mm_add_ps (a2, d2);
            a3 = _mm_add_ps (a3, d3);
            band = _mm_add_ps (band, dBand);
        }

        stage = target;
        stage.z1 = z1;
        stage.z2 = z2;
        lastMade = made;
    }

    bool glides (int p)
    {
        const auto inOsc = p < param::sub ? p % param::perOsc : -1;
        const auto isRate = p >= param::lfos && p < param::macros && (p - param::lfos) % param::perLfo == param::rate;
        return ! param::isPitch (p) && inOsc != param::unison && ! isRate;
    }
}

float warpedTime (int type, float time, float amount)    { return _mm_cvtss_f32 (bendTime (type, all (time), amount)); }

//==============================================================================
WavetablePtr findTable (const SynthPatch& p, int osc)
{
    if (const auto& own = p.ownTable[(size_t) osc]; own.isNotEmpty())
        if (auto found = TableStore::get().load (own))
            return found;
    return Wavetables::get()[p.table[(size_t) osc]];
}

SynthPlan::SynthPlan (const SynthPatch& p)
    : values (p.values), on (p.on), warp (p.warp), route (p.route), filter (p.filter),
      subShape (p.subShape), noiseType (p.noiseType), mono (p.mono)
{
    for (const auto& l : p.links)
    {
        const auto pitch = param::isPitch (l.target);
        moves.push_back ({ l.source, l.target, pitch ? linkSemitones (l.amount) : l.amount, pitch && source::isLfo (l.source) });
        if (l.source < source::lfos)
            envUsed[(size_t) l.source] = true;
        else if (l.source < source::macros)
            lfoUsed[(size_t) (l.source - source::lfos)] = true;
    }

    // A still wave is quicker to play when it's exactly one of the frames. Only places that are all but there already are moved,
    // as going from frame to frame can be heard while the knob is turned.
    for (int i = 0; i < param::numOscs; ++i)
    {
        table[(size_t) i] = findTable (p, i);
        const auto last = (float) (table[(size_t) i]->getNumFrames() - 1);
        auto& place = values[(size_t) param::osc (i, param::pos)];
        if (const auto nearest = std::round (place * last); std::abs (place * last - nearest) < 0.01f)
            place = nearest / last;
    }

    for (size_t i = 0; i < lfos.size(); ++i)
    {
        lfoPerNote[i] = p.lfos[i].perNote;
        for (int x = 0; x <= lfoSize; ++x)
            lfos[i][(size_t) x] = p.lfos[i].at ((float) x / (float) lfoSize);
    }
}

void Synth::Envelope::advance (float seconds, const float* settings)
{
    if (stage == attack)
    {
        const auto length = toSeconds (settings[param::attack]);
        along += seconds / length;
        if (along < 1.0f)
        {
            level = from + (1.0f - from) * along;
            return;
        }
        seconds = (along - 1.0f) * length;
        along = 0.0f;
        stage = decay;
    }

    const auto held = settings[param::sustain];
    if (stage == decay)
    {
        along += seconds / toSeconds (settings[param::decay]);
        if (along < 1.0f)
        {
            level = held + (1.0f - held) * envelopeFall (along);
            return;
        }
        along = 0.0f;
        stage = sustain;
    }

    if (stage == sustain)
        level = held;

    if (stage == release)
    {
        along += seconds / toSeconds (settings[param::release]);
        level = along < 1.0f ? from * envelopeFall (along) : 0.0f;
        if (along >= 1.0f)
            stage = done;
    }
}

//==============================================================================
void Synth::prepare (double newRate)
{
    rate = newRate;
    Wavetables::get();
    voices.clear();
    voices.resize (maxVoices + 6);                 // a few spare, for old notes to fade out in
    for (auto& v : voices)
    {
        for (auto& comb : v.combs)
            comb.assign ((size_t) juce::nextPowerOfTwo ((int) (rate / 20.0) + 8), 0.0f);
        for (auto& comb : v.tuned)
            comb.prepare (rate);
    }
    numNotes = 0;
    lastPitch = -1.0f;
    if (plan == nullptr)
        plan = std::make_shared<SynthPlan> (SynthPatch());
    setAll();
}

void Synth::setPlan (const SynthPlanPtr& next)
{
    if (plan != nullptr && plan->values[param::wheel] != next->values[param::wheel])
        handWheel = -1.0f;       // the one on screen was moved last
    plan = next;
}

float Synth::getTarget (int p) const
{
    if (moved[(size_t) p] >= 0.0f)
        return moved[(size_t) p];
    return p == param::wheel && handWheel >= 0.0f ? handWheel : plan->values[(size_t) p];
}

void Synth::setAll()
{
    for (int i = 0; i < param::count; ++i)
        values[(size_t) i] = getTarget (i);
}

bool Synth::isBusy() const    { return numNotes > 0 || std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; }); }

void Synth::rest (int numSamples, double bpm)
{
    setAll();
    beat += numSamples / rate * bpm / 60.0;
    report();
}

Synth::Voice& Synth::findVoice()
{
    // Too many notes: the oldest makes way, starting with any that are already dying down
    const auto sounding = std::count_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.active && ! v.cut; });
    if (sounding >= maxVoices)
    {
        Voice* oldest = nullptr;
        for (auto& v : voices)
            if (v.active && ! v.cut && (oldest == nullptr || std::tuple (v.held, v.age) < std::tuple (oldest->held, oldest->age)))
                oldest = &v;
        oldest->cut = true;
        oldest->held = false;
    }

    return *std::min_element (voices.begin(), voices.end(), [] (const Voice& a, const Voice& b)
    {
        return std::tuple (a.active, ! a.cut, a.age) < std::tuple (b.active, ! b.cut, b.age);
    });
}

void Synth::start (int pitch, int volume, int steps, int samples)
{
    if (voices.empty())
        return;

    // The same note again takes over from the last one
    for (size_t i = numNotes; i-- > 0;)
        if (notes[i].pitch == pitch && ! plan->mono)
            endNote (i);
    if (numNotes == notes.size())
        endNote (0);

    Note note { pitch, (float) volume * 0.01f, steps, samples, ++counter };
    notes[numNotes++] = note;
    play (note);
}

void Synth::play (const Note& note)
{
    const auto nobody = std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; });
    if (nobody)
        setAll();

    const auto sliding = values[param::glide] > 0.0f && lastPitch >= 0.0f;
    const auto slideTo = [&] (Voice& v)
    {
        v.slide = sliding ? ((float) note.pitch - v.pitch) / toSeconds (values[param::glide]) : 0.0f;
        if (! sliding)
            v.pitch = (float) note.pitch;
    };

    if (plan->mono)
    {
        // One voice moves to the new note. If the last note is still held, it carries on without starting over.
        Voice* going = nullptr;
        for (auto& v : voices)
            if (v.active && ! v.cut && (going == nullptr || v.age > going->age))
                going = &v;
        for (auto& v : voices)
            if (v.active && &v != going)
            {
                v.held = false;
                v.cut = true;
            }

        if (going != nullptr)
        {
            const auto wasHeld = going->held;
            going->note = note;
            going->age = note.id;
            going->held = true;
            slideTo (*going);
            if (! wasHeld)
                begin (*going, false);
            lastPitch = (float) note.pitch;
            return;
        }
    }

    auto& v = findVoice();
    v.active = v.held = true;
    v.cut = false;
    v.note = note;
    v.age = note.id;
    v.pitch = sliding && ! plan->mono ? lastPitch : (float) note.pitch;
    slideTo (v);
    begin (v, true);
    lastPitch = (float) note.pitch;
}

void Synth::begin (Voice& v, bool fresh)
{
    v.seconds = 0.0f;
    if (fresh)
        v.envs = {};
    for (auto& e : v.envs)
        e.start();

    v.values = values;
    for (size_t i = 0; i < v.lfoPhase.size(); ++i)
        if (plan->lfoPerNote[i])
            v.lfoPhase[i] = 0.0f;
        else if (fresh)
        {
            const auto cycles = beat / toBeats (values[(size_t) param::lfo ((int) i, param::rate)]);
            v.lfoPhase[i] = (float) (cycles - std::floor (cycles));
        }

    if (! fresh)
        return;

    v.bend = {};
    work (v);
    for (int i = 0; i < numWaves; ++i)
    {
        auto& w = v.waves[(size_t) i];
        const auto isSub = i == param::numOscs;
        w.numRunning = 0;
        for (auto& stage : w.halving)
            stage[0] = stage[1] = _mm_setzero_ps();
        w.place = isSub ? 0.0f : v.values[(size_t) param::osc (i, param::pos)];
        w.warp = isSub ? 0.0f : v.values[(size_t) param::osc (i, param::warp)];
        w.level = juce::square (v.values[(size_t) (isSub ? param::sub + 1 : param::osc (i, param::level))]);

        // One wave always starts the same way, for a steady punch. Unison voices start scattered.
        const auto alone = isSub || toUnison (v.values[(size_t) param::osc (i, param::unison)]) == 1;
        for (auto& p : w.phase)
            p = alone ? 0 : (std::uint32_t) (random() * 2147483647.0f);
    }
    for (size_t i = 0; i < v.filters.size(); ++i)
    {
        v.filters[i] = {};
        v.filters[i].fresh = true;
        v.filters[i].type = plan->filter[i];
        if (plan->on[SynthPatch::filter1 + i])
            clearComb (v, i);
    }
    for (auto& g : v.grains)
    {
        g.running = false;
        g.moved = 0.0f;
    }
    v.noise = {};
    v.noiseLevel = juce::square (v.values[param::noise + 1]);
    v.gain = 0.0f;
}

void Synth::clearComb (Voice& v, size_t i)
{
    if (v.filters[i].type == FilterType::comb)
        std::fill (v.combs[i].begin(), v.combs[i].end(), 0.0f);
    else if (isNewComb (v.filters[i].type))
        v.tuned[i].clear();
}

void Synth::letGo (Voice& v)
{
    v.held = false;
    for (auto& e : v.envs)
        e.let();
}

void Synth::endNote (size_t index)
{
    const auto id = notes[index].id;
    std::copy (notes.begin() + (std::ptrdiff_t) index + 1, notes.begin() + (std::ptrdiff_t) numNotes, notes.begin() + (std::ptrdiff_t) index);
    --numNotes;

    for (auto& v : voices)
        if (v.active && v.held && v.note.id == id)
        {
            if (plan->mono && numNotes > 0)
                return play (notes[numNotes - 1]);      // back to one that's still held
            letGo (v);
        }
}

void Synth::step()
{
    for (size_t i = numNotes; i-- > 0;)
        if (notes[i].steps > 0 && --notes[i].steps == 0)
            endNote (i);
}

void Synth::releaseAll()
{
    // From the oldest, so one-note patches don't slide back through the others
    for (size_t i = 0; i < numNotes;)
        notes[i].steps > 0 || notes[i].samples > 0 ? endNote (i) : (void) ++i;
}

void Synth::releaseKeys()
{
    for (size_t i = 0; i < numNotes;)
        notes[i].steps == 0 && notes[i].samples == 0 ? endNote (i) : (void) ++i;
}

void Synth::silence()
{
    numNotes = 0;
    lastPitch = -1.0f;
    for (auto& v : voices)
        v.active = v.held = v.cut = false;
}

void Synth::releaseKey (int pitch)
{
    for (size_t i = 0; i < numNotes;)
        notes[i].steps == 0 && notes[i].samples == 0 && notes[i].pitch == pitch ? endNote (i) : (void) ++i;
}

//==============================================================================
void Synth::advance (Voice& v, int numSamples, double bpm)
{
    const auto seconds = (float) (numSamples / rate);
    v.seconds += seconds;

    for (int i = 0; i < param::numEnvs; ++i)
        if (plan->envUsed[(size_t) i])
            v.envs[(size_t) i].advance (seconds, v.values.data() + param::env (i, 0));

    for (int i = 0; i < param::numLfos; ++i)
    {
        auto& phase = v.lfoPhase[(size_t) i];
        phase += seconds * (float) (bpm / 60.0) / toBeats (v.values[(size_t) param::lfo (i, param::rate)]);
        phase -= std::floor (phase);
    }

    if (v.slide != 0.0f)
    {
        const auto target = (float) v.note.pitch;
        v.pitch += v.slide * seconds;
        if (v.slide > 0.0f ? v.pitch >= target : v.pitch <= target)
        {
            v.pitch = target;
            v.slide = 0.0f;
        }
    }
}

// Moves the knobs by whatever is linked to them. Links to a macro, an envelope or an LFO take effect one block later.
void Synth::work (Voice& v)
{
    std::array<float, source::count> from {};
    for (int i = 0; i < param::numEnvs; ++i)
        from[(size_t) i] = v.envs[(size_t) i].level;
    for (int i = 0; i < param::numLfos; ++i)
        if (plan->lfoUsed[(size_t) i])
        {
            const auto t = v.lfoPhase[(size_t) i] * (float) SynthPlan::lfoSize;
            const auto at = juce::jlimit (0, SynthPlan::lfoSize - 1, (int) t);
            const auto& shape = plan->lfos[(size_t) i];
            const auto y = shape[(size_t) at] + (shape[(size_t) at + 1] - shape[(size_t) at]) * (t - (float) at);
            from[(size_t) (source::lfos + i)] = y;
        }
    for (int i = 0; i < param::numMacros; ++i)
        from[(size_t) (source::macros + i)] = v.values[(size_t) (param::macros + i)];
    from[source::velocity] = v.note.velocity;
    from[source::wheel] = values[param::wheel];

    std::array<float, param::numLfos> fade;
    for (int i = 0; i < param::numLfos; ++i)
        fade[(size_t) i] = juce::jmin (1.0f, v.seconds / toSeconds (v.values[(size_t) param::lfo (i, param::fadeIn)]));

    v.values = values;
    v.bend.fill (wheelBend);
    for (const auto& m : plan->moves)
    {
        auto amount = from[(size_t) m.source];
        if (m.bothWays)
            amount = amount * 2.0f - 1.0f;         // so vibrato stays in tune
        if (source::isLfo (m.source))
            amount *= fade[(size_t) (m.source - source::lfos)];
        amount *= m.amount;

        if (param::isPitch (m.target))
            v.bend[(size_t) (m.target / param::perOsc)] += amount;
        else
            v.values[(size_t) m.target] += amount;
    }
    for (const auto& m : plan->moves)
        if (! param::isPitch (m.target))
            v.values[(size_t) m.target] = juce::jlimit (0.0f, 1.0f, v.values[(size_t) m.target]);
}

void Synth::render (float* left, float* right, int numSamples, double bpm)
{
    const Voice* newest = nullptr;
    for (const auto& v : voices)
        if (v.active && ! v.cut && (newest == nullptr || v.age > newest->age))
            newest = &v;
    if (newest != nullptr)
        lastNote = newest->pitch + wheelBend;

    for (int done = 0; done < numSamples;)
    {
        auto count = juce::jmin (block, numSamples - done);
        for (size_t i = 0; i < numNotes; ++i)
            if (notes[i].samples > 0)
                count = juce::jmin (count, notes[i].samples);

        // Turning a knob takes a few milliseconds, so it doesn't click
        const auto speed = 1.0f - std::exp ((float) (-count / (0.008 * rate)));
        for (int i = 0; i < param::count; ++i)
        {
            auto& value = values[(size_t) i];
            const auto target = getTarget (i);
            value = glides (i) && std::abs (target - value) > 1.0e-4f ? value + (target - value) * speed : target;
        }

        for (auto& v : voices)
            if (v.active)
                renderVoice (v, left + done, right + done, count, bpm);

        for (size_t i = numNotes; i-- > 0;)
            if (notes[i].samples > 0 && (notes[i].samples -= count) == 0)
                endNote (i);

        beat += count / rate * bpm / 60.0;
        done += count;
    }
    report();
}

void Synth::renderVoice (Voice& v, float* left, float* right, int numSamples, double bpm)
{
    advance (v, numSamples, bpm);
    work (v);

    Stereo dry, filtered[param::numFilters];
    const auto clear = [&] (Stereo& s)
    {
        juce::FloatVectorOperations::clear (s.left.data(), padded);
        juce::FloatVectorOperations::clear (s.right.data(), padded);
    };
    clear (dry);
    std::array<bool, param::numFilters> fed {};

    // Sends a sound to the filters it's routed to, or straight out if those are off
    std::array<Stereo*, 2> outs {};
    const auto send = [&] (int route)
    {
        int count = 0;
        for (int f = 0; f < param::numFilters; ++f)
            if ((route == Route::both || route == f) && plan->on[(size_t) (SynthPatch::filter1 + f)])
            {
                if (! std::exchange (fed[(size_t) f], true))
                    clear (filtered[f]);
                outs[(size_t) count++] = &filtered[f];
            }
        if (count == 0)
            outs[(size_t) count++] = &dry;
        return count;
    };

    for (int i = 0; i < param::numOscs; ++i)
        if (plan->on[(size_t) (SynthPatch::osc1 + i)])
        {
            const auto count = send (plan->route[(size_t) i]);
            const auto level = juce::square (v.values[(size_t) param::osc (i, param::level)]);
            if (plan->warp[(size_t) i] == Warp::grain)
            {
                renderGrains (v, i, *plan->table[(size_t) i], level, v.waves[(size_t) i].level, outs.data(), count, numSamples);
                continue;
            }
            v.grains[(size_t) i].running = false;
            renderWave (v, i, *plan->table[(size_t) i], plan->warp[(size_t) i], level, v.waves[(size_t) i].level, outs.data(), count, numSamples);
        }
    if (plan->on[SynthPatch::sub])
    {
        Stereo* direct = &dry;
        renderWave (v, param::numOscs, *Wavetables::get()[Wavetables::sub], Warp::none, juce::square (v.values[param::sub + 1]), v.waves[param::numOscs].level, &direct, 1, numSamples);
    }
    if (plan->on[SynthPatch::noise])
    {
        send (Route::first);
        renderNoise (v, *outs[0], numSamples);
    }
    for (int f = 0; f < param::numFilters; ++f)
        if (fed[(size_t) f])
            renderFilter (v, f, filtered[f], dry, numSamples);

    // Sized so a few notes together leave the mixer some room
    auto gain = v.cut ? juce::jmax (0.0f, v.gain - (float) numSamples / (float) (0.003 * rate) * 0.3f)
                      : 0.42f * v.envs[0].level * v.note.velocity * juce::square (v.values[param::volume]);
    const auto change = (gain - v.gain) / (float) numSamples;
    auto now = v.gain;
    for (int i = 0; i < numSamples; ++i)
    {
        left[i] += dry.left[(size_t) i] * now;
        right[i] += dry.right[(size_t) i] * now;
        now += change;
    }
    v.gain = gain;
    if ((v.cut && gain <= 0.0f) || v.envs[0].stage == Envelope::done)
        v.active = false;
}

void Synth::renderWave (Voice& v, int index, const Wavetable& table, int warp, float level, float& lastLevel, Stereo* const* outs, int numOuts, int numSamples)
{
    auto& w = v.waves[(size_t) index];
    const auto isSub = index == param::numOscs;
    const auto* knobs = v.values.data() + (isSub ? param::sub : param::osc (index, 0));
    const auto place = isSub ? (float) plan->subShape * 0.5f : knobs[param::pos];
    const auto warping = isSub ? 0.0f : knobs[param::warp];
    const auto count = isSub ? 1 : toUnison (knobs[param::unison]);
    const auto turned = isSub ? knobs[0] : knobs[param::pitch];

    const auto pitch = v.pitch + turned * 48.0f - 24.0f + v.bend[(size_t) index];
    const auto cycles = juce::jmin (0.45f, 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / (float) rate);
    const auto spread = isSub ? 0.0f : juce::square (knobs[param::detune]) * 100.0f * 0.00057762265f;   // cents, as a power of e

    // The frames to read, moving smoothly if the place in the table is
    // Warping adds overtones, so it happens at double rate. Crushing is meant to be rough.
    const auto twice = warp != Warp::none && warp != Warp::crush;
    const auto numMade = twice ? numSamples * 2 : numSamples;
    const auto detail = Wavetable::levelFor (cycles * (twice ? 0.5f : 1.0f) * std::exp (spread) * warpSpeed (warp, juce::jmax (warping, w.warp)));
    const auto last = (float) (table.getNumFrames() - 1);
    const auto from = w.place * last, moving = (place - w.place) * last / (float) numMade;
    const auto twisting = (warping - w.warp) / (float) numMade;
    const auto ramp = _mm_mul_ps (_mm_setr_ps (0.0f, 1.0f, 2.0f, 3.0f), all (moving));
    std::array<Quad, padded / 4> quads;
    auto blending = false;
    for (int i = 0, q = 0; i < numMade; i += 4, ++q)
    {
        const auto at = from + moving * (float) i;
        const auto frame = juce::jlimit (0, table.getNumFrames() - 2, (int) at);
        auto& quad = quads[(size_t) q];
        quad.a = table.frame (frame, detail);
        quad.b = quad.a + Wavetable::stride;
        quad.warp = w.warp + twisting * (float) i;
        const auto part = at - (float) frame;
        if (moving == 0.0f && part >= 1.0f)
            std::swap (quad.a, quad.b);            // exactly on the last frame
        else
            blending = blending || moving != 0.0f || part > 0.0f;
        quad.blend = _mm_min_ps (all (1.0f), _mm_max_ps (_mm_setzero_ps(), _mm_add_ps (all (part), ramp)));

        if (warp == Warp::sync)
        {
            auto end = 1.0f + 4.0f * quad.warp;
            end -= std::floor (end);
            const auto leap = [end] (const float* f) { return read (f, 0.0f) - read (f, end); };
            quad.jump = leap (quad.a) + (leap (quad.b) - leap (quad.a)) * juce::jlimit (0.0f, 1.0f, part) * (blending ? 1.0f : 0.0f);
        }
    }
    w.place = place;
    w.warp = warping;

    Stereo sound;
    juce::FloatVectorOperations::clear (sound.left.data(), padded);
    juce::FloatVectorOperations::clear (sound.right.data(), padded);
    const auto play = waveFunctions[(size_t) warp][blending ? 1 : 0];
    const auto volume = 1.0f / std::sqrt ((float) count);
    if (w.twice != twice)
        w.numRunning = 0;                          // the steps from last time were for the other rate

    for (int i = 0; i < count; ++i)
    {
        // Spread evenly, from the lowest to the highest, on alternating sides
        const auto place1 = count == 1 ? 0.0f : 2.0f * (float) i / (float) (count - 1) - 1.0f;
        const auto e = place1 * spread;
        const auto tuned = juce::jmin (0.49f, cycles * (1.0f + e + e * e * 0.5f));
        const auto step = (std::uint32_t) ((double) tuned * (twice ? 2147483648.0 : 4294967296.0));
        const auto before = i < w.numRunning ? w.step[(size_t) i] : step;
        const auto change = (std::int32_t) (((std::int64_t) step - (std::int64_t) before) / numMade);
        const auto pan = count == 1 ? 0.0f : knobs[param::width] * ((i & 1) != 0 ? -place1 : place1);
        play (quads.data(), numMade, w.phase[(size_t) i], before, change, volume * std::sqrt (1.0f - pan), volume * std::sqrt (1.0f + pan), sound.left.data(), sound.right.data());

        const auto n = (std::uint32_t) numMade;
        w.phase[(size_t) i] += n * before + n * (n - 1) / 2 * (std::uint32_t) change;
        w.step[(size_t) i] = step;
    }
    w.numRunning = count;
    w.twice = twice;
    if (twice)
        halveRate (w.halving, sound.left, sound.right, numSamples);

    for (int i = 0; i < numOuts; ++i)
    {
        addTo (outs[i]->left, sound.left, lastLevel, level, numSamples);
        addTo (outs[i]->right, sound.right, lastLevel, level, numSamples);
    }
    lastLevel = level;
}

void Synth::renderGrains (Voice& v, int index, const Wavetable& table, float level, float& lastLevel, Stereo* const* outs, int numOuts, int numSamples)
{
    auto& w = v.waves[(size_t) index];
    auto& g = v.grains[(size_t) index];
    const auto* knobs = v.values.data() + param::osc (index, 0);
    const auto count = toUnison (knobs[param::unison]);
    const auto pitch = v.pitch + knobs[param::pitch] * 48.0f - 24.0f + v.bend[(size_t) index];
    const auto cycles = juce::jmin (0.45f, 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / (float) rate);
    const auto spread = juce::square (knobs[param::detune]) * 100.0f * 0.00057762265f;
    const auto speed = juce::jmin (0.4f, table.getGrainHz() * std::exp2 ((v.values[(size_t) param::grainShift (index)] - 0.5f) * 4.0f) / (float) rate);
    const auto detail = Wavetable::levelFor (speed);

    // It goes through the table and back again, starting from the index
    g.moved = std::fmod (g.moved + toGrainSpeed (v.values[(size_t) param::grainMotion (index)]) * (float) (numSamples / rate) / table.getSeconds(), 2.0f);
    const auto along = std::fmod (knobs[param::pos] + g.moved, 2.0f);
    w.place = along > 1.0f ? 2.0f - along : along;
    const auto at = w.place * (float) (table.getNumFrames() - 1);
    const auto frame = juce::jlimit (0, table.getNumFrames() - 2, (int) at);

    const auto starting = ! std::exchange (g.running, true);
    if (starting)
        g.count.fill (0);
    if (starting || w.twice)
        w.numRunning = 0;
    w.twice = false;

    Stereo sound;
    juce::FloatVectorOperations::clear (sound.left.data(), padded);
    juce::FloatVectorOperations::clear (sound.right.data(), padded);
    const auto volume = 1.0f / std::sqrt ((float) count);
    for (int i = 0; i < count; ++i)
    {
        const auto place = count == 1 ? 0.0f : 2.0f * (float) i / (float) (count - 1) - 1.0f;
        const auto e = place * spread;
        const auto tuned = juce::jmin (0.49f, cycles * (1.0f + e + e * e * 0.5f));
        const auto step = (std::uint32_t) ((double) tuned * 4294967296.0);
        const auto isNew = i >= w.numRunning;
        const auto before = isNew ? step : w.step[(size_t) i];
        const auto pan = count == 1 ? 0.0f : knobs[param::width] * ((i & 1) != 0 ? -place : place);
        const auto left = volume * std::sqrt (1.0f - pan), right = volume * std::sqrt (1.0f + pan);
        auto& list = g.grains[(size_t) i];
        auto& number = g.count[(size_t) i];
        if (isNew)
            number = 0;

        // Two cycles long, unless the note is so high that too many would sound at once. Either way it stays about as loud.
        const auto times = tuned / speed;
        const auto length = Wavetable::getGrainLength (times);
        const auto loud = table.getGrainGain (frame, times);

        const auto play = [&] (Grain& grain, int from)
        {
            const auto* a = table.frame (juce::jmin (grain.frame, table.getNumFrames() - 2), detail);
            const auto ends = from + (int) std::ceil ((grain.length - grain.time) / speed);
            addGrain (a, a + Wavetable::stride, grain.blend, grain.time, speed, grain.length, left * grain.volume, right * grain.volume, sound.left, sound.right, from, juce::jmin (numSamples, ends));
            grain.time += speed * (float) (numSamples - from);
        };
        for (int n = 0; n < number; ++n)
            play (list[(size_t) n], 0);

        // One starts each time the note's cycle comes round
        const auto perSample = ((double) before + (double) step) * 0.5 / 4294967296.0;
        const auto phase = (double) w.phase[(size_t) i] / 4294967296.0;
        const auto total = (std::uint64_t) w.phase[(size_t) i] + (std::uint64_t) (perSample * numSamples * 4294967296.0);
        const auto rounds = (int) (total >> 32);
        for (int k = isNew ? 0 : 1; k <= rounds && number < GrainState::most; ++k)
        {
            const auto when = k == 0 ? 0.0 : juce::jlimit (0.0, numSamples - 1.0e-6, (k - phase) / perSample);
            const auto first = (int) std::ceil (when);
            auto& grain = list[(size_t) number++];
            grain = { (float) (first - when) * speed, length, loud, at - (float) frame, frame };
            if (first < numSamples)
                play (grain, first);
        }
        number = (int) (std::remove_if (list.begin(), list.begin() + number, [] (const Grain& x) { return x.time >= x.length; }) - list.begin());

        w.phase[(size_t) i] = (std::uint32_t) total;
        w.step[(size_t) i] = step;
    }
    w.numRunning = count;

    for (int i = 0; i < numOuts; ++i)
    {
        addTo (outs[i]->left, sound.left, lastLevel, level, numSamples);
        addTo (outs[i]->right, sound.right, lastLevel, level, numSamples);
    }
    lastLevel = level;
}

void Synth::renderNoise (Voice& v, Stereo& out, int numSamples)
{
    const auto level = juce::square (v.values[param::noise + 1]);
    const auto change = (level - v.noiseLevel) / (float) numSamples;
    const auto brightness = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 150.0f * std::pow (130.0f, v.values[param::noise]) / (float) rate);
    const auto perSample = (float) (48000.0 / rate);
    auto gain = v.noiseLevel;

    for (size_t i = 0; i < (size_t) numSamples; ++i)
    {
        for (size_t side = 0; side < 2; ++side)
        {
            auto& body = v.noise[side];
            auto& soft = v.noise[2 + side];
            auto sound = random();
            if (plan->noiseType == NoiseType::vinyl)
            {
                // Now and then a crackle, over a faint hiss
                const auto crackle = random() > 1.0f - 0.0006f * perSample ? sound * 6.0f : 0.0f;
                body = body * 0.6f + crackle;
                sound = body + sound * 0.05f;
            }
            else if (plan->noiseType == NoiseType::rumble)
            {
                body += (sound - body) * 0.012f * perSample;
                sound = body * 7.0f;
            }
            soft += (sound - soft) * brightness;
            (side == 0 ? out.left : out.right)[i] += soft * gain;
        }
        gain += change;
    }
    v.noiseLevel = level;
}

//==============================================================================
void Synth::renderFilter (Voice& v, int index, Stereo& in, Stereo& out, int numSamples)
{
    auto& f = v.filters[(size_t) index];
    const auto* knobs = v.values.data() + param::filter (index, 0);
    const auto type = plan->filter[(size_t) index];
    if (f.type != type)
    {
        const auto left = f.lastLeft, right = f.lastRight, drive = f.drive, mix = f.mix;
        f = {};
        f.type = type;
        f.fresh = true;
        f.lastLeft = left;
        f.lastRight = right;
        f.drive = drive;
        f.mix = mix;
        clearComb (v, (size_t) index);
    }

    const auto keys = knobs[param::follow] * (v.pitch - 60.0f);
    const auto follow = keys / (12.0f * 9.9657843f);          // the cutoff knob covers just under ten octaves
    const auto cutoff = juce::jlimit (0.0f, 1.0f, knobs[param::cutoff] + follow);
    const auto top = (float) (0.45 * rate);
    const auto hz = juce::jmin (top, toHz (cutoff));

    // Drive, on what goes in. Working at twice the rate keeps the new overtones cleaner.
    const auto drive = knobs[param::drive];
    if (f.fresh)
    {
        f.drive = drive;
        f.mix = knobs[param::mix];
    }
    Stereo wet;
    if (drive > 0.0f || f.drive > 0.0f)
    {
        const auto boost = [] (float d) { return 1.0f + 14.0f * d * d; };
        const auto change = (drive - f.drive) / (float) numSamples;
        for (int side = 0; side < 2; ++side)
        {
            const auto& source = side == 0 ? in.left : in.right;
            auto& destination = side == 0 ? wet.left : wet.right;
            auto& last = side == 0 ? f.lastLeft : f.lastRight;
            auto amount = f.drive;
            for (size_t i = 0; i < (size_t) numSamples; ++i, amount += change)
            {
                const auto g = boost (amount), x = source[i];
                const auto heavy = 0.5f * (squash (g * 0.5f * (x + last)) + squash (g * x)) / std::sqrt (g);
                destination[i] = x + (heavy - x) * juce::jmin (1.0f, amount * 8.0f);
                last = x;
            }
        }
    }
    else
    {
        std::copy_n (in.left.begin(), numSamples, wet.left.begin());
        std::copy_n (in.right.begin(), numSamples, wet.right.begin());
        f.lastLeft = in.left[(size_t) numSamples - 1];
        f.lastRight = in.right[(size_t) numSamples - 1];
    }
    f.drive = drive;

    if (type == FilterType::comb)
    {
        const auto delay = juce::jlimit (2.0f, (float) (rate / 20.0), (float) rate / hz) - 0.5f;
        const auto feedback = 0.4f + knobs[param::reso] * 0.55f;
        if (f.fresh)
        {
            f.delay = delay;
            f.feedback = feedback;
        }
        auto& line = v.combs[(size_t) index];
        const auto mask = (int) line.size() / 2 - 1;
        auto length = f.delay, amount = f.feedback;
        const auto longer = (delay - f.delay) / (float) numSamples, more = (feedback - f.feedback) / (float) numSamples;
        for (size_t i = 0; i < (size_t) numSamples; ++i)
        {
            const auto whole = (int) length;
            const auto part = length - (float) whole;
            for (int side = 0; side < 2; ++side)
            {
                const auto past = [&] (int n) { return line[(size_t) (((f.write - n) & mask) * 2 + side)]; };
                const auto echo = 0.5f * (past (whole) * (1.0f - part) + past (whole + 1) + past (whole + 2) * part);
                auto& sample = (side == 0 ? wet.left : wet.right)[i];
                const auto made = sample + amount * echo;
                line[(size_t) ((f.write & mask) * 2 + side)] = made;
                sample = made * (1.0f - 0.7f * amount);
            }
            f.write = (f.write + 1) & mask;
            length += longer;
            amount += more;
        }
        f.delay = delay;
        f.feedback = feedback;
    }
    else if (isTunedComb (type))
        v.tuned[(size_t) index].run ((Comb::Kind) (type - FilterType::combPlus), hz, knobs[param::reso], combDamping (type), wet.left.data(), wet.right.data(), numSamples);
    else
    {
        if (type == FilterType::combVowel)           // rings at the note itself, and the cutoff is the shape of the mouth
            v.tuned[(size_t) index].run (Comb::plus, juce::jmin (top, 440.0f * std::exp2 ((v.pitch + wheelBend - 69.0f) / 12.0f)), knobs[param::reso], combDamping (type), wet.left.data(), wet.right.data(), numSamples);

        // Left and right go side by side, with room beside them for the second half of a steeper filter
        const auto k = 1.0f / filterQ (knobs[param::reso]);
        const auto isVowel = type == FilterType::vowel || type == FilterType::combVowel;
        float straight = 0.0f, band = 0.0f, low = 0.0f;
        switch (type)
        {
            case FilterType::low:
            case FilterType::low24:    low = 1.0f; break;
            case FilterType::high:     straight = 1.0f; band = -k; low = -1.0f; break;
            case FilterType::band:     band = k * (1.0f + 1.8f * knobs[param::reso]); break;
            case FilterType::notch:    straight = 1.0f; band = -k; break;
            default:                   break;
        }

        const auto formants = vowelHz (cutoff);
        constexpr std::array<float, 3> loud { 1.6f, 1.1f, 0.7f };
        const auto source = wet;
        juce::FloatVectorOperations::clear (wet.left.data(), padded);
        juce::FloatVectorOperations::clear (wet.right.data(), padded);
        for (size_t s = 0; s < (isVowel ? loud.size() : 1); ++s)
        {
            auto& stage = f.stages[s];
            const auto g = std::tan (juce::MathConstants<float>::pi * (isVowel ? juce::jmin (top, formants[s]) : hz) / (float) rate);
            const auto k1 = isVowel ? 1.0f / (4.0f + knobs[param::reso] * 10.0f) : k, k2 = type == FilterType::low24 ? 1.0f / 0.8f : k1;
            const auto first = 1.0f / (1.0f + g * (g + k1)), second = 1.0f / (1.0f + g * (g + k2));

            auto target = stage;
            target.a1 = _mm_setr_ps (first, first, second, second);
            target.a2 = _mm_mul_ps (all (g), target.a1);
            target.a3 = _mm_mul_ps (all (g), target.a2);
            target.band = all (isVowel ? loud[s] * k1 : band);
            if (f.fresh)
                stage = target;
            if (type == FilterType::low24)
                runStage<true> (stage, target, f.made, straight, low, source, wet, numSamples);
            else
                runStage<false> (stage, target, f.made, straight, low, source, wet, numSamples);
        }
    }

    // Blend with the sound from before the filter
    const auto mix = knobs[param::mix];
    for (const auto& [from, to, made] : { std::tuple (&in.left, &out.left, &wet.left), std::tuple (&in.right, &out.right, &wet.right) })
    {
        addTo (*to, *made, f.mix, mix, numSamples);
        if (mix < 1.0f || f.mix < 1.0f)
            addTo (*to, *from, 1.0f - f.mix, 1.0f - mix, numSamples);
    }
    f.mix = mix;
    f.fresh = false;
}

//==============================================================================
void Synth::report()
{
    std::array<std::uint64_t, 2> held {};
    for (size_t i = 0; i < numNotes; ++i)
        held[(size_t) (notes[i].pitch / 64)] |= std::uint64_t (1) << (notes[i].pitch % 64);
    for (size_t i = 0; i < held.size(); ++i)
        scope.held[i].store (held[i], std::memory_order_relaxed);

    const Voice* newest = nullptr;
    for (const auto& v : voices)
        if (v.active && ! v.cut && (newest == nullptr || v.age > newest->age))
            newest = &v;

    scope.sounding.store (newest != nullptr, std::memory_order_relaxed);
    if (newest == nullptr)
        return;

    for (int i = 0; i < param::count; ++i)
        scope.values[(size_t) i].store (juce::jlimit (0.0f, 1.0f, newest->values[(size_t) i] + (param::isPitch (i) ? (newest->bend[(size_t) (i / param::perOsc)] - wheelBend) / 48.0f : 0.0f)), std::memory_order_relaxed);
    for (int i = 0; i < param::numOscs; ++i)
        if (plan->warp[(size_t) i] == Warp::grain && plan->on[(size_t) (SynthPatch::osc1 + i)])
            scope.values[(size_t) param::osc (i, param::pos)].store (newest->waves[(size_t) i].place, std::memory_order_relaxed);    // where its motion has taken it
    for (size_t i = 0; i < newest->envs.size(); ++i)
        scope.envs[i].store ((float) newest->envs[i].stage + juce::jmin (0.999f, newest->envs[i].along), std::memory_order_relaxed);
    for (size_t i = 0; i < newest->lfoPhase.size(); ++i)
        scope.lfos[i].store (newest->lfoPhase[i], std::memory_order_relaxed);
}

} // namespace deadbeat
