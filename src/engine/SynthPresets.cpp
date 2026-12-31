#include "SynthPatch.h"

// The synth sounds that come with Deadbeat. Each is written in real units, and has four macros that do something useful for that sound.
namespace deadbeat
{

namespace
{
    using namespace param;
    using W = Wave;
    using F = FilterType;
    using E = EffectType;
    using Points = std::vector<LfoShape::Point>;

    enum From { env1 = source::envs, env2, env3, lfo1, lfo2, lfo3, lfo4, m1, m2, m3, m4, hit = source::velocity, wheelUp = source::wheel };
    enum Rate { bars4, bars2, bar, half, quarter, eighth, triplet, sixteenth, thirtySecond };

    // Knob values from real ones
    float hertz (float hz)       { return std::log (hz / 20.0f) / std::log (1000.0f); }
    float seconds (float s)      { return std::cbrt (juce::jmax (0.0f, s - 0.002f) / 8.0f); }
    float cents (float c)        { return std::sqrt (c / 100.0f); }
    float semis (int n)          { return (float) (n + 24) / 48.0f; }

    // And how far a link moves them
    float octaves (float n)      { return n / 9.9657843f; }                                   // of a filter's cutoff
    float bend (float st)        { return std::copysign (std::sqrt (std::abs (st) / 24.0f), st); }

    // The knobs, by short names
    const int pos1 = osc (0, pos), pos2 = osc (1, pos), warp1 = osc (0, param::warp), warp2 = osc (1, param::warp), det1 = osc (0, detune), det2 = osc (1, detune),
              wide1 = osc (0, width), wide2 = osc (1, width), pitch1 = osc (0, pitch), pitch2 = osc (1, pitch), level1 = osc (0, level), level2 = osc (1, level),
              subPitch = param::sub, subLevel = param::sub + 1, noiseTone = param::noise, noiseLevel = param::noise + 1,
              cut1 = filter (0, cutoff), cut2 = filter (1, cutoff), res1 = filter (0, reso), res2 = filter (1, reso), drive1 = filter (0, drive), drive2 = filter (1, drive), mix1 = filter (0, mix), mix2 = filter (1, mix),
              attack1 = env (0, attack), decay1 = env (0, decay), sustain1 = env (0, sustain), release1 = env (0, release), decay2 = env (1, decay), decay3 = env (2, decay), rate1 = lfo (0, rate), rate2 = lfo (1, rate);

    const int motion1 = grainMotion (0), shift1 = grainShift (0), shift2 = grainShift (1);

    // Shapes for LFOs
    const Points round { { 0, 0 }, { 0.5f, 1 }, { 1, 0 } }, vibrato { { 0, 0.5f }, { 0.25f, 1 }, { 0.75f, 0 }, { 1, 0.5f } }, falling { { 0, 1 }, { 1, 0 } }, rising { { 0, 0 }, { 1, 1 } },
                 square { { 0, 1 }, { 0.5f, 1 }, { 0.5f, 0 }, { 1, 0 } }, pump { { 0, 0 }, { 0.12f, 0.08f }, { 0.55f, 0.85f }, { 0.8f, 1 }, { 1, 1 } }, wander { { 0, 0.4f }, { 0.2f, 0.9f }, { 0.45f, 0.3f }, { 0.7f, 0.75f }, { 0.85f, 0.1f }, { 1, 0.4f } };

    // Steps of the same length, each held
    Points steps (std::initializer_list<float> heights)
    {
        Points p;
        const auto each = 1.0f / (float) heights.size();
        auto x = 0.0f;
        for (const auto y : heights)
        {
            if (! p.empty() && p.back().y == y)
                p.back().x = x + each;
            else
            {
                p.push_back ({ x, y });
                p.push_back ({ x + each, y });
            }
            x += each;
        }
        p.back().x = 1.0f;
        return p;
    }

    // Steps of a tune, in semitones from the note played, for an LFO that moves pitch by up to an octave
    Points tune (std::initializer_list<int> notes)
    {
        Points p;
        const auto each = 1.0f / (float) notes.size();
        auto x = 0.0f;
        for (const auto n : notes)
        {
            const auto y = 0.5f + (float) n / 24.0f;
            p.push_back ({ x, y });
            p.push_back ({ x + each, y });
            x += each;
        }
        p.back().x = 1.0f;
        return p;
    }

    class Make
    {
    public:
        Make (const char* name)
        {
            p.name = name;
            p.on = {};
            p.macros = { "Tone", "Grit", "Motion", "Length" };
        }
        operator SynthPatch() const    { return p; }

        Make& wave (int n, int table, float place, float loud, int turned = 0, int route = Route::first)
        {
            const auto i = (size_t) n - 1;
            p.on[i] = true;
            p.table[i] = table;
            p.route[i] = route;
            set (osc (n - 1, pos), place);
            set (osc (n - 1, level), loud);
            return set (osc (n - 1, pitch), semis (turned));
        }
        Make& spread (int n, int voices, float byCents, float wide)
        {
            set (osc (n - 1, unison), (float) (voices - 1) / 15.0f);
            set (osc (n - 1, detune), cents (byCents));
            return set (osc (n - 1, width), wide);
        }
        Make& warped (int n, int type, float amount)
        {
            p.warp[(size_t) n - 1] = type;
            return set (osc (n - 1, param::warp), amount);
        }
        Make& sub (int shape, float loud, int turned = -12)
        {
            p.on[SynthPatch::sub] = true;
            p.subShape = shape;
            set (subLevel, loud);
            return set (subPitch, semis (turned));
        }
        Make& noise (int type, float loud, float tone)
        {
            p.on[SynthPatch::noise] = true;
            p.noiseType = type;
            set (noiseLevel, loud);
            return set (noiseTone, tone);
        }
        Make& filter (int n, int type, float hz, float resonance, float driven = 0.0f, float keys = 0.0f, float wet = 1.0f)
        {
            p.on[(size_t) (SynthPatch::filter1 + n - 1)] = true;
            p.filter[(size_t) n - 1] = type;
            set (param::filter (n - 1, cutoff), hertz (hz));
            set (param::filter (n - 1, reso), resonance);
            set (param::filter (n - 1, drive), driven);
            set (param::filter (n - 1, follow), keys);
            return set (param::filter (n - 1, mix), wet);
        }
        // Cutoff stands for a mouth here: 0 is oo, then oh, ah, eh, and 1 is ee
        Make& mouth (int n, float shape, float resonance, float driven = 0.0f, float wet = 1.0f)
        {
            filter (n, F::vowel, 100.0f, resonance, driven, 0.0f, wet);
            return set (param::filter (n - 1, cutoff), shape);
        }
        Make& env (int n, float a, float d, float s, float r)
        {
            set (param::env (n - 1, attack), seconds (a));
            set (param::env (n - 1, decay), seconds (d));
            set (param::env (n - 1, sustain), s);
            return set (param::env (n - 1, release), seconds (r));
        }
        Make& lfo (int n, Rate speed, Points shape, bool smooth = true, bool eachNote = false, float fade = 0.0f)
        {
            auto& l = p.lfos[(size_t) n - 1];
            l.points = std::move (shape);
            l.smooth = smooth;
            l.perNote = eachNote;
            set (param::lfo (n - 1, rate), (float) speed / 8.0f);
            return set (param::lfo (n - 1, fadeIn), fade > 0.0f ? seconds (fade) : 0.0f);
        }
        Make& link (int from, int to, float amount)
        {
            const auto did = p.link (from, to, amount);
            jassertquiet (did);
            return *this;
        }
        Make& macro (int n, const char* name, std::initializer_list<std::pair<int, float>> moves, float start = 0.0f)
        {
            p.macros[(size_t) n - 1] = name;
            for (const auto& [to, amount] : moves)
                link (m1 + n - 1, to, amount);
            return set (macros + n - 1, start);
        }
        Make& mono (float slide = 0.0f)
        {
            p.mono = true;
            return set (glide, slide > 0.0f ? seconds (slide) : 0.0f);
        }
        // A comb in tune with the note
        Make& tuned (int n)            { return set (param::filter (n - 1, cutoff), combTuned); }
        Make& grains (int n, float motion, float shift)
        {
            set (grainMotion (n - 1), motion);
            return set (grainShift (n - 1), shift);
        }
        struct Turned { int knob; float to; };
        Make& fx (EffectType type, std::initializer_list<Turned> changes)
        {
            EffectSettings e (type);
            for (const auto& c : changes)
                e.values[(size_t) c.knob] = c.to;
            p.effects.push_back (e);
            return *this;
        }
        Make& slide (float time)       { return set (glide, seconds (time)); }
        Make& loud (float v)           { return set (volume, v); }

    private:
        Make& set (int index, float v)
        {
            p.values[(size_t) index] = juce::jlimit (0.0f, 1.0f, v);
            return *this;
        }
        SynthPatch p;
    };

    //==============================================================================
    std::vector<SynthPatch> subs()
    {
        return {
            Make ("Overdraft 808").loud (0.79f).wave (1, W::due, 0.06f, 1.0f).wave (2, W::due, 0, 0.85f, 0, Route::none).filter (1, F::low24, 1400, 0.0f, 0.3f).env (1, 0, 2.2f, 0, 0.18f).env (2, 0, 0.09f, 0, 0.05f)
                .link (env2, pitch1, bend (14)).link (env2, pitch2, bend (14)).macro (1, "Tone", { { cut1, octaves (2) }, { pos1, 0.4f } }).macro (2, "Dirt", { { drive1, 0.6f }, { cut1, octaves (1) } }).macro (3, "Knock", { { decay2, 0.22f }, { pos1, 0.12f } }).macro (4, "Length", { { decay1, 0.3f } })
                .link (hit, cut1, octaves (1)).mono (0.07f),
            Make ("Clean Slate 808").loud (1.00f).wave (1, W::due, 0, 1.0f).filter (1, F::low, 700, 0).env (1, 0.003f, 3.0f, 0, 0.25f).env (2, 0, 0.05f, 0, 0.05f)
                .link (env2, pitch1, bend (7)).macro (1, "Tone", { { pos1, 0.35f }, { cut1, octaves (2) } }).macro (2, "Warmth", { { drive1, 0.35f } }).macro (3, "Knock", { { decay2, 0.25f } }).macro (4, "Length", { { decay1, 0.28f } }).mono (0.08f),
            Make ("Past Due 808").loud (0.86f).wave (1, W::due, 0.12f, 1.0f).wave (2, W::due, 0, 0.85f, 0, Route::none).filter (1, F::low24, 2600, 0.1f, 0.72f).env (1, 0, 2.6f, 0.1f, 0.2f).env (2, 0, 0.12f, 0, 0.05f)
                .link (env2, pitch1, bend (19)).link (env2, pitch2, bend (19)).link (env2, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Dirt", { { drive1, 0.28f }, { pos1, 0.25f } }).macro (3, "Fold", { { warp1, 0.5f } }).macro (4, "Length", { { decay1, 0.25f }, { sustain1, 0.4f } })
                .warped (1, Warp::fm, 0).mono (0.06f),
            Make ("Short Notice").loud (1.00f).wave (1, W::due, 0.04f, 1.0f).wave (2, W::due, 0, 0.85f, 0, Route::none).filter (1, F::low24, 1800, 0, 0.25f).env (1, 0, 0.55f, 0, 0.08f).env (2, 0, 0.07f, 0, 0.05f)
                .link (env2, pitch1, bend (24)).link (env2, pitch2, bend (24)).macro (1, "Tone", { { pos1, 0.4f }, { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.6f } }).macro (3, "Knock", { { decay2, 0.2f } }).macro (4, "Length", { { decay1, 0.3f } }).mono(),
            Make ("Debt Slide").loud (0.75f).wave (1, W::due, 0.1f, 1.0f).wave (2, W::due, 0, 0.85f, 0, Route::none).filter (1, F::low24, 1100, 0.1f, 0.4f).env (1, 0.002f, 1.2f, 0.75f, 0.2f).env (2, 0, 0.06f, 0, 0.05f)
                .link (env2, pitch1, bend (10)).link (env2, pitch2, bend (10)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Wobble", { { rate1, 0.125f }, { pos1, 0.2f } }).macro (4, "Fade", { { sustain1, -0.75f } })
                .lfo (1, half, round).link (lfo1, cut1, octaves (0.8f)).mono (0.2f),
            Make ("Rock Bottom").loud (0.95f).wave (1, W::due, 0, 1.0f, 0, Route::none).wave (2, W::due, 0, 0.35f, 12, Route::none).env (1, 0.008f, 0.5f, 0.9f, 0.12f)
                .macro (1, "Tone", { { pos1, 0.4f } }).macro (2, "Octave up", { { level2, 0.6f } }).macro (3, "Fold", { { warp1, 0.5f } }).macro (4, "Soft start", { { attack1, 0.25f } }).warped (1, Warp::fm, 0).mono (0.05f),
            Make ("Basement Unit").loud (0.79f).wave (1, W::due, 1.0f, 0.9f).filter (1, F::low24, 510, 0.1f, 0.2f, 0.7f).sub (0, 0.8f, 0).env (1, 0.004f, 0.6f, 0.95f, 0.1f).env (2, 0, 0.25f, 0, 0.1f)
                .link (env2, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Dirt", { { drive1, 0.6f } }).macro (3, "Pluck", { { sustain1, -0.85f } }).macro (4, "Body", { { subLevel, 0.4f } }).mono (0.05f),
            Make ("Knuckle Sub").loud (0.93f).wave (1, W::fold, 0.05f, 0.95f).filter (1, F::low24, 1920, 0.05f, 0.25f, 0.3f).sub (0, 0.65f, 0).env (1, 0, 1.4f, 0.3f, 0.15f).env (2, 0, 0.3f, 0, 0.1f)
                .link (env2, pos1, 0.35f).link (hit, pos1, 0.1f).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Knuckle", { { pos1, 0.5f } }).macro (3, "Snap", { { decay2, -0.15f }, { res1, 0.4f } }).macro (4, "Length", { { decay1, 0.25f }, { sustain1, 0.4f } }).mono (0.05f),
        };
    }

    std::vector<SynthPatch> basses()
    {
        return {
            Make ("Moving Out").loud (0.86f).wave (1, W::due, 0.5f, 0.8f).wave (2, W::due, 1.0f, 0.6f).filter (1, F::low24, 830, 0.25f, 0.3f, 0.5f).sub (0, 0.45f, 0).env (1, 0.002f, 0.6f, 0.7f, 0.09f).env (2, 0, 0.28f, 0.1f, 0.1f)
                .spread (2, 1, 0, 0).link (env2, cut1, octaves (2.4f)).link (hit, cut1, octaves (0.8f)).macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Dirt", { { drive1, 0.55f } }).macro (3, "Squelch", { { res1, 0.5f } }).macro (4, "Pluck", { { sustain1, -0.7f }, { decay1, -0.12f } }).mono (0.045f),
            Make ("Acid Reflux").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 530, 0.72f, 0.45f, 0.3f).env (1, 0, 0.35f, 0.55f, 0.05f).env (2, 0, 0.22f, 0, 0.1f)
                .link (env2, cut1, octaves (3)).link (hit, cut1, octaves (1.6f)).macro (1, "Tone", { { cut1, octaves (3.2f) } }).macro (2, "Squelch", { { res1, 0.26f }, { drive1, 0.3f } }).macro (3, "Square", { { pos1, 0.5f } }).macro (4, "Decay", { { decay2, 0.2f } }).mono (0.06f),
            Make ("Repo Reese").loud (0.81f).wave (1, W::due, 0.5f, 0.8f).spread (1, 3, 17, 0.45f).wave (2, W::due, 0.5f, 0.7f).spread (2, 2, 9, 0.35f).filter (1, F::low24, 1360, 0.15f, 0.4f, 0.3f).sub (0, 0.5f, 0).env (1, 0.01f, 0.5f, 0.95f, 0.12f)
                .lfo (1, bars2, wander).link (lfo1, cut1, octaves (1.5f)).lfo (2, bar, round).link (lfo2, det2, 0.12f).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Churn", { { det1, 0.3f }, { det2, 0.3f } }).macro (4, "Body", { { subLevel, 0.3f } }).mono (0.06f),
            Make ("House Arrest").loud (1.00f).wave (1, W::due, 0, 1.0f).wave (2, W::due, 0.05f, 1.0f, 12).filter (1, F::low24, 2990, 0, 0.25f, 0.4f).env (1, 0, 0.4f, 0.4f, 0.07f).env (2, 0, 0.05f, 0, 0.05f)
                .warped (1, Warp::fm, 0.12f).link (env2, warp1, 0.4f).link (env2, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (2.5f) }, { warp1, 0.15f } }).macro (2, "Organ", { { level2, 0.35f }, { pos2, 0.2f } }).macro (3, "Knock", { { decay2, 0.15f } }).macro (4, "Length", { { decay1, 0.15f }, { sustain1, 0.5f } }).mono(),
            Make ("Garage Sale").loud (1.00f).wave (1, W::pulse, 0.35f, 0.75f).wave (2, W::due, 0.5f, 0.45f, 12).filter (1, F::low24, 1070, 0.3f, 0.25f, 0.6f).sub (0, 0.7f, 0).env (1, 0, 0.3f, 0.45f, 0.08f).env (2, 0, 0.14f, 0, 0.08f)
                .link (env2, cut1, octaves (2.8f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Dirt", { { drive1, 0.6f } }).macro (3, "Nasal", { { pos1, 0.55f } }).macro (4, "Length", { { decay1, 0.18f }, { sustain1, 0.5f } }).mono (0.03f),
            Make ("Slap Fine").loud (1.00f).wave (1, W::pulse, 0.62f, 1.0f).wave (2, W::due, 0.5f, 0.75f, 0, Route::second).filter (1, F::low24, 1070, 0.35f, 0.3f, 0.6f).filter (2, F::band, 3550, 0.35f, 0, 0.4f).sub (0, 0.5f, 0).env (1, 0, 0.7f, 0.2f, 0.06f).env (2, 0, 0.09f, 0, 0.05f)
                .link (env2, cut1, octaves (4)).link (hit, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Slap", { { decay2, 0.14f }, { res1, 0.3f } }).macro (3, "Dirt", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.4f } }).mono(),
            Make ("Down Payment").loud (1.00f).wave (1, W::due, 0, 1.0f).wave (2, W::due, 0, 0.7f, 12).warped (2, Warp::fm, 0.35f).sub (0, 0.75f, 0).warped (1, Warp::fm, 0.3f).filter (1, F::low, 3500, 0, 0.15f).env (1, 0, 0.65f, 0, 0.07f).env (2, 0, 0.06f, 0, 0.05f).env (3, 0, 0.13f, 0, 0.05f)
                .link (env2, pitch1, bend (12)).link (env2, pitch2, bend (12)).link (env2, subPitch, bend (12)).link (env3, warp1, 0.7f).link (env3, warp2, 0.5f).macro (1, "Tone", { { warp1, 0.35f } }).macro (2, "Dirt", { { drive1, 0.6f } }).macro (3, "Donk", { { decay3, 0.2f } }).macro (4, "Length", { { decay1, 0.2f } }).mono(),
            Make ("Tax Bracket").loud (1.00f).wave (1, W::due, 0, 0.9f).warped (1, Warp::fm, 0.25f).wave (2, W::bell, 0.4f, 0.45f, 12).filter (1, F::low24, 4110, 0.1f, 0.35f, 0.4f).sub (0, 0.6f, 0).env (1, 0, 0.8f, 0.5f, 0.08f).env (2, 0, 0.22f, 0.15f, 0.08f)
                .link (env2, warp1, 0.6f).link (env2, level2, 0.2f).link (hit, warp1, 0.2f).macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Metal", { { warp1, 0.4f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Pluck", { { sustain1, -0.5f }, { decay1, -0.1f } }).mono (0.03f),
            Make ("Picket Line").loud (0.98f).wave (1, W::due, 0.55f, 0.95f).warped (1, Warp::squeeze, 0.3f).filter (1, F::low24, 2290, 0.1f, 0.25f, 0.6f).noise (NoiseType::hiss, 0, 0.7f).sub (0, 0.6f, 0).env (1, 0, 1.1f, 0, 0.09f).env (2, 0, 0.25f, 0, 0.06f).env (3, 0, 0.02f, 0, 0.02f)
                .link (env2, cut1, octaves (2)).link (env2, warp1, 0.3f).link (env3, noiseLevel, 0.45f).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.6f } }).macro (3, "Pick", { { warp1, 0.45f } }).macro (4, "Mute", { { decay1, -0.22f } }).mono(),
            Make ("Night Shift").loud (1.00f).wave (1, W::due, 0.22f, 0.9f).wave (2, W::due, 0.5f, 0.4f).spread (2, 2, 8, 0.4f).filter (1, F::low24, 1220, 0.05f, 0.15f, 0.6f).sub (0, 0.45f, 0).env (1, 0.012f, 0.9f, 0.7f, 0.18f).env (2, 0.01f, 0.5f, 0.2f, 0.2f)
                .link (env2, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Warmth", { { drive1, 0.45f } }).macro (3, "Chorus", { { det2, 0.35f }, { level2, 0.25f } }).macro (4, "Pluck", { { sustain1, -0.7f }, { decay1, -0.1f } }).mono (0.07f),
            Make ("Bounced Check").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 700, 0.3f, 0.3f, 0.5f).sub (0, 0.8f, 0).env (1, 0, 0.26f, 0, 0.05f).env (2, 0, 0.1f, 0, 0.05f)
                .link (env2, cut1, octaves (4)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Squelch", { { res1, 0.45f } }).macro (3, "Dirt", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.2f }, { decay2, 0.12f } }).mono(),
            Make ("Rubber Cheque").loud (1.00f).wave (1, W::due, 0.3f, 0.9f).warped (1, Warp::bend, 0.15f).filter (1, F::low24, 1010, 0.55f, 0.2f, 0.7f).sub (0, 0.55f, 0).env (1, 0, 0.5f, 0.3f, 0.08f).env (2, 0.03f, 0.18f, 0, 0.08f)
                .link (env2, cut1, octaves (2.6f)).link (env2, warp1, 0.4f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Rubber", { { warp1, 0.6f } }).macro (3, "Squelch", { { res1, 0.35f } }).macro (4, "Length", { { decay1, 0.18f }, { sustain1, 0.5f } }).mono (0.05f),
        };
    }

    // Deep, jackin, French, tech and slap house
    std::vector<SynthPatch> houseBasses()
    {
        return {
            Make ("Sublet").loud (1.00f).wave (1, W::due, 0.12f, 0.9f).wave (2, W::due, 0.5f, 0.35f, 12).filter (1, F::low24, 420, 0.12f, 0.2f, 0.5f).sub (0, 0.6f, 0).env (1, 0.003f, 0.45f, 0.35f, 0.09f).env (2, 0, 0.16f, 0, 0.08f)
                .link (env2, cut1, octaves (2)).link (hit, cut1, octaves (0.8f)).macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Warmth", { { drive1, 0.5f } }).macro (3, "Pluck", { { decay2, 0.18f }, { res1, 0.3f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.45f } }).mono (0.04f),
            Make ("Organ Donor").loud (1.00f).wave (1, W::due, 0, 1.0f).warped (1, Warp::fm, 0.22f).wave (2, W::due, 0, 0.62f, 19).filter (1, F::low, 3200, 0, 0.2f, 0.3f).sub (0, 0.45f, 0).env (1, 0, 0.35f, 0.45f, 0.05f).env (2, 0, 0.035f, 0, 0.03f)
                .link (env2, warp1, 0.55f).link (env2, level2, 0.35f).macro (1, "Tone", { { cut1, octaves (2) }, { warp1, 0.2f } }).macro (2, "Drawbar", { { level2, 0.38f } }).macro (3, "Click", { { decay2, 0.14f } }).macro (4, "Length", { { decay1, 0.15f }, { sustain1, 0.5f } }).mono(),
            Make ("Rent Party").loud (1.00f).wave (1, W::due, 0.5f, 0.9f).wave (2, W::pulse, 0, 0.5f, -12).filter (1, F::low24, 520, 0.35f, 0.3f, 0.5f).env (1, 0, 0.3f, 0.25f, 0.06f).env (2, 0, 0.13f, 0, 0.06f)
                .link (env2, cut1, octaves (2.6f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Squelch", { { res1, 0.4f } }).macro (3, "Dirt", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.5f } }).mono (0.03f),
            Make ("Jack of No Trades").loud (1.00f).wave (1, W::pulse, 0.12f, 0.95f).wave (2, W::due, 0, 0.6f, 12).warped (2, Warp::fm, 0.3f).filter (1, F::low24, 900, 0.28f, 0.4f, 0.6f).sub (0, 0.7f, 0).env (1, 0, 0.24f, 0, 0.04f).env (2, 0, 0.07f, 0, 0.04f)
                .link (env2, cut1, octaves (2.8f)).link (env2, warp2, 0.4f).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Nasal", { { pos1, 0.6f } }).macro (4, "Length", { { decay1, 0.2f }, { decay2, 0.12f } }).mono(),
            Make ("Disco Debt").loud (1.00f).wave (1, W::due, 0.5f, 0.85f).wave (2, W::pulse, 0.3f, 0.5f, 12).filter (1, F::low24, 850, 0.22f, 0.25f, 0.6f).sub (0, 0.6f, 0).env (1, 0, 0.4f, 0.3f, 0.06f).env (2, 0, 0.11f, 0, 0.06f)
                .link (env2, cut1, octaves (3.2f)).link (hit, cut1, octaves (1.3f)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Octave", { { level2, 0.45f } }).macro (3, "Dirt", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.18f }, { sustain1, 0.5f } }).mono()
                .fx (E::chorus, { { 0, 0.4f }, { 1, 30 }, { 4, 25 } }),
            Make ("French Exit").loud (0.90f).wave (1, W::due, 0.5f, 0.85f).spread (1, 2, 9, 0.4f).wave (2, W::due, 0.5f, 0.5f, 12).filter (1, F::low24, 480, 0.42f, 0.35f, 0.3f).sub (0, 0.6f, 0).env (1, 0.002f, 0.5f, 0.75f, 0.08f)
                .lfo (1, bars2, round).link (lfo1, cut1, octaves (2.8f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Squelch", { { res1, 0.38f } }).macro (3, "Sweep", { { rate1, 0.375f } }).macro (4, "Dirt", { { drive1, 0.5f } }).mono (0.03f)
                .fx (E::phaser, { { 0, 0.2f }, { 1, 55 }, { 6, 30 } }),
            Make ("Slap House Payment").loud (0.90f).wave (1, W::due, 0, 1.0f).warped (1, Warp::fm, 0.28f).wave (2, W::pulse, 0.2f, 0.45f, 12).filter (1, F::low24, 1500, 0.2f, 0.4f, 0.4f).sub (0, 0.7f, 0).env (1, 0, 0.5f, 0.55f, 0.06f).env (2, 0, 0.1f, 0, 0.05f).env (3, 0, 0.045f, 0, 0.04f)
                .link (env2, warp1, 0.5f).link (env2, cut1, octaves (2)).link (env3, pitch2, bend (12)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Slap", { { decay2, 0.16f }, { warp1, 0.25f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Length", { { decay1, 0.15f }, { sustain1, 0.4f } }).mono (0.06f)
                .fx (E::saturator, { { 0, 6 }, { 1, 1 }, { 3, -3 } }),
            Make ("Tech Support").loud (1.00f).wave (1, W::due, 0.08f, 1.0f).warped (1, Warp::fm, 0.38f).filter (1, F::low24, 640, 0.32f, 0.5f, 0.4f).sub (0, 0.85f, 0).env (1, 0, 0.22f, 0, 0.04f).env (2, 0, 0.06f, 0, 0.04f)
                .link (env2, cut1, octaves (3)).link (env2, warp1, 0.35f).link (hit, warp1, 0.2f).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Rubber", { { warp1, 0.45f } }).macro (4, "Length", { { decay1, 0.22f }, { decay2, 0.12f } }).mono (0.02f),
            Make ("Deep Pockets").loud (0.84f).wave (1, W::due, 0.4f, 0.8f).spread (1, 2, 12, 0.4f).wave (2, W::due, 0.25f, 0.6f).filter (1, F::low24, 560, 0.08f, 0.25f, 0.5f).sub (0, 0.6f, 0).env (1, 0.006f, 0.8f, 0.8f, 0.14f).env (2, 0.004f, 0.35f, 0.2f, 0.12f)
                .lfo (1, bars2, wander).link (lfo1, cut1, octaves (0.7f)).link (env2, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (2.8f) } }).macro (2, "Warmth", { { drive1, 0.5f } }).macro (3, "Drift", { { det1, 0.4f }, { wide1, 0.4f } }).macro (4, "Pluck", { { sustain1, -0.8f }, { decay1, -0.15f } }).mono (0.06f),
        };
    }

    // Loud, distorted and never the same from one note to the next
    std::vector<SynthPatch> bassHouse()
    {
        return {
            Make ("Bad Credit").loud (1.00f).wave (1, W::due, 0, 1.0f).warped (1, Warp::fm, 0.45f).wave (2, W::pulse, 0.3f, 0.6f, 12).filter (1, F::low24, 1100, 0.35f, 0.6f, 0.2f).sub (0, 0.55f, 0).env (1, 0, 0.3f, 0.6f, 0.04f).env (2, 0, 0.12f, 0.1f, 0.05f)
                .link (env2, warp1, 0.5f).link (env2, cut1, octaves (2.2f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Growl", { { warp1, 0.5f } }).macro (3, "Dirt", { { drive1, 0.4f } }).macro (4, "Length", { { sustain1, -0.6f }, { decay1, -0.1f } }).mono (0.03f)
                .fx (E::distortion, { { 0, 2 }, { 1, 12 }, { 2, 15 }, { 3, 8000 }, { 4, -8 }, { 5, 55 } }).fx (E::ott, { { 0, 30 }, { 3, -2 } }),
            Make ("Loan Sharp").loud (1.00f).wave (1, W::metal, 0.25f, 0.8f).wave (2, W::due, 0, 0.8f).warped (2, Warp::fm, 0.55f).filter (1, F::low, 2600, 0.3f, 0.5f, 0.2f).sub (0, 0.75f, 0).env (1, 0, 0.26f, 0.35f, 0.04f).env (2, 0, 0.09f, 0, 0.04f)
                .link (env2, pos1, 0.5f).link (env2, warp2, 0.4f).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (-2) } }).macro (2, "Metal", { { pos1, 0.6f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.55f } }).mono (0.02f)
                .fx (E::saturator, { { 0, 9 }, { 1, 2 }, { 3, -3 } }).fx (E::ott, { { 0, 35 }, { 3, -3 } }),
            Make ("Warehouse Lien").loud (0.96f).wave (1, W::pulse, 0.05f, 0.95f).wave (2, W::due, 0.5f, 0.6f, 12).warped (2, Warp::crush, 0.45f).filter (1, F::low24, 900, 0.4f, 0.55f, 0.3f).sub (0, 0.5f, 0).env (1, 0, 0.3f, 0.5f, 0.04f).env (2, 0, 0.15f, 0.05f, 0.05f)
                .link (env2, cut1, octaves (3)).link (env2, warp2, 0.4f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Crush", { { warp2, 0.5f }, { level2, 0.3f } }).macro (3, "Dirt", { { drive1, 0.4f } }).macro (4, "Length", { { sustain1, -0.5f }, { decay1, -0.1f } }).mono (0.03f)
                .fx (E::bitcrusher, { { 0, 9 }, { 1, 14000 }, { 2, 35 } }).fx (E::clipper, { { 0, 3 }, { 1, -4 }, { 2, 40 } }),
            Make ("Tenant from Hell").loud (1.00f).wave (1, W::growl, 0.2f, 1.0f).warped (1, Warp::fm, 0.2f).wave (2, W::due, 0.5f, 0.55f).mouth (1, 0.2f, 0.25f, 0.45f, 0.75f).sub (0, 0.55f, 0).env (1, 0, 0.4f, 0.8f, 0.05f).env (2, 0.03f, 0.16f, 0.1f, 0.06f)
                .link (env2, cut1, 0.7f).link (env2, pos1, 0.5f).macro (1, "Mouth", { { cut1, 0.45f } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Rasp", { { warp1, 0.55f } }).macro (4, "Slower", { { decay2, 0.25f }, { env (1, attack), 0.14f } }).mono (0.03f)
                .fx (E::distortion, { { 0, 0 }, { 1, 14 }, { 2, 20 }, { 3, 9000 }, { 4, -7 }, { 5, 60 } }).fx (E::ott, { { 0, 35 }, { 3, -2 } }),
            Make ("Breaking and Entering").loud (1.00f).wave (1, W::due, 0.5f, 0.9f).warped (1, Warp::sync, 0.25f).wave (2, W::pulse, 0.15f, 0.6f).filter (1, F::low24, 1700, 0.35f, 0.5f, 0.2f).sub (0, 0.75f, 0).env (1, 0, 0.26f, 0.25f, 0.04f).env (2, 0, 0.1f, 0, 0.04f)
                .link (env2, warp1, 0.7f).link (env2, cut1, octaves (2)).link (hit, warp1, 0.15f).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Screech", { { warp1, 0.5f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.6f } }).mono (0.02f)
                .fx (E::distortion, { { 0, 0 }, { 1, 10 }, { 2, 10 }, { 3, 10000 }, { 4, -4 }, { 5, 50 } }),
            Make ("Subprime").loud (0.86f).wave (1, W::due, 0.5f, 0.85f).spread (1, 4, 16, 0.4f).wave (2, W::due, 0.9f, 0.5f, 12).filter (1, F::low24, 420, 0.35f, 0.55f, 0.2f).sub (0, 0.6f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, eighth, { { 0, 1 }, { 0.45f, 0.35f }, { 0.8f, 0 }, { 1, 0 } }).link (lfo1, cut1, octaves (3.6f)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Speed", { { rate1, 0.25f } }).macro (4, "Squelch", { { res1, 0.4f } }).mono (0.04f)
                .fx (E::saturator, { { 0, 8 }, { 1, 1 }, { 3, -4 } }).fx (E::ott, { { 0, 30 }, { 3, -2 } }),
            Make ("Door Kicker").loud (1.00f).wave (1, W::due, 0.1f, 1.0f).warped (1, Warp::fm, 0.3f).wave (2, W::pulse, 0.4f, 0.4f, 12).filter (1, F::low24, 1300, 0.25f, 0.55f, 0.3f).sub (0, 0.8f, 0).env (1, 0, 0.32f, 0.15f, 0.04f).env (2, 0, 0.05f, 0, 0.04f).env (3, 0, 0.12f, 0, 0.05f)
                .link (env2, pitch1, bend (19)).link (env2, pitch2, bend (19)).link (env3, warp1, 0.55f).link (env3, cut1, octaves (1.8f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Kick", { { decay2, 0.18f } }).macro (3, "Dirt", { { drive1, 0.4f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.55f } }).mono()
                .fx (E::clipper, { { 0, 4 }, { 1, -4 }, { 2, 30 } }),
            Make ("Night Court").loud (0.80f).wave (1, W::machine, 0.2f, 0.9f).wave (2, W::due, 0.5f, 0.6f).warped (2, Warp::squeeze, 0.3f).filter (1, F::low24, 700, 0.35f, 0.5f, 0.2f).sub (0, 0.55f, 0).env (1, 0.002f, 0.4f, 1, 0.04f)
                .lfo (1, half, steps ({ 1, 0.2f, 0.7f, 0, 0.9f, 0.4f, 0, 0.6f }), false).link (lfo1, cut1, octaves (3)).link (lfo1, pos1, 0.5f).link (lfo1, warp2, 0.3f).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Machine", { { pos1, 0.5f }, { warp2, 0.4f } }).macro (3, "Dirt", { { drive1, 0.4f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.02f)
                .fx (E::distortion, { { 0, 1 }, { 1, 8 }, { 2, 10 }, { 3, 7000 }, { 4, -7 }, { 5, 40 } }).fx (E::ott, { { 0, 25 }, { 3, -1 } }),
            Make ("Dirty Money").loud (0.90f).wave (1, W::due, 0.5f, 0.9f).spread (1, 2, 7, 0.3f).wave (2, W::riddim, 0.3f, 0.6f, 0, Route::second).filter (1, F::low, 3200, 0.2f, 0.55f, 0.2f).filter (2, F::combPlus, 200, 0.35f, 0.1f, 1.0f, 0.7f).sub (0, 0.6f, 0).env (1, 0, 0.35f, 0.7f, 0.04f).env (2, 0, 0.14f, 0, 0.05f).tuned (2)
                .link (env2, pos2, 0.6f).link (env2, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (-2.2f) } }).macro (2, "Scrape", { { pos2, 0.6f }, { level2, 0.3f } }).macro (3, "Dirt", { { drive1, 0.4f } }).macro (4, "Length", { { sustain1, -0.65f }, { decay1, -0.1f } }).mono (0.03f)
                .fx (E::saturator, { { 0, 8 }, { 1, 2 }, { 3, -5 } }).fx (E::ott, { { 0, 30 }, { 3, -2 } }),
        };
    }

    // Hollow, springy basses that jump, and a few that sit higher up
    std::vector<SynthPatch> futureBasses()
    {
        return {
            Make ("Future Rent").loud (1.00f).wave (1, W::pulse, 0.05f, 0.9f).wave (2, W::due, 0, 0.7f, 12).warped (2, Warp::fm, 0.45f).filter (1, F::low24, 1200, 0.45f, 0.3f, 0.6f).sub (0, 0.65f, 0).env (1, 0, 0.24f, 0.2f, 0.05f).env (2, 0, 0.09f, 0, 0.05f)
                .link (env2, cut1, octaves (2.6f)).link (env2, warp2, 0.4f).link (hit, cut1, octaves (0.8f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Metal", { { warp2, 0.45f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.55f } }).mono (0.03f)
                .fx (E::reverb, { { 0, 0.5f }, { 1, 30 }, { 3, 400 }, { 6, 10 } }),
            Make ("Lizard Tax").loud (1.00f).wave (1, W::due, 0, 1.0f).warped (1, Warp::fm, 0.5f).wave (2, W::due, 0, 0.6f, 19).warped (2, Warp::fm, 0.25f).filter (1, F::low24, 1900, 0.35f, 0.35f, 0.5f).sub (0, 0.75f, 0).env (1, 0, 0.28f, 0.2f, 0.05f).env (2, 0, 0.07f, 0, 0.04f)
                .link (env2, warp1, 0.45f).link (env2, cut1, octaves (2)).link (hit, warp1, 0.15f).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Bite", { { warp1, 0.4f }, { decay2, 0.1f } }).macro (3, "Fifth", { { level2, 0.38f } }).macro (4, "Length", { { decay1, 0.22f }, { sustain1, 0.55f } }).mono (0.02f)
                .fx (E::saturator, { { 0, 6 }, { 1, 1 }, { 3, -3 } }),
            Make ("Bounce House").loud (1.00f).wave (1, W::due, 0.5f, 0.85f, 12).spread (1, 4, 14, 0.7f).wave (2, W::due, 0, 0.85f).warped (2, Warp::fm, 0.35f).filter (1, F::low24, 1500, 0.2f, 0.3f, 0.5f).sub (0, 0.9f, 0).env (1, 0, 0.36f, 0, 0.06f).env (2, 0, 0.12f, 0, 0.06f).env (3, 0, 0.04f, 0, 0.03f)
                .link (env2, cut1, octaves (2.8f)).link (env3, pitch2, bend (12)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Bounce", { { decay2, 0.16f }, { warp2, 0.4f } }).macro (3, "Wide", { { det1, 0.35f }, { level1, 0.2f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.15f } }).mono()
                .fx (E::ott, { { 0, 25 }, { 3, 2 } }),
            Make ("Trampoline Fee").loud (1.00f).wave (1, W::pulse, 0.1f, 0.9f).wave (2, W::due, 0.1f, 0.7f).filter (1, F::low24, 1000, 0.35f, 0.3f, 0.6f).sub (0, 0.6f, 0).env (1, 0, 0.28f, 0.15f, 0.06f).env (2, 0, 0.1f, 0, 0.05f).env (3, 0, 0.09f, 0, 0.05f)
                .link (env3, pitch1, bend (-12)).link (env3, pitch2, bend (-12)).link (env2, cut1, octaves (2.4f)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Spring", { { decay3, 0.16f } }).macro (3, "Dirt", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.55f } }).mono(),
            Make ("Hollow Promise").loud (1.00f).wave (1, W::due, 1.0f, 0.95f).wave (2, W::pulse, 0.02f, 0.5f, 19, Route::second).filter (1, F::low24, 1400, 0.3f, 0.2f, 0.6f).filter (2, F::notch, 700, 0.3f, 0, 0.5f).sub (0, 0.6f, 0).env (1, 0, 0.3f, 0.35f, 0.06f).env (2, 0, 0.11f, 0, 0.06f)
                .link (env2, cut1, octaves (2)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Hollow", { { level2, 0.42f } }).macro (3, "Dirt", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.18f }, { sustain1, 0.5f } }).mono (0.04f),
            Make ("Elastic Budget").loud (1.00f).wave (1, W::due, 0.3f, 0.95f).warped (1, Warp::bend, 0.35f).wave (2, W::due, 0, 0.5f, 12).filter (1, F::low24, 760, 0.52f, 0.3f, 0.7f).sub (0, 0.6f, 0).env (1, 0, 0.3f, 0.25f, 0.06f).env (2, 0.012f, 0.12f, 0, 0.06f)
                .link (env2, cut1, octaves (2.8f)).link (env2, warp1, 0.45f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Stretch", { { warp1, 0.5f }, { decay2, 0.12f } }).macro (3, "Squelch", { { res1, 0.3f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.5f } }).mono (0.05f),
            Make ("Spring Loaded").loud (1.00f).wave (1, W::due, 0, 1.0f, 12).warped (1, Warp::fm, 0.4f).wave (2, W::due, 0, 0.8f).filter (1, F::low, 5200, 0.1f, 0.25f, 0.3f).sub (0, 0.75f, 0).env (1, 0, 0.28f, 0, 0.05f).env (2, 0, 0.03f, 0, 0.03f).env (3, 0, 0.08f, 0, 0.04f)
                .link (env2, pitch1, bend (24)).link (env3, warp1, 0.55f).link (hit, warp1, 0.15f).macro (1, "Tone", { { warp1, 0.4f } }).macro (2, "Donk", { { decay2, 0.16f }, { decay3, 0.12f } }).macro (3, "Dirt", { { drive1, 0.6f } }).macro (4, "Length", { { decay1, 0.22f } }).mono(),
            Make ("Big Room Rate").loud (0.92f).wave (1, W::due, 0.5f, 0.85f).spread (1, 5, 13, 0.6f).wave (2, W::pulse, 0, 0.55f, 12).filter (1, F::low24, 2400, 0.15f, 0.45f, 0.4f).sub (0, 0.65f, 0).env (1, 0, 0.3f, 0.65f, 0.07f).env (2, 0, 0.14f, 0, 0.06f)
                .link (env2, cut1, octaves (1.8f)).macro (1, "Tone", { { cut1, octaves (-2.4f) } }).macro (2, "Wide", { { det1, 0.35f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Pluck", { { sustain1, -0.65f }, { decay1, -0.1f } }).mono (0.04f)
                .fx (E::ott, { { 0, 30 }, { 3, -2 } }).fx (E::reverb, { { 0, 0.8f }, { 1, 40 }, { 3, 500 }, { 6, 12 } }),
            Make ("Rubber Stamp").loud (1.00f).wave (1, W::fold, 0.3f, 0.95f).wave (2, W::pulse, 0.1f, 0.5f, 12).filter (1, F::low24, 1100, 0.3f, 0.35f, 0.6f).sub (0, 0.85f, 0).env (1, 0, 0.26f, 0, 0.04f).env (2, 0, 0.08f, 0, 0.04f)
                .link (env2, pos1, 0.5f).link (env2, cut1, octaves (2.6f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Fold", { { pos1, 0.55f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Length", { { decay1, 0.24f }, { decay2, 0.1f } }).mono(),
        };
    }

    // One saw or square, a filter that sings, and a slide between notes
    std::vector<SynthPatch> acid()
    {
        return {
            Make ("Acid Test").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 420, 0.78f, 0.35f, 0.2f).env (1, 0, 0.6f, 0.5f, 0.03f).env (2, 0, 0.2f, 0, 0.08f)
                .link (env2, cut1, octaves (3)).link (hit, cut1, octaves (1.8f)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Squelch", { { res1, 0.2f }, { drive1, 0.3f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Decay", { { decay2, 0.25f } }).mono (0.06f),
            Make ("Acid Rain").loud (0.92f).wave (1, W::due, 1.0f, 1.0f).filter (1, F::low24, 380, 0.75f, 0.3f, 0.2f).env (1, 0, 0.6f, 0.5f, 0.03f).env (2, 0, 0.26f, 0, 0.08f)
                .link (env2, cut1, octaves (2.8f)).link (hit, cut1, octaves (1.6f)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Squelch", { { res1, 0.23f } }).macro (3, "Dirt", { { drive1, 0.6f } }).macro (4, "Decay", { { decay2, 0.25f } }).mono (0.07f)
                .fx (E::delay, { { 0, 5 }, { 1, 35 }, { 2, 400 }, { 3, 4500 }, { 4, 18 } }),
            Make ("Battery Acid").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 500, 0.72f, 0.6f, 0.2f).env (1, 0, 0.5f, 0.6f, 0.03f).env (2, 0, 0.18f, 0, 0.07f)
                .link (env2, cut1, octaves (3)).link (hit, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (2.6f) } }).macro (2, "Squelch", { { res1, 0.26f } }).macro (3, "Square", { { pos1, 0.5f } }).macro (4, "Decay", { { decay2, 0.25f } }).mono (0.05f)
                .fx (E::distortion, { { 0, 0 }, { 1, 18 }, { 2, 20 }, { 3, 7000 }, { 4, -9 }, { 5, 80 } }),
            Make ("Silver Box").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 330, 0.62f, 0.12f, 0.3f).sub (0, 0.35f, 0).env (1, 0, 0.35f, 0.3f, 0.03f).env (2, 0, 0.14f, 0, 0.06f)
                .link (env2, cut1, octaves (2.4f)).link (hit, cut1, octaves (2.4f)).link (hit, res1, 0.15f).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Squelch", { { res1, 0.3f } }).macro (3, "Square", { { pos1, 0.5f } }).macro (4, "Decay", { { decay2, 0.25f }, { decay1, 0.15f } }).mono (0.06f),
            Make ("Corrosion").loud (0.90f).wave (1, W::due, 0.6f, 1.0f).filter (1, F::low24, 650, 0.85f, 0.55f, 0.2f).env (1, 0, 0.5f, 0.7f, 0.03f).env (2, 0, 0.24f, 0.05f, 0.08f)
                .link (env2, cut1, octaves (3.2f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Scream", { { drive1, 0.45f }, { res1, 0.13f } }).macro (3, "Square", { { pos1, 0.4f } }).macro (4, "Decay", { { decay2, 0.25f } }).mono (0.06f)
                .fx (E::distortion, { { 0, 1 }, { 1, 14 }, { 2, 10 }, { 3, 8000 }, { 4, -9 }, { 5, 60 } }).fx (E::phaser, { { 0, 0.15f }, { 1, 50 }, { 6, 30 } }),
            Make ("Acid Wash").loud (1.00f).wave (1, W::due, 0.5f, 0.85f).spread (1, 3, 9, 0.7f).wave (2, W::due, 1.0f, 0.5f, -12).filter (1, F::low24, 520, 0.6f, 0.3f, 0.3f).env (1, 0, 0.5f, 0.45f, 0.08f).env (2, 0, 0.22f, 0, 0.1f)
                .link (env2, cut1, octaves (3)).link (hit, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (2.6f) } }).macro (2, "Squelch", { { res1, 0.32f } }).macro (3, "Wide", { { det1, 0.4f }, { wide1, 0.3f } }).macro (4, "Decay", { { decay2, 0.25f } }).mono (0.06f)
                .fx (E::saturator, { { 0, 7 }, { 1, 1 }, { 3, 0 } }).fx (E::chorus, { { 0, 0.5f }, { 1, 40 }, { 4, 25 } }).fx (E::pingPong, { { 0, 5 }, { 1, 40 }, { 3, 500 }, { 4, 4500 }, { 5, 14 } }),
            Make ("Warehouse Trip").loud (0.94f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 260, 0.76f, 0.4f, 0.2f).env (1, 0, 0.5f, 0.6f, 0.03f).env (2, 0, 0.15f, 0, 0.06f)
                .lfo (1, bars4, round).link (lfo1, cut1, octaves (3)).lfo (2, bars2, wander).link (lfo2, decay2, 0.2f).link (env2, cut1, octaves (2)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Squelch", { { res1, 0.22f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Sweep", { { rate1, 0.375f } }).mono (0.06f),
            Make ("Stomach Acid").loud (0.90f).wave (1, W::due, 0.7f, 0.95f).filter (1, F::low24, 240, 0.68f, 0.45f, 0.2f).sub (0, 0.6f, 0).env (1, 0, 0.5f, 0.45f, 0.05f).env (2, 0, 0.3f, 0, 0.1f)
                .link (env2, cut1, octaves (2.6f)).link (hit, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Squelch", { { res1, 0.27f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Decay", { { decay2, 0.25f } }).mono (0.08f),
            // Hold one note and it plays a line by itself
            Make ("Litmus Test").loud (0.84f).wave (1, W::due, 0.5f, 1.0f).filter (1, F::low24, 400, 0.76f, 0.4f, 0.2f).env (1, 0, 0.5f, 1, 0.04f)
                .lfo (1, bar, tune ({ 0, 0, 12, 0, 3, 0, 0, 10, 0, 12, 0, 7, 0, 3, -2, 0 }), false, true).link (lfo1, pitch1, bend (12)).lfo (2, sixteenth, falling, true, true).link (lfo2, cut1, octaves (2.4f)).lfo (3, bars2, round).link (lfo3, cut1, octaves (1.4f))
                .macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Squelch", { { res1, 0.22f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Square", { { pos1, 0.5f } }).mono(),
        };
    }

    // Stabs, chords and leads for the same kinds of songs
    std::vector<SynthPatch> club()
    {
        return {
            Make ("Rave Receipt").loud (1.00f).wave (1, W::due, 0.5f, 0.95f).spread (1, 4, 16, 0.8f).wave (2, W::pulse, 0.25f, 0.5f, 12).filter (1, F::low24, 2600, 0.25f, 0.35f, 0.3f).env (1, 0, 0.3f, 0.1f, 0.12f).env (2, 0, 0.12f, 0, 0.08f)
                .link (env2, cut1, octaves (2)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (-2.4f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Detune", { { det1, 0.35f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.5f } })
                .fx (E::saturator, { { 0, 7 }, { 1, 1 }, { 3, 0 } }).fx (E::reverb, { { 0, 1.4f }, { 1, 55 }, { 3, 300 }, { 6, 20 } }),
            Make ("Hoover Damages").loud (1.00f).wave (1, W::pulse, 0.45f, 0.8f).spread (1, 5, 28, 0.8f).wave (2, W::due, 0.5f, 0.7f, -12).spread (2, 3, 18, 0.6f).filter (1, F::low, 4200, 0.15f, 0.35f, 0.2f).env (1, 0.01f, 0.5f, 0.9f, 0.18f).env (2, 0.02f, 0.18f, 0, 0.1f)
                .lfo (1, eighth, round).link (lfo1, pos1, 0.4f).link (env2, pitch1, bend (7)).link (env2, pitch2, bend (7)).macro (1, "Tone", { { cut1, octaves (-2.2f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Swoop", { { decay2, 0.22f } }).macro (4, "Swarm", { { det1, 0.35f }, { det2, 0.35f } }).mono (0.09f)
                .fx (E::chorus, { { 0, 0.8f }, { 1, 50 }, { 4, 40 } }).fx (E::reverb, { { 0, 1.5f }, { 1, 50 }, { 3, 300 }, { 6, 12 } }),
            Make ("Bounce Back").loud (1.00f).wave (1, W::due, 0.5f, 0.8f).spread (1, 6, 15, 0.8f).wave (2, W::pulse, 0.05f, 0.55f).filter (1, F::low24, 5200, 0.1f, 0.25f, 0.3f).env (1, 0, 0.25f, 0.45f, 0.08f).env (2, 0, 0.045f, 0, 0.04f).env (3, 0, 0.12f, 0, 0.06f)
                .link (env2, pitch1, bend (-5)).link (env2, pitch2, bend (-5)).link (env3, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (-2.6f) } }).macro (2, "Jump", { { decay2, 0.16f } }).macro (3, "Wide", { { det1, 0.35f } }).macro (4, "Pluck", { { sustain1, -0.45f }, { release1, 0.12f } }).mono (0.05f)
                .fx (E::ott, { { 0, 25 }, { 3, 3 } }).fx (E::pingPong, { { 0, 3 }, { 1, 25 }, { 3, 500 }, { 5, 12 } }).fx (E::reverb, { { 0, 1.2f }, { 1, 50 }, { 3, 400 }, { 6, 15 } }),
            Make ("Future Dividends").loud (0.95f).wave (1, W::due, 0.5f, 0.8f).spread (1, 6, 18, 0.9f).wave (2, W::due, 0.5f, 0.5f, 12).spread (2, 4, 14, 0.8f).filter (1, F::low24, 1300, 0.12f, 0.2f, 0.3f).env (1, 0, 0.35f, 0.3f, 0.15f).env (2, 0, 0.18f, 0.1f, 0.1f)
                .link (env2, cut1, octaves (3)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Detune", { { det1, 0.3f }, { det2, 0.3f } }).macro (3, "Shine", { { level2, 0.4f } }).macro (4, "Length", { { decay1, 0.2f }, { sustain1, 0.55f } })
                .fx (E::ott, { { 0, 25 }, { 3, 2 } }).fx (E::reverb, { { 0, 1.6f }, { 1, 60 }, { 3, 350 }, { 6, 18 } }),
            Make ("Festival Pass").loud (0.72f).wave (1, W::due, 0.5f, 0.85f).spread (1, 8, 20, 0.9f).wave (2, W::due, 0.5f, 0.6f, 12).spread (2, 5, 16, 0.9f).filter (1, F::low, 9000, 0, 0.2f).env (1, 0.002f, 0.4f, 0.85f, 0.2f).env (2, 0, 0.03f, 0, 0.03f)
                .link (env2, pitch1, bend (7)).macro (1, "Tone", { { cut1, octaves (-3) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Swarm", { { det1, 0.35f }, { det2, 0.35f } }).macro (4, "Pluck", { { sustain1, -0.8f }, { decay1, -0.1f } })
                .fx (E::saturator, { { 0, 5 }, { 1, 0 }, { 3, 0 } }).fx (E::reverb, { { 0, 2.2f }, { 1, 65 }, { 3, 350 }, { 6, 20 } }),
            Make ("Uplifting Interest").loud (0.80f).wave (1, W::due, 0.5f, 0.8f).spread (1, 7, 17, 0.9f).wave (2, W::due, 0.9f, 0.4f, 12).filter (1, F::low24, 3400, 0.12f, 0.15f, 0.4f).env (1, 0.004f, 0.6f, 0.75f, 0.35f).env (2, 0, 0.3f, 0.2f, 0.25f)
                .lfo (1, bars4, round).link (lfo1, cut1, octaves (1)).link (env2, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (-2.6f) } }).macro (2, "Detune", { { det1, 0.35f } }).macro (3, "Shine", { { level2, 0.4f } }).macro (4, "Pluck", { { sustain1, -0.75f }, { decay1, -0.15f } })
                .fx (E::saturator, { { 0, 5 }, { 1, 0 }, { 3, 0 } }).fx (E::pingPong, { { 0, 5 }, { 1, 40 }, { 3, 400 }, { 5, 18 } }).fx (E::reverb, { { 0, 3 }, { 1, 75 }, { 3, 300 }, { 6, 22 } }),
            Make ("Deep Chord Deposit").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).spread (1, 2, 9, 0.6f).wave (2, W::due, 0.9f, 0.9f).filter (1, F::band, 900, 0.3f, 0.5f, 0.2f, 0.85f).env (1, 0.002f, 0.42f, 0, 0.2f).env (2, 0, 0.2f, 0, 0.12f)
                .lfo (1, bars4, wander).link (lfo1, cut1, octaves (1)).link (env2, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Squelch", { { res1, 0.4f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.2f } })
                .fx (E::saturator, { { 0, 12 }, { 1, 1 }, { 3, 2 } }).fx (E::pingPong, { { 0, 5 }, { 1, 60 }, { 3, 300 }, { 4, 3000 }, { 5, 26 } }).fx (E::reverb, { { 0, 3 }, { 1, 70 }, { 4, 4000 }, { 6, 20 } }),
            Make ("Techno Invoice").loud (1.00f).wave (1, W::due, 0, 0.95f).warped (1, Warp::fm, 0.6f).wave (2, W::metal, 0.3f, 0.45f).filter (1, F::low24, 1800, 0.35f, 0.45f, 0.3f).env (1, 0, 0.2f, 0, 0.1f).env (2, 0, 0.09f, 0, 0.06f)
                .link (env2, cut1, octaves (2)).link (env2, warp1, 0.3f).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Metal", { { pos2, 0.5f }, { level2, 0.4f } }).macro (3, "Dirt", { { drive1, 0.45f } }).macro (4, "Length", { { decay1, 0.24f }, { release1, 0.15f } })
                .fx (E::saturator, { { 0, 10 }, { 1, 2 }, { 3, -1 } }).fx (E::delay, { { 0, 5 }, { 1, 35 }, { 2, 400 }, { 4, 15 } }),
            Make ("Eurodebt").loud (1.00f).wave (1, W::due, 0.5f, 0.85f).spread (1, 3, 11, 0.5f).wave (2, W::pulse, 0.2f, 0.6f, -12).filter (1, F::low24, 4200, 0.2f, 0.3f, 0.4f).env (1, 0, 0.3f, 0.5f, 0.09f).env (2, 0, 0.1f, 0, 0.06f)
                .lfo (1, sixteenth, vibrato, true, true, 0.3f).link (lfo1, pitch1, bend (0.12f)).link (env2, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (-2.4f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Body", { { level2, 0.38f }, { pos2, 0.4f } }).macro (4, "Pluck", { { sustain1, -0.5f } }).mono (0.03f)
                .fx (E::pingPong, { { 0, 5 }, { 1, 30 }, { 3, 400 }, { 5, 15 } }).fx (E::reverb, { { 0, 1.4f }, { 1, 50 }, { 3, 300 }, { 6, 15 } }),
            Make ("Donk Tax").loud (1.00f).wave (1, W::due, 0, 1.0f).warped (1, Warp::fm, 0.5f).wave (2, W::due, 0, 0.85f, 12).warped (2, Warp::fm, 0.3f).filter (1, F::low, 6500, 0.05f, 0.3f, 0.3f).env (1, 0, 0.32f, 0, 0.06f).env (2, 0, 0.025f, 0, 0.02f).env (3, 0, 0.07f, 0, 0.04f)
                .link (env2, pitch1, bend (24)).link (env2, pitch2, bend (12)).link (env3, warp1, 0.45f).link (hit, warp1, 0.15f).macro (1, "Tone", { { cut1, octaves (-2.8f) } }).macro (2, "Donk", { { decay2, 0.16f } }).macro (3, "Pipe", { { warp1, 0.45f }, { decay3, 0.15f } }).macro (4, "Length", { { decay1, 0.24f }, { release1, 0.15f } }).mono()
                .fx (E::saturator, { { 0, 8 }, { 1, 0 }, { 3, 1 } }).fx (E::reverb, { { 0, 0.7f }, { 1, 35 }, { 3, 400 }, { 6, 12 } }),
        };
    }

    std::vector<SynthPatch> growls()
    {
        const auto talk = Points { { 0, 0.1f }, { 0.3f, 0.9f }, { 0.6f, 0.45f }, { 1, 0.1f } };
        return {
            Make ("Wobble Tax").loud (0.88f).wave (1, W::due, 0.5f, 0.8f).spread (1, 3, 10, 0.3f).wave (2, W::due, 1.0f, 0.65f, 0).filter (1, F::low24, 250, 0.4f, 0.55f, 0.2f).sub (0, 0.5f, 0).env (1, 0.003f, 0.5f, 1, 0.08f)
                .lfo (1, eighth, round).link (lfo1, cut1, octaves (4.6f)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Speed", { { rate1, 0.375f } }).macro (4, "Squelch", { { res1, 0.4f } }).mono (0.05f),
            Make ("Riddim Rent").loud (0.85f).wave (1, W::pulse, 0.35f, 0.95f, 12).warped (1, Warp::fm, 0.35f).wave (2, W::junk, 0.3f, 0.75f).filter (1, F::low24, 330, 0.5f, 0.6f).sub (0, 0.48f, 0).env (1, 0.002f, 0.5f, 1, 0.05f)
                .lfo (1, triplet, { { 0, 1 }, { 0.35f, 0.55f }, { 0.7f, 0 }, { 1, 0 } }).link (lfo1, cut1, octaves (4)).link (lfo1, warp1, 0.35f).macro (1, "Tone", { { cut1, octaves (1.6f) } }).macro (2, "Dirt", { { drive1, 0.35f } }).macro (3, "Metal", { { warp1, 0.4f }, { pos2, 0.5f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.03f),
            Make ("Eviction Growl").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).spread (1, 2, 8, 0.25f).warped (1, Warp::fm, 0.3f).mouth (1, 0.1f, 0.05f, 0.35f, 0.75f).sub (0, 0.45f, 0).env (1, 0.004f, 0.5f, 1, 0.07f)
                .lfo (1, quarter, talk).link (lfo1, cut1, 0.75f).link (lfo1, warp1, 0.4f).macro (1, "Mouth", { { cut1, 0.35f } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Speed", { { rate1, 0.375f } }).macro (4, "Rasp", { { warp1, 0.5f } }).mono (0.04f),
            Make ("Yoi Owe You").loud (1.00f).wave (1, W::vowel, 0.2f, 1.0f).warped (1, Warp::fm, 0.15f).wave (2, W::due, 0.5f, 0.8f).mouth (1, 0.05f, 0.25f, 0.35f, 0.78f).sub (0, 0.45f, 0).env (1, 0.004f, 0.5f, 1, 0.06f).env (2, 0.13f, 0.25f, 0.1f, 0.1f)
                .link (env2, cut1, 0.9f).link (env2, pos1, 0.6f).macro (1, "Mouth", { { cut1, 0.4f } }).macro (2, "Dirt", { { drive1, 0.35f } }).macro (3, "Rasp", { { warp1, 0.6f } }).macro (4, "Slower", { { decay2, 0.25f }, { env (1, attack), 0.15f } }).mono (0.04f),
            Make ("Repossessed").loud (1.00f).wave (1, W::due, 0, 0.9f).warped (1, Warp::fm, 0.4f).wave (2, W::due, 0, 0.7f, 12).warped (2, Warp::fm, 0.3f).filter (1, F::low, 2400, 0.35f, 0.65f).sub (0, 0.4f, 0).env (1, 0.003f, 0.5f, 1, 0.06f)
                .lfo (1, quarter, { { 0, 1 }, { 0.25f, 0.25f }, { 0.5f, 0.8f }, { 0.75f, 0.1f }, { 1, 1 } }).lfo (2, bar, wander).link (lfo1, warp1, 0.6f).link (lfo2, warp2, 0.5f).link (lfo1, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) }, { pos1, 0.35f } }).macro (2, "Dirt", { { drive1, 0.3f } }).macro (3, "Metal", { { warp2, 0.5f }, { level2, 0.25f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.04f),
            Make ("Chainsaw Lease").loud (0.89f).wave (1, W::due, 0.5f, 0.85f).warped (1, Warp::sync, 0.2f).spread (1, 3, 12, 0.5f).wave (2, W::pulse, 0.5f, 0.45f).filter (1, F::low, 4200, 0.2f, 0.5f).sub (0, 0.42f, 0).env (1, 0.002f, 0.4f, 1, 0.06f)
                .lfo (1, eighth, falling).link (lfo1, warp1, 0.55f).link (lfo1, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Teeth", { { warp1, 0.4f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.05f),
            Make ("Collection Call").loud (1.00f).wave (1, W::junk, 0.2f, 1.0f).warped (1, Warp::squeeze, 0.2f).wave (2, W::pulse, 0.3f, 0.8f).warped (2, Warp::fm, 0.4f).filter (1, F::band, 700, 0.3f, 0.5f, 0, 0.8f).sub (0, 0.45f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, eighth, { { 0, 0.9f }, { 0.4f, 0.2f }, { 0.55f, 1 }, { 1, 0 } }).link (lfo1, cut1, octaves (2.2f)).link (lfo1, warp1, 0.6f).link (lfo1, pos1, 0.4f).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.28f } }).macro (3, "Tear", { { warp1, 0.4f }, { warp2, 0.4f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.03f),
            Make ("Broke Robot").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).warped (1, Warp::crush, 0.55f).wave (2, W::vowel, 0.5f, 0.75f).mouth (1, 0.3f, 0.2f, 0.3f, 0.7f).sub (0, 0.42f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, bar, steps ({ 0.1f, 0.9f, 0.4f, 0.7f, 0.0f, 1.0f, 0.55f, 0.25f }), false).link (lfo1, cut1, 0.65f).link (lfo1, warp1, 0.3f).macro (1, "Mouth", { { cut1, 0.35f } }).macro (2, "Bits", { { warp1, 0.4f } }).macro (3, "Speed", { { rate1, 0.25f } }).macro (4, "Dirt", { { drive1, 0.45f } }).mono(),
            Make ("Slumlord").loud (0.90f).wave (1, W::due, 0.5f, 0.8f).spread (1, 2, 10, 0.3f).wave (2, W::junk, 0.6f, 0.45f, 0, Route::second).filter (1, F::comb, 260, 0.75f, 0.5f, 0, 0.75f).filter (2, F::low, 2500, 0.3f, 0.3f).sub (0, 0.42f, 0).env (1, 0.003f, 0.4f, 1, 0.08f)
                .lfo (1, half, round).lfo (2, bar, wander).link (lfo1, cut1, octaves (1.8f)).link (lfo2, pos2, 0.4f).macro (1, "Tone", { { pos1, 0.4f }, { cut1, octaves (1.5f) } }).macro (2, "Pipe", { { res1, 0.25f }, { mix1, 0.25f } }).macro (3, "Speed", { { rate1, 0.375f } }).macro (4, "Dirt", { { drive1, 0.45f } }).mono (0.06f),
            Make ("Hostile Takeover").loud (1.00f).wave (1, W::due, 0.5f, 1.0f, 12).warped (1, Warp::sync, 0.4f).wave (2, W::due, 1.0f, 0.8f, 12).warped (2, Warp::fm, 0.3f).filter (1, F::band, 2390, 0.3f, 0.35f, 0.3f, 0.8f).sub (0, 0.4f, 0).env (1, 0.002f, 0.4f, 1, 0.06f).env (2, 0, 0.35f, 0.2f, 0.1f)
                .link (env2, warp1, 0.55f).lfo (1, sixteenth, round).link (lfo1, cut1, octaves (1.2f)).link (env2, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (1.6f) } }).macro (2, "Scream", { { warp1, 0.5f }, { res1, 0.25f } }).macro (3, "Speed", { { rate1, 0.125f } }).macro (4, "Dirt", { { drive1, 0.35f } }).mono (0.08f),
            Make ("Final Demand").loud (0.89f).wave (1, W::due, 0.5f, 0.85f).spread (1, 3, 12, 0.35f).warped (1, Warp::fm, 0.2f).wave (2, W::due, 1.0f, 0.55f).filter (1, F::low24, 360, 0.35f, 0.55f).sub (0, 0.45f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, bar, steps ({ 1, 1, 0.1f, 1, 0.1f, 0.6f, 1, 0.1f, 1, 0.1f, 1, 1, 0.1f, 0.6f, 1, 0.1f }), false).link (lfo1, cut1, octaves (3.6f)).link (lfo1, warp1, 0.35f).macro (1, "Tone", { { cut1, octaves (1.6f) } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Rasp", { { warp1, 0.5f } }).macro (4, "Double time", { { rate1, 0.125f } }).mono (0.03f),
        };
    }

    std::vector<SynthPatch> leads()
    {
        return {
            Make ("Class Action").loud (0.70f).wave (1, W::due, 0.5f, 0.85f).spread (1, 9, 22, 0.9f).wave (2, W::due, 0.5f, 0.55f, 12).spread (2, 7, 16, 1.0f).filter (1, F::low, 9000, 0, 0, 0.3f).sub (0, 0.3f, 0).env (1, 0.004f, 0.6f, 0.85f, 0.3f)
                .macro (1, "Tone", { { cut1, octaves (-4) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Spread", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Soft start", { { attack1, 0.3f } }).lfo (1, triplet, vibrato, true, true, 0.6f).link (lfo1, pitch1, bend (0.12f)).link (lfo1, pitch2, bend (0.12f)),
            Make ("Whistleblower").loud (0.90f).wave (1, W::due, 0, 0.95f, 12).noise (NoiseType::hiss, 0.1f, 0.75f).filter (1, F::low, 6000, 0, 0, 0.5f).env (1, 0.03f, 0.4f, 0.9f, 0.18f).lfo (1, triplet, vibrato, true, true, 0.8f).link (lfo1, pitch1, bend (0.3f))
                .macro (1, "Tone", { { pos1, 0.3f } }).macro (2, "Breath", { { noiseLevel, 0.4f } }).macro (3, "Fold", { { warp1, 0.4f } }).macro (4, "Soft start", { { attack1, 0.2f } }).warped (1, Warp::fm, 0).mono (0.09f),
            Make ("Low Rider Loan").loud (0.86f).wave (1, W::due, 0.45f, 0.85f, 12).wave (2, W::due, 0, 0.5f, 12).filter (1, F::low24, 2600, 0.15f, 0.1f, 0.6f).env (1, 0.008f, 0.4f, 0.95f, 0.12f).lfo (1, triplet, vibrato, true, true, 0.5f).link (lfo1, pitch1, bend (0.25f)).link (lfo1, pitch2, bend (0.25f))
                .macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Whine", { { res1, 0.55f } }).macro (4, "Square", { { pos1, 0.55f } }).mono (0.14f),
            Make ("Square Deal").loud (1.00f).wave (1, W::pulse, 0.05f, 0.85f).wave (2, W::pulse, 0.3f, 0.5f).spread (2, 2, 9, 0.6f).filter (1, F::low24, 3200, 0.1f, 0.15f, 0.5f).env (1, 0.003f, 0.5f, 0.75f, 0.14f).env (2, 0, 0.3f, 0, 0.1f)
                .lfo (1, half, round).link (lfo1, pos1, 0.35f).link (env2, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (2.3f) } }).macro (2, "Dirt", { { drive1, 0.55f } }).macro (3, "Thin", { { pos1, 0.5f }, { pos2, 0.4f } }).macro (4, "Chorus", { { det2, 0.3f }, { level2, 0.2f } }).mono (0.05f),
            Make ("Screaming Landlord").loud (0.93f).wave (1, W::due, 0.5f, 0.85f).warped (1, Warp::sync, 0.25f).wave (2, W::due, 0.5f, 0.45f).spread (2, 2, 10, 0.6f).filter (1, F::low, 6500, 0.1f, 0.35f, 0.3f).env (1, 0.003f, 0.5f, 0.85f, 0.15f).env (2, 0.005f, 0.6f, 0.15f, 0.2f)
                .link (env2, warp1, 0.6f).lfo (1, triplet, vibrato, true, true, 0.6f).link (lfo1, pitch1, bend (0.3f)).macro (1, "Scream", { { warp1, 0.5f } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Tone", { { cut1, octaves (-2.5f) } }).macro (4, "Slower", { { decay2, 0.25f } }).mono (0.07f),
            Make ("Vacuum Clause").loud (0.97f).wave (1, W::due, 0.5f, 0.8f).spread (1, 5, 28, 0.8f).wave (2, W::pulse, 0.35f, 0.7f, -12).spread (2, 3, 22, 0.6f).filter (1, F::low, 5200, 0.1f, 0.3f).env (1, 0.004f, 0.6f, 0.9f, 0.25f).env (2, 0, 0.22f, 0, 0.1f)
                .link (env2, pitch1, bend (5)).link (env2, pitch2, bend (5)).lfo (1, eighth, round).link (lfo1, pos2, 0.4f).macro (1, "Tone", { { cut1, octaves (1.6f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Swoop", { { decay2, 0.2f } }).macro (4, "Rave", { { det1, 0.25f }, { det2, 0.25f } }).mono (0.09f),
            Make ("8-Bit Budget").loud (1.00f).wave (1, W::pulse, 0.27f, 1.0f, 0, Route::none).wave (2, W::pulse, 0, 0, 12, Route::none).env (1, 0, 0.18f, 0.55f, 0.03f).env (2, 0, 0.04f, 0, 0.02f).lfo (1, triplet, vibrato, false, true, 0.4f).link (lfo1, pitch1, bend (0.3f)).link (env2, pos1, -0.27f)
                .macro (1, "Thin", { { pos1, 0.5f } }).macro (2, "Octave up", { { level2, 0.7f } }).macro (3, "Bits", { { warp1, 0.9f } }).macro (4, "Pluck", { { sustain1, -0.55f } }).warped (1, Warp::crush, 0).mono(),
            Make ("Late Fee").loud (1.00f).wave (1, W::due, 0.5f, 0.8f).spread (1, 2, 20, 0.7f).wave (2, W::due, 0.3f, 0.55f, 12).filter (1, F::low24, 1900, 0.2f, 0.2f, 0.5f).env (1, 0.02f, 0.6f, 0.8f, 0.3f).env (2, 0.03f, 0.5f, 0.2f, 0.3f)
                .link (env2, cut1, octaves (1.2f)).lfo (1, quarter, vibrato).link (lfo1, pitch1, bend (0.18f)).lfo (2, half, vibrato).link (lfo2, pitch2, bend (0.14f)).macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Drift", { { det1, 0.3f } }).macro (4, "Soft start", { { attack1, 0.25f } }).mono (0.12f),
            Make ("Penny Flute").loud (1.00f).wave (1, W::due, 0.1f, 0.9f).noise (NoiseType::hiss, 0.12f, 0.55f).filter (1, F::low, 2400, 0.1f, 0, 0.7f).env (1, 0.045f, 0.3f, 0.8f, 0.14f).env (2, 0, 0.09f, 0, 0.05f).env (3, 0, 0.07f, 0, 0.05f)
                .link (env2, noiseLevel, 0.25f).link (env3, pitch1, bend (-0.6f)).lfo (1, triplet, vibrato, true, true, 0.9f).link (lfo1, pitch1, bend (0.2f)).link (lfo1, cut1, octaves (0.3f)).macro (1, "Tone", { { cut1, octaves (2) }, { pos1, 0.15f } }).macro (2, "Breath", { { noiseLevel, 0.35f } }).macro (3, "Wood", { { warp1, 0.5f } }).macro (4, "Short", { { sustain1, -0.75f } }).warped (1, Warp::squeeze, 0).mono (0.04f),
            Make ("Distorted Truth").loud (1.00f).wave (1, W::due, 0.5f, 1.0f).wave (2, W::due, 0.5f, 0.8f, 7).filter (1, F::low24, 2800, 0.2f, 0.8f, 0.2f).env (1, 0.003f, 1.5f, 0.85f, 0.15f).lfo (1, triplet, vibrato, true, true, 0.9f).link (lfo1, pitch1, bend (0.25f)).link (lfo1, pitch2, bend (0.25f))
                .macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Feedback", { { res1, 0.5f } }).macro (3, "Fifth", { { level2, -0.7f } }).macro (4, "Drive", { { drive1, 0.2f }, { level1, 0.1f } }).mono (0.06f),
            Make ("Future Debt").loud (0.71f).wave (1, W::due, 0.5f, 0.85f).spread (1, 7, 25, 1.0f).wave (2, W::pulse, 0.2f, 0.5f, 12).spread (2, 5, 18, 0.9f).filter (1, F::low24, 1100, 0.15f, 0.2f, 0.4f).sub (0, 0.4f, 0).env (1, 0.01f, 0.6f, 0.9f, 0.3f).env (2, 0.05f, 0.4f, 0.4f, 0.3f)
                .link (env2, cut1, octaves (1.8f)).lfo (1, eighth, round).link (lfo1, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Wobble speed", { { rate1, 0.375f } }).macro (4, "Spread", { { det1, 0.3f }, { det2, 0.3f } }),
        };
    }

    std::vector<SynthPatch> plucks()
    {
        return {
            Make ("Pocket Change").loud (0.97f).wave (1, W::due, 0.2f, 0.9f).wave (2, W::due, 0, 0.4f, 12).filter (1, F::low24, 700, 0.1f, 0, 0.6f).env (1, 0, 0.55f, 0, 0.35f).env (2, 0, 0.18f, 0, 0.15f).link (env2, cut1, octaves (2.4f)).link (hit, cut1, octaves (1.2f))
                .macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Sparkle", { { level2, 0.45f } }).macro (4, "Length", { { decay1, 0.25f }, { release1, 0.25f } }),
            Make ("Trance Fund").loud (1.00f).wave (1, W::due, 0.5f, 0.85f).spread (1, 7, 20, 0.95f).wave (2, W::due, 0.5f, 0.5f, 12).spread (2, 5, 14, 0.9f).filter (1, F::low24, 420, 0.15f, 0.1f, 0.6f).env (1, 0, 0.6f, 0, 0.4f).env (2, 0, 0.24f, 0, 0.25f).link (env2, cut1, octaves (4)).link (hit, cut1, octaves (1))
                .macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Squelch", { { res1, 0.4f } }).macro (3, "Spread", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Length", { { decay1, 0.25f }, { decay2, 0.2f }, { release1, 0.15f } }),
            Make ("Wood Nickel").loud (0.99f).wave (1, W::due, 0, 0.95f).wave (2, W::due, 0, 0, 24).noise (NoiseType::hiss, 0, 0.35f).filter (1, F::low, 5000, 0, 0, 0.4f).env (1, 0, 0.5f, 0, 0.35f).env (2, 0, 0.06f, 0, 0.05f).env (3, 0, 0.012f, 0, 0.01f).link (env2, level2, 0.65f).link (env3, noiseLevel, 0.5f).link (hit, level2, 0.15f)
                .macro (1, "Tone", { { pos1, 0.18f } }).macro (2, "Mallet", { { decay2, 0.14f }, { level2, 0.1f } }).macro (3, "Hollow", { { warp1, 0.35f } }).macro (4, "Length", { { decay1, 0.25f }, { release1, 0.25f } }).warped (1, Warp::fm, 0),
            Make ("String Along").loud (0.95f).noise (NoiseType::hiss, 0, 0.75f).wave (1, W::due, 0.5f, 0.3f).filter (1, F::comb, 261.63f, 0.97f, 0, 1.0f).env (1, 0, 1.6f, 0, 0.5f).env (2, 0, 0.02f, 0, 0.02f).env (3, 0, 0.3f, 0, 0.2f).link (env2, noiseLevel, 0.95f).link (env3, level1, 0.15f)
                .macro (1, "Tone", { { noiseTone, 0.25f }, { pos1, 0.4f } }).macro (2, "Pick", { { decay2, 0.12f } }).macro (3, "Mute", { { res1, -0.35f }, { decay1, -0.15f } }).macro (4, "Length", { { decay1, 0.2f }, { release1, 0.25f } }),
            Make ("Thumb Tax").loud (0.88f).wave (1, W::due, 0, 0.95f).wave (2, W::due, 0, 0, 19).filter (1, F::low, 4500, 0.1f, 0, 0.4f).env (1, 0, 0.9f, 0, 0.6f).env (2, 0, 0.12f, 0, 0.1f).env (3, 0, 0.03f, 0, 0.02f).link (env2, level2, 0.55f).link (env3, warp1, 0.6f).link (hit, warp1, 0.12f).warped (1, Warp::fm, 0.05f)
                .macro (1, "Tone", { { warp1, 0.3f } }).macro (2, "Ping", { { level2, 0.35f } }).macro (3, "Buzz", { { drive1, 0.55f } }).macro (4, "Length", { { decay1, 0.2f }, { release1, 0.2f } }),
            Make ("Short Change").loud (1.00f).wave (1, W::due, 0.5f, 0.8f).spread (1, 3, 12, 0.6f).wave (2, W::due, 1.0f, 0.55f, 12).filter (1, F::low24, 600, 0.25f, 0.25f, 0.4f).env (1, 0, 0.22f, 0, 0.12f).env (2, 0, 0.12f, 0, 0.1f).link (env2, cut1, octaves (3)).link (hit, cut1, octaves (1))
                .macro (1, "Tone", { { cut1, octaves (2.3f) } }).macro (2, "Squelch", { { res1, 0.45f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Length", { { decay1, 0.3f }, { release1, 0.25f } }),
            Make ("Sweet Nothing").loud (1.00f).wave (1, W::vowel, 0.25f, 0.8f).wave (2, W::due, 0, 0.65f, 12).spread (1, 3, 8, 0.8f).filter (1, F::low24, 1300, 0.1f, 0, 0.5f).env (1, 0.003f, 0.5f, 0.05f, 0.45f).env (2, 0, 0.2f, 0, 0.2f).env (3, 0, 0.05f, 0, 0.05f).link (env2, cut1, octaves (2)).link (env2, pos1, 0.35f).link (env3, pitch2, bend (12))
                .macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Mouth", { { pos1, 0.5f } }).macro (3, "Chorus", { { det1, 0.35f } }).macro (4, "Length", { { decay1, 0.25f }, { sustain1, 0.35f }, { release1, 0.15f } }),
            Make ("Cheap Strings").loud (1.00f).wave (1, W::due, 0.5f, 0.8f).warped (1, Warp::squeeze, 0.45f).wave (2, W::pulse, 0.65f, 0.4f).filter (1, F::low24, 1000, 0.1f, 0.15f, 0.6f).noise (NoiseType::hiss, 0, 0.6f).env (1, 0, 0.28f, 0, 0.1f).env (2, 0, 0.1f, 0, 0.08f).env (3, 0, 0.015f, 0, 0.01f).link (env2, cut1, octaves (2.2f)).link (env3, noiseLevel, 0.5f).link (hit, cut1, octaves (1))
                .macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.65f } }).macro (3, "Bridge", { { warp1, 0.45f } }).macro (4, "Let ring", { { decay1, 0.35f }, { release1, 0.3f } }),
            Make ("Penny Drop").loud (0.95f).wave (1, W::bell, 0.35f, 0.75f, 12).wave (2, W::due, 0, 0.6f).filter (1, F::low, 7000, 0, 0, 0.3f).env (1, 0, 0.7f, 0, 0.5f).env (2, 0, 0.14f, 0, 0.1f).env (3, 0, 0.035f, 0, 0.03f).link (env2, pos1, 0.5f).link (env3, pitch1, bend (-7)).link (hit, pos1, 0.15f)
                .macro (1, "Tone", { { pos1, 0.4f } }).macro (2, "Body", { { level2, 0.4f } }).macro (3, "Drop", { { decay3, 0.2f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.2f } }),
            Make ("Steel Deal").loud (0.89f).wave (1, W::due, 0, 0.9f).warped (1, Warp::fm, 0.1f).wave (2, W::bell, 0.2f, 0.5f, 12).spread (2, 2, 7, 0.7f).filter (1, F::low, 6000, 0.05f, 0.1f, 0.4f).env (1, 0, 0.8f, 0.05f, 0.35f).env (2, 0, 0.15f, 0, 0.1f).link (env2, warp1, 0.45f).link (env2, level2, 0.25f).link (hit, warp1, 0.15f)
                .lfo (1, triplet, round).link (lfo1, level1, 0.06f).macro (1, "Tone", { { warp1, 0.35f } }).macro (2, "Metal", { { pos2, 0.55f }, { level2, 0.15f } }).macro (3, "Shimmer", { { det2, 0.35f } }).macro (4, "Length", { { decay1, 0.2f }, { release1, 0.2f } }),
        };
    }

    std::vector<SynthPatch> keys()
    {
        return {
            Make ("Rhodes to Ruin").loud (0.75f).wave (1, W::due, 0, 0.95f).warped (1, Warp::fm, 0.06f).wave (2, W::bell, 0.1f, 0.12f, 24).filter (1, F::low, 3200, 0, 0.12f, 0.4f).env (1, 0, 2.6f, 0.05f, 0.3f).env (2, 0, 0.5f, 0, 0.2f).env (3, 0, 0.09f, 0, 0.08f)
                .link (hit, warp1, 0.22f).link (env2, warp1, 0.12f).link (env3, level2, 0.35f).macro (1, "Tone", { { warp1, 0.25f }, { cut1, octaves (1.2f) } }).macro (2, "Tine", { { level2, 0.35f } }).macro (3, "Tremolo", { { rate1, 0.125f }, { level1, -0.12f } }, 0.0f).macro (4, "Bark", { { drive1, 0.45f } })
                .lfo (1, eighth, round).link (lfo1, level1, 0.05f),
            Make ("Worn Keys").loud (0.74f).wave (1, W::pulse, 0.1f, 0.7f).wave (2, W::due, 0, 0.75f).filter (1, F::low24, 850, 0.1f, 0.35f, 0.6f).env (1, 0, 1.6f, 0.1f, 0.2f).env (2, 0, 0.35f, 0.1f, 0.2f)
                .link (env2, cut1, octaves (1.6f)).link (hit, cut1, octaves (1.6f)).link (hit, drive1, 0.2f).lfo (1, triplet, round).link (lfo1, level2, 0.12f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Bark", { { drive1, 0.45f } }).macro (3, "Reed", { { pos1, 0.45f }, { level1, 0.15f } }).macro (4, "Length", { { sustain1, 0.5f }, { release1, 0.2f } }),
            Make ("Pawn Shop Organ").loud (0.65f).wave (1, W::due, 0, 0.8f).wave (2, W::due, 0, 0.62f, 12).filter (1, F::low, 4000, 0, 0.2f).sub (0, 0.5f, -12).env (1, 0.004f, 0.1f, 1, 0.06f).env (2, 0, 0.07f, 0, 0.05f)
                .warped (1, Warp::fm, 0.1f).warped (2, Warp::fm, 0.12f).link (env2, warp2, 0.35f).lfo (1, triplet, vibrato).link (lfo1, pitch1, bend (0.1f)).link (lfo1, pitch2, bend (0.14f)).macro (1, "Drawbars", { { warp1, 0.25f }, { warp2, 0.35f } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Leslie", { { rate1, 0.125f }, { pos2, 0.25f } }).macro (4, "Low pipe", { { subLevel, 0.5f } }),
            Make ("Upright Citizen").loud (0.88f).wave (1, W::due, 0.32f, 0.85f).wave (2, W::due, 0.5f, 0.35f).spread (2, 2, 5, 0.7f).spread (1, 2, 3, 0.5f).filter (1, F::low24, 750, 0, 0.05f, 0.65f).noise (NoiseType::hiss, 0, 0.3f).env (1, 0, 3.2f, 0, 0.22f).env (2, 0, 0.6f, 0.15f, 0.2f).env (3, 0, 0.02f, 0, 0.02f)
                .link (env2, cut1, octaves (1.8f)).link (hit, cut1, octaves (2)).link (env3, noiseLevel, 0.4f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Out of tune", { { det1, 0.3f }, { det2, 0.3f } }).macro (3, "Hammer", { { drive1, 0.45f }, { decay3, 0.12f } }).macro (4, "Pedal", { { release1, 0.4f } }),
            Make ("Clav Back").loud (0.77f).wave (1, W::pulse, 0.55f, 0.85f).wave (2, W::pulse, 0.75f, 0.45f).filter (1, F::low24, 1300, 0.3f, 0.2f, 0.5f).env (1, 0, 0.8f, 0.15f, 0.04f).env (2, 0, 0.16f, 0.1f, 0.05f)
                .link (env2, cut1, octaves (2)).link (hit, cut1, octaves (1.5f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Wah", { { res1, 0.45f } }).macro (3, "Thin", { { pos1, 0.35f }, { pos2, 0.2f } }).macro (4, "Mute", { { decay1, -0.22f }, { sustain1, -0.15f } }),
            Make ("Dusty Keys").loud (0.73f).wave (1, W::due, 0.15f, 0.9f).wave (2, W::due, 0, 0.5f, 12).noise (NoiseType::vinyl, 0.35f, 0.7f).filter (1, F::low24, 1100, 0.05f, 0.2f, 0.4f).env (1, 0.003f, 1.8f, 0.2f, 0.35f).env (2, 0, 0.3f, 0, 0.2f)
                .link (env2, cut1, octaves (1)).link (hit, cut1, octaves (1)).lfo (1, half, vibrato).lfo (2, bar, wander).link (lfo1, pitch1, bend (0.16f)).link (lfo1, pitch2, bend (0.16f)).link (lfo2, cut1, octaves (0.5f)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Dust", { { noiseLevel, 0.65f } }).macro (3, "Warp speed", { { rate1, 0.25f } }).macro (4, "Length", { { sustain1, 0.5f }, { release1, 0.25f } }),
            Make ("Glass House").loud (0.79f).wave (1, W::due, 0, 0.85f).warped (1, Warp::fm, 0.08f).wave (2, W::bell, 0.25f, 0.45f, 12).spread (2, 3, 7, 0.9f).filter (1, F::low, 8000, 0, 0, 0.3f).env (1, 0.002f, 2.2f, 0.25f, 0.7f).env (2, 0, 0.7f, 0.1f, 0.4f)
                .link (env2, pos2, 0.35f).link (hit, warp1, 0.2f).macro (1, "Tone", { { warp1, 0.3f }, { pos2, 0.25f } }).macro (2, "Glass", { { level2, 0.35f } }).macro (3, "Chorus", { { det2, 0.35f } }).macro (4, "Pad", { { attack1, 0.4f }, { sustain1, 0.5f } }),
            Make ("House Keys").loud (0.88f).wave (1, W::due, 0.45f, 0.85f).spread (1, 2, 6, 0.7f).wave (2, W::pulse, 0.3f, 0.45f, 12).filter (1, F::low24, 1500, 0.05f, 0.25f, 0.5f).noise (NoiseType::hiss, 0, 0.5f).env (1, 0, 1.1f, 0.05f, 0.16f).env (2, 0, 0.25f, 0, 0.15f).env (3, 0, 0.012f, 0, 0.01f)
                .link (env2, cut1, octaves (2.2f)).link (env3, noiseLevel, 0.45f).link (hit, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Chorus", { { det1, 0.35f } }).macro (4, "Length", { { decay1, 0.2f }, { release1, 0.3f } }),
            Make ("Toy Payment").loud (0.89f).wave (1, W::bell, 0.15f, 0.85f, 12).wave (2, W::due, 0, 0, 24).filter (1, F::low, 6000, 0, 0.1f, 0.2f).env (1, 0, 0.7f, 0, 0.2f).env (2, 0, 0.05f, 0, 0.04f).link (env2, level2, 0.6f).link (hit, pos1, 0.2f)
                .macro (1, "Tone", { { pos1, 0.45f } }).macro (2, "Clunk", { { decay2, 0.12f } }).macro (3, "Cheap", { { warp1, 0.7f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.3f } }).warped (1, Warp::crush, 0),
        };
    }

    std::vector<SynthPatch> bells()
    {
        return {
            Make ("Cold Cash").loud (0.72f).wave (1, W::bell, 0.45f, 0.8f, 12).wave (2, W::due, 0, 0.6f, 24).filter (1, F::low, 9000, 0).env (1, 0, 1.8f, 0, 1.0f).env (2, 0, 0.4f, 0, 0.3f).link (env2, pos1, 0.4f).link (hit, pos1, 0.15f)
                .macro (1, "Tone", { { pos1, 0.4f } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Shimmer", { { det1, 0.4f } }).macro (4, "Length", { { decay1, 0.25f }, { release1, 0.25f } }).spread (1, 2, 4, 0.8f),
            Make ("Music Box Debt").loud (0.74f).wave (1, W::due, 0, 0.9f, 12).wave (2, W::due, 0, 0, 24).warped (1, Warp::fm, 0.04f).warped (2, Warp::fm, 0.3f).filter (1, F::low, 8000, 0).env (1, 0, 1.4f, 0, 0.9f).env (2, 0, 0.09f, 0, 0.08f).link (env2, level2, 0.55f).link (hit, level2, 0.12f)
                .lfo (1, half, vibrato).link (lfo1, pitch1, bend (0.06f)).macro (1, "Tone", { { warp1, 0.25f } }).macro (2, "Tooth", { { level2, 0.3f }, { decay2, 0.1f } }).macro (3, "Broken", { { warp2, 0.5f }, { pos1, 0.2f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.2f } }),
            Make ("Church on Monday").loud (0.78f).wave (1, W::bell, 0.8f, 0.7f, -12).warped (1, Warp::fm, 0).wave (2, W::due, 0, 0, 3).warped (2, Warp::fm, 0.25f).filter (1, F::low, 5000, 0, 0, 0.3f).sub (0, 0.35f, 0).env (1, 0.002f, 4.5f, 0, 2.5f).env (2, 0, 1.6f, 0, 1.0f).link (env2, pos1, 0.2f).link (env2, warp2, 0.4f)
                .macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Minor ring", { { level2, 0.8f } }).macro (3, "Clang", { { warp1, 0.45f }, { warp2, 0.5f } }).macro (4, "Length", { { decay1, 0.17f }, { release1, 0.25f } }),
            Make ("Glass Ceiling").loud (0.78f).wave (1, W::due, 0, 0.8f, 12).warped (1, Warp::fm, 0.18f).wave (2, W::bell, 0.7f, 0.4f, 19).spread (2, 3, 9, 1.0f).filter (1, F::high, 300, 0).env (1, 0.001f, 2.4f, 0, 1.4f).env (2, 0, 0.8f, 0, 0.5f).link (env2, warp1, 0.4f).link (env2, level2, 0.25f)
                .macro (1, "Tone", { { warp1, 0.35f } }).macro (2, "Splinter", { { level2, 0.35f } }).macro (3, "Shimmer", { { det2, 0.4f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.2f } }),
            Make ("Night Light").loud (0.76f).wave (1, W::due, 0, 0.95f).wave (2, W::due, 0, 0.35f, 24).filter (1, F::low, 4000, 0, 0, 0.3f).env (1, 0.002f, 1.5f, 0, 0.8f).env (2, 0, 0.25f, 0, 0.2f).link (env2, level2, 0.3f)
                .lfo (1, eighth, round).link (lfo1, level1, 0.05f).macro (1, "Tone", { { level2, 0.35f }, { pos1, 0.12f } }).macro (2, "Fuzz", { { drive1, 0.4f } }).macro (3, "Hollow", { { warp1, 0.3f } }).macro (4, "Length", { { decay1, 0.25f }, { release1, 0.25f } }).warped (1, Warp::fm, 0),
            Make ("Broken Bell").loud (0.90f).wave (1, W::bell, 1.0f, 0.7f).warped (1, Warp::bend, 0.15f).wave (2, W::junk, 0.4f, 0.4f, 12).filter (1, F::band, 1800, 0.15f, 0.2f, 0.3f, 0.7f).env (1, 0, 2.0f, 0, 1.0f).env (2, 0, 0.3f, 0, 0.2f).link (env2, level2, 0.35f).lfo (1, bar, wander).link (lfo1, pos1, -0.4f).link (lfo1, warp1, 0.25f)
                .macro (1, "Tone", { { cut1, octaves (1.5f) } }).macro (2, "Rust", { { level2, 0.35f }, { drive1, 0.4f } }).macro (3, "Bend", { { warp1, 0.5f } }).macro (4, "Length", { { decay1, 0.22f }, { release1, 0.2f } }),
            Make ("Doorbell Ditch").loud (0.76f).wave (1, W::due, 0, 0.9f).warped (1, Warp::fm, 0.12f).wave (2, W::due, 0, 0.45f, 12).filter (1, F::low, 6500, 0).env (1, 0, 1.6f, 0, 0.9f).env (2, 0, 0.6f, 0, 0.4f).link (env2, warp1, 0.25f)
                .lfo (1, half, { { 0, 1.0f / 1.5f }, { 0.5f, 1.0f / 1.5f }, { 0.5f, 0.5f }, { 1, 0.5f } }, false, true).link (lfo1, pitch1, bend (12)).link (lfo1, pitch2, bend (12)).macro (1, "Tone", { { warp1, 0.35f } }).macro (2, "Ding", { { level2, 0.4f } }).macro (3, "Faster", { { rate1, 0.25f } }).macro (4, "Length", { { decay1, 0.25f }, { release1, 0.25f } }),
        };
    }

    std::vector<SynthPatch> pads()
    {
        return {
            Make ("Warm Blanket").loud (0.80f).wave (1, W::due, 0.5f, 0.75f).spread (1, 5, 13, 0.9f).wave (2, W::due, 0.25f, 0.6f, -12).spread (2, 3, 8, 0.6f).filter (1, F::low24, 620, 0.05f, 0.05f, 0.4f).env (1, 0.7f, 1.0f, 0.9f, 1.6f).env (2, 1.2f, 2.0f, 0.5f, 1.5f)
                .link (env2, cut1, octaves (1)).lfo (1, bars2, round).link (lfo1, cut1, octaves (0.8f)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Warmth", { { drive1, 0.4f } }).macro (3, "Spread", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Quicker", { { attack1, -0.3f }, { release1, -0.2f } }),
            Make ("Payday Sunrise").loud (0.65f).wave (1, W::due, 0.5f, 0.8f).spread (1, 7, 18, 1.0f).wave (2, W::due, 0.5f, 0.5f, 12).spread (2, 5, 14, 1.0f).filter (1, F::low, 500, 0.15f, 0, 0.3f).sub (0, 0.35f, 0).env (1, 0.4f, 1.0f, 1, 1.4f).env (2, 5.5f, 2.0f, 1, 1.5f)
                .link (env2, cut1, octaves (4)).macro (1, "Tone", { { cut1, octaves (3) } }).macro (2, "Faster", { { env (1, attack), -0.4f } }).macro (3, "Spread", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Body", { { subLevel, 0.4f } }),
            Make ("Empty Fridge").loud (0.81f).wave (1, W::vowel, 0.1f, 0.75f).spread (1, 3, 9, 0.9f).wave (2, W::bell, 0.3f, 0.4f, 12).spread (2, 3, 6, 1.0f).noise (NoiseType::hiss, 0.14f, 0.5f).filter (1, F::band, 900, 0.2f, 0, 0.3f, 0.8f).env (1, 1.0f, 1.0f, 0.9f, 2.4f)
                .lfo (1, bars4, wander).lfo (2, bars2, round).link (lfo1, pos1, 0.6f).link (lfo2, cut1, octaves (1.8f)).link (lfo1, pos2, 0.4f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Cold", { { level2, 0.35f }, { pos2, 0.3f } }).macro (3, "Air", { { noiseLevel, 0.35f } }).macro (4, "Quicker", { { attack1, -0.35f }, { release1, -0.25f } }),
            Make ("Analog Regret").loud (0.79f).wave (1, W::due, 0.5f, 0.8f).spread (1, 2, 9, 0.8f).wave (2, W::pulse, 0.2f, 0.6f).spread (2, 2, 11, 0.8f).filter (1, F::low24, 900, 0.15f, 0.15f, 0.4f).env (1, 0.25f, 0.8f, 0.8f, 0.9f).env (2, 0.3f, 1.2f, 0.3f, 0.8f)
                .link (env2, cut1, octaves (1.5f)).lfo (1, bar, round).link (lfo1, pos2, 0.45f).lfo (2, half, vibrato).link (lfo2, pitch1, bend (0.07f)).macro (1, "Tone", { { cut1, octaves (2.6f) } }).macro (2, "Squelch", { { res1, 0.4f } }).macro (3, "Drift", { { det1, 0.3f }, { det2, 0.3f } }).macro (4, "Slower", { { attack1, 0.3f }, { release1, 0.2f } }),
            Make ("Slow Refund").loud (0.65f).wave (1, W::due, 0, 0.85f).warped (1, Warp::fm, 0.05f).spread (1, 3, 6, 0.8f).wave (2, W::due, 0, 0.5f, 7).warped (2, Warp::fm, 0.05f).spread (2, 3, 7, 1.0f).filter (1, F::low, 3500, 0).env (1, 1.6f, 1.0f, 1, 3.0f)
                .lfo (1, bars4, round).lfo (2, bars2, wander).link (lfo1, warp1, 0.4f).link (lfo2, warp2, 0.45f).macro (1, "Tone", { { warp1, 0.3f }, { warp2, 0.3f } }).macro (2, "Fifth", { { level2, -0.5f } }).macro (3, "Shimmer", { { det1, 0.35f }, { det2, 0.35f } }).macro (4, "Quicker", { { attack1, -0.4f }, { release1, -0.3f } }),
            Make ("Lost Deposit").loud (0.80f).wave (1, W::junk, 0.15f, 0.6f, -12).spread (1, 3, 12, 0.8f).wave (2, W::due, 0.5f, 0.6f).spread (2, 5, 20, 1.0f).noise (NoiseType::rumble, 0.35f, 0.4f).filter (1, F::low24, 480, 0.2f, 0.25f, 0.2f).env (1, 1.2f, 1.0f, 1, 2.2f)
                .lfo (1, bars4, wander).lfo (2, bar, wander).link (lfo1, cut1, octaves (1.6f)).link (lfo2, pos1, 0.5f).macro (1, "Tone", { { cut1, octaves (2.6f) } }).macro (2, "Dread", { { noiseLevel, 0.4f }, { drive1, 0.35f } }).macro (3, "Metal", { { pos1, 0.4f }, { level1, 0.3f } }).macro (4, "Quicker", { { attack1, -0.35f }, { release1, -0.25f } }),
            Make ("Vapor Loan").loud (0.81f).wave (1, W::due, 0.5f, 0.75f).spread (1, 3, 15, 0.9f).wave (2, W::pulse, 0.35f, 0.5f, 12).spread (2, 2, 12, 0.9f).noise (NoiseType::vinyl, 0.2f, 0.6f).filter (1, F::low24, 1000, 0.1f, 0.15f, 0.3f).env (1, 0.12f, 1.5f, 0.7f, 1.2f).env (2, 0.02f, 1.0f, 0.2f, 0.8f)
                .link (env2, cut1, octaves (1.4f)).lfo (1, half, vibrato).link (lfo1, pitch1, bend (0.22f)).link (lfo1, pitch2, bend (0.18f)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Dust", { { noiseLevel, 0.8f } }).macro (3, "Warp speed", { { rate1, 0.25f } }).macro (4, "Slower", { { attack1, 0.35f }, { release1, 0.2f } }),
            Make ("Interest Only").loud (0.73f).wave (1, W::vowel, 0.35f, 1.0f).spread (1, 5, 12, 1.0f).wave (2, W::vowel, 0.15f, 0.75f, 12).spread (2, 3, 9, 0.9f).mouth (1, 0.25f, 0.2f, 0, 0.7f).env (1, 0.5f, 1.0f, 0.95f, 1.3f)
                .lfo (1, bars2, round).lfo (2, triplet, vibrato, true, true, 1.2f).link (lfo1, cut1, 0.45f).link (lfo2, pitch1, bend (0.12f)).macro (1, "Mouth", { { cut1, 0.6f } }).macro (2, "High voices", { { level2, 0.35f } }).macro (3, "Crowd", { { det1, 0.3f }, { det2, 0.3f } }).macro (4, "Slower", { { attack1, 0.25f }, { release1, 0.2f } }),
            Make ("Compound Interest").loud (0.64f).wave (1, W::fold, 0.1f, 0.8f).spread (1, 3, 8, 0.9f).wave (2, W::due, 0.25f, 0.55f, 12, Route::second).spread (2, 5, 11, 1.0f).filter (1, F::low, 2400, 0.1f, 0, 0.3f).filter (2, F::notch, 1200, 0.1f).env (1, 0.8f, 1.0f, 1, 1.8f).env (2, 6.0f, 1.0f, 1, 2.0f)
                .link (env2, pos1, 0.55f).lfo (1, bars2, wander).link (lfo1, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Build", { { pos1, 0.4f } }).macro (3, "Spread", { { det1, 0.3f }, { det2, 0.25f } }).macro (4, "Quicker", { { attack1, -0.35f }, { release1, -0.25f } }),
        };
    }

    std::vector<SynthPatch> stringsAndBrass()
    {
        return {
            Make ("Section Eight").loud (0.63f).wave (1, W::due, 0.5f, 0.85f).spread (1, 6, 14, 0.9f).wave (2, W::due, 0.5f, 0.5f, 12).spread (2, 4, 10, 0.9f).filter (1, F::low, 2600, 0, 0, 0.5f).env (1, 0.13f, 0.8f, 0.9f, 0.45f)
                .lfo (1, triplet, vibrato, true, true, 0.8f).link (lfo1, pitch1, bend (0.1f)).link (lfo1, pitch2, bend (0.12f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Rosin", { { warp1, 0.4f } }).macro (3, "Players", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Slower", { { attack1, 0.3f }, { release1, 0.25f } }).warped (1, Warp::squeeze, 0),
            Make ("Short Strings").loud (1.00f).wave (1, W::due, 0.5f, 0.85f).spread (1, 5, 13, 0.9f).wave (2, W::due, 0.5f, 0.5f, 12).spread (2, 3, 9, 0.8f).filter (1, F::low, 2600, 0, 0.05f, 0.5f).noise (NoiseType::hiss, 0, 0.65f).env (1, 0.012f, 0.22f, 0, 0.16f).env (2, 0, 0.05f, 0, 0.04f)
                .link (env2, noiseLevel, 0.3f).link (hit, cut1, octaves (1.4f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Bite", { { drive1, 0.45f } }).macro (3, "Players", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Length", { { decay1, 0.3f }, { release1, 0.2f } }),
            Make ("Fiddler's Fee").loud (0.91f).wave (1, W::due, 0.5f, 0.85f).warped (1, Warp::squeeze, 0.25f).filter (1, F::low, 3000, 0.1f, 0.15f, 0.5f).filter (2, F::band, 1100, 0.25f).wave (2, W::due, 0.5f, 0.4f, 0, Route::second).noise (NoiseType::hiss, 0.05f, 0.7f).env (1, 0.07f, 0.4f, 0.9f, 0.18f)
                .lfo (1, triplet, vibrato, true, true, 0.5f).link (lfo1, pitch1, bend (0.28f)).link (lfo1, pitch2, bend (0.28f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Rosin", { { warp1, 0.45f }, { noiseLevel, 0.15f } }).macro (3, "Body", { { level2, 0.35f } }).macro (4, "Slower", { { attack1, 0.25f } }).mono (0.06f),
            Make ("Cello Subpoena").loud (0.85f).wave (1, W::due, 0.45f, 0.9f).warped (1, Warp::squeeze, 0.15f).wave (2, W::due, 0.5f, 0.4f).spread (2, 2, 6, 0.4f).filter (1, F::low24, 1500, 0.1f, 0.15f, 0.5f).sub (0, 0.3f, 0).env (1, 0.09f, 0.6f, 0.85f, 0.3f).env (2, 0.1f, 0.5f, 0.3f, 0.3f)
                .link (env2, cut1, octaves (0.9f)).lfo (1, triplet, vibrato, true, true, 0.7f).link (lfo1, pitch1, bend (0.22f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Bow", { { warp1, 0.45f } }).macro (3, "Section", { { det2, 0.3f }, { level2, 0.35f } }).macro (4, "Pluck", { { attack1, -0.2f }, { sustain1, -0.85f }, { decay1, -0.1f } }).mono (0.07f),
            Make ("Brass Knuckles").loud (0.66f).wave (1, W::due, 0.5f, 0.85f).spread (1, 3, 9, 0.5f).wave (2, W::due, 0.5f, 0.6f).spread (2, 2, 14, 0.7f).filter (1, F::low24, 420, 0.15f, 0.3f, 0.5f).env (1, 0.02f, 0.5f, 0.85f, 0.14f).env (2, 0.055f, 0.35f, 0.45f, 0.15f)
                .link (env2, cut1, octaves (3.2f)).link (hit, cut1, octaves (1)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Blare", { { drive1, 0.5f } }).macro (3, "Section", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Swell", { { attack1, 0.25f }, { env (1, attack), 0.35f } }),
            Make ("Power of Attorney").loud (0.68f).wave (1, W::due, 0.5f, 0.85f).spread (1, 5, 17, 0.9f).wave (2, W::due, 0.5f, 0.65f, -12).spread (2, 3, 12, 0.7f).filter (1, F::low24, 900, 0.2f, 0.2f, 0.4f).env (1, 0.008f, 0.7f, 0.8f, 0.35f).env (2, 0.02f, 0.45f, 0.35f, 0.3f)
                .link (env2, cut1, octaves (2.6f)).link (hit, cut1, octaves (0.8f)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Spread", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Stab", { { sustain1, -0.8f }, { decay1, -0.12f } }),
            Make ("Court Order").loud (1.00f).wave (1, W::due, 0.5f, 0.85f).spread (1, 5, 24, 0.9f).wave (2, W::junk, 0.5f, 0.5f, -12).spread (2, 2, 14, 0.6f).noise (NoiseType::hiss, 0, 0.6f).filter (1, F::low, 1800, 0.1f, 0.4f, 0.3f).sub (0, 0.5f, -12).env (1, 0, 0.45f, 0, 0.25f).env (2, 0, 0.12f, 0, 0.1f)
                .link (env2, cut1, octaves (2)).link (env2, noiseLevel, 0.4f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Crowd", { { det1, 0.25f }, { level2, 0.25f } }).macro (4, "Length", { { decay1, 0.3f }, { release1, 0.25f } }),
            Make ("Last Post").loud (0.97f).wave (1, W::due, 0.42f, 0.9f).filter (1, F::low24, 700, 0.05f, 0.15f, 0.6f).noise (NoiseType::hiss, 0.04f, 0.5f).env (1, 0.05f, 0.4f, 0.85f, 0.16f).env (2, 0.09f, 0.4f, 0.4f, 0.15f).env (3, 0, 0.06f, 0, 0.05f)
                .link (env2, cut1, octaves (2)).link (env3, pitch1, bend (-0.8f)).link (hit, cut1, octaves (1.2f)).lfo (1, triplet, vibrato, true, true, 1.0f).link (lfo1, pitch1, bend (0.16f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Mute", { { res1, 0.55f }, { warp1, 0.35f } }).macro (3, "Breath", { { noiseLevel, 0.5f } }).macro (4, "Swell", { { attack1, 0.25f }, { env (1, attack), 0.3f } }).warped (1, Warp::squeeze, 0).mono (0.05f),
        };
    }

    std::vector<SynthPatch> rhythms()
    {
        return {
            Make ("Installments").loud (0.52f).wave (1, W::due, 0.5f, 0.8f).spread (1, 7, 18, 1.0f).wave (2, W::due, 0.5f, 0.5f, 12).spread (2, 5, 13, 1.0f).filter (1, F::low, 3500, 0.1f, 0.05f, 0.2f).env (1, 0.01f, 0.5f, 1, 0.35f)
                .lfo (1, bar, steps ({ 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1 }), false).link (lfo1, level1, 0.8f).link (lfo1, level2, 0.5f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Fill the gaps", { { level1, 0.8f }, { level2, 0.5f } }).macro (3, "Spread", { { det1, 0.25f }, { det2, 0.25f } }).macro (4, "Double time", { { rate1, 0.125f } }),
            Make ("Pump and Dump").loud (0.59f).wave (1, W::due, 0.5f, 0.85f).spread (1, 7, 20, 1.0f).wave (2, W::due, 1.0f, 0.5f).spread (2, 3, 12, 0.8f).filter (1, F::low24, 700, 0.1f, 0.15f, 0.3f).sub (0, 0, 0).env (1, 0.005f, 0.5f, 1, 0.3f)
                .lfo (1, quarter, pump).link (lfo1, level1, 0.85f).link (lfo1, level2, 0.5f).link (lfo1, subLevel, 0.4f).link (lfo1, cut1, octaves (2.4f)).macro (1, "Tone", { { cut1, octaves (2.4f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Pump less", { { level1, 0.6f }, { level2, 0.4f } }).macro (4, "Double time", { { rate1, 0.125f } }),
            Make ("Loan Shark").loud (0.73f).wave (1, W::due, 0.5f, 0.85f).filter (1, F::low24, 250, 0.6f, 0.35f, 0.4f).sub (0, 0.45f, 0).env (1, 0.002f, 0.4f, 0.9f, 0.1f)
                .lfo (1, bar, steps ({ 0.9f, 0.2f, 0.5f, 0.2f, 1, 0.35f, 0.1f, 0.6f, 0.9f, 0.2f, 0.7f, 0.3f, 0.5f, 1, 0.15f, 0.45f }), false).link (lfo1, cut1, octaves (3.6f)).lfo (2, sixteenth, falling, false).link (lfo2, level1, 0.1f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Squelch", { { res1, 0.35f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Double time", { { rate1, 0.125f } }).mono (0.04f),
            Make ("Octave Owed").loud (0.69f).wave (1, W::pulse, 0.25f, 0.85f).wave (2, W::due, 0.5f, 0.5f).spread (2, 2, 8, 0.7f).filter (1, F::low24, 1100, 0.2f, 0.15f, 0.5f).env (1, 0.002f, 0.5f, 0.9f, 0.15f)
                .lfo (1, half, tune ({ 0, 12, 0, 12, 0, 0, 12, 0 }), false, true).link (lfo1, pitch1, bend (12)).link (lfo1, pitch2, bend (12)).lfo (2, sixteenth, falling, true, true).link (lfo2, cut1, octaves (2.2f)).macro (1, "Tone", { { cut1, octaves (2.2f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Thin", { { pos1, 0.55f } }).macro (4, "Half time", { { rate1, -0.125f }, { rate2, -0.25f } }),
            Make ("Fifth Amendment").loud (0.62f).wave (1, W::due, 0, 0.85f).warped (1, Warp::fm, 0.12f).wave (2, W::due, 0.3f, 0.45f).filter (1, F::low, 4500, 0, 0, 0.3f).env (1, 0.002f, 0.5f, 0.85f, 0.4f)
                .lfo (1, half, tune ({ 0, 7, 12, 7, 0, 7, 12, 7 }), false, true).link (lfo1, pitch1, bend (12)).link (lfo1, pitch2, bend (12)).lfo (2, sixteenth, falling, true, true).link (lfo2, level1, 0.1f).link (lfo2, warp1, 0.3f).link (lfo2, level2, 0.15f).macro (1, "Tone", { { warp1, 0.35f } }).macro (2, "Body", { { level2, 0.4f } }).macro (3, "Dirt", { { drive1, 0.5f } }).macro (4, "Half time", { { rate1, -0.125f }, { rate2, -0.25f } }),
            Make ("Ticket Gate").loud (0.59f).wave (1, W::due, 0.5f, 0.8f).spread (1, 5, 16, 1.0f).wave (2, W::vowel, 0.3f, 0.5f, 12).spread (2, 3, 10, 0.9f).filter (1, F::low, 4500, 0.1f).env (1, 0.01f, 0.5f, 1, 0.3f)
                .lfo (1, triplet, { { 0, 1 }, { 0.55f, 1 }, { 0.62f, 0 }, { 1, 0 } }, false).link (lfo1, level1, 0.8f).link (lfo1, level2, 0.5f).lfo (2, bars2, round).link (lfo2, cut1, octaves (-1.5f)).macro (1, "Tone", { { cut1, octaves (-2.5f) } }).macro (2, "Fill the gaps", { { level1, 0.8f }, { level2, 0.5f } }).macro (3, "Mouth", { { pos2, 0.6f } }).macro (4, "Slower", { { rate1, -0.125f } }),
            Make ("Mouth to Feed").loud (0.79f).wave (1, W::due, 0.5f, 0.85f).spread (1, 3, 12, 0.7f).mouth (1, 0.1f, 0.45f, 0.2f, 0.9f).env (1, 0.005f, 0.5f, 1, 0.15f)
                .lfo (1, bar, steps ({ 0, 0.5f, 1, 0.5f, 0.25f, 0.75f, 0, 1 }), false).lfo (2, eighth, falling).link (lfo1, cut1, 0.85f).link (lfo2, level1, 0.12f).macro (1, "Mouth", { { cut1, 0.4f } }).macro (2, "Dirt", { { drive1, 0.55f } }).macro (3, "Rasp", { { warp1, 0.5f } }).macro (4, "Double time", { { rate1, 0.125f } }).warped (1, Warp::fm, 0),
            Make ("Clock Watcher").loud (0.69f).wave (1, W::bell, 0.3f, 0.8f, 12).wave (2, W::due, 0, 0.55f).noise (NoiseType::hiss, 0, 0.8f).filter (1, F::low, 7000, 0, 0, 0.2f).env (1, 0.001f, 0.5f, 0.9f, 0.5f)
                .lfo (1, eighth, { { 0, 1 }, { 0.12f, 0.45f }, { 0.4f, 0.1f }, { 1, 0 } }, true).link (lfo1, pos1, 0.4f).link (lfo1, level1, 0.1f).link (lfo1, noiseLevel, 0.22f).lfo (2, bar, tune ({ 0, 0, 12, 0, 7, 0, 12, 7 }), false, true).link (lfo2, pitch1, bend (12)).macro (1, "Tone", { { pos1, 0.45f } }).macro (2, "Body", { { level2, 0.35f } }).macro (3, "Tick", { { noiseLevel, 0.5f } }).macro (4, "Double time", { { rate1, 0.25f }, { rate2, 0.125f } }),
        };
    }

    std::vector<SynthPatch> effects()
    {
        return {
            Make ("Rising Costs").loud (0.94f).wave (1, W::due, 0.5f, 0.7f, -12).spread (1, 7, 25, 1.0f).noise (NoiseType::hiss, 0.3f, 0.8f).filter (1, F::low24, 200, 0.35f, 0.2f).env (1, 1.5f, 0.5f, 1, 0.4f).env (2, 7.0f, 0.5f, 1, 0.3f)
                .link (env2, pitch1, bend (24)).link (env2, cut1, octaves (6)).link (env2, noiseLevel, 0.3f).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Noise", { { noiseLevel, 0.4f } }).macro (3, "Faster", { { env (1, attack), -0.4f }, { attack1, -0.25f } }).macro (4, "Dirt", { { drive1, 0.5f } }),
            Make ("Falling Market").loud (0.89f).wave (1, W::due, 0.5f, 0.75f, 12).spread (1, 5, 30, 1.0f).noise (NoiseType::hiss, 0.35f, 0.8f).filter (1, F::low24, 150, 0.3f, 0.2f).env (1, 0, 5.0f, 0, 0.6f).env (2, 0, 4.0f, 0, 1.0f)
                .link (env2, pitch1, bend (24)).link (env2, cut1, octaves (6.5f)).macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Noise", { { noiseLevel, 0.4f } }).macro (3, "Faster", { { decay1, -0.3f }, { decay2, -0.3f } }).macro (4, "Dirt", { { drive1, 0.5f } }),
            Make ("Wrecking Ball").loud (1.00f).wave (1, W::due, 0, 1.0f, -12).noise (NoiseType::rumble, 0.6f, 0.6f).filter (1, F::low24, 500, 0.1f, 0.5f).env (1, 0, 3.5f, 0, 1.5f).env (2, 0, 0.35f, 0, 0.3f).env (3, 0, 0.08f, 0, 0.05f)
                .link (env2, pitch1, bend (24)).link (env3, cut1, octaves (4)).link (env3, noiseLevel, 0.3f).macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Rubble", { { noiseLevel, 0.4f } }).macro (3, "Drop", { { decay2, 0.3f } }).macro (4, "Dirt", { { drive1, 0.45f } }).mono(),
            Make ("Repo Siren").loud (0.89f).wave (1, W::due, 0.45f, 0.85f).filter (1, F::low, 3000, 0.15f, 0.2f).env (1, 0.02f, 0.5f, 1, 0.3f).lfo (1, bar, round, true, true).link (lfo1, pitch1, bend (7))
                .macro (1, "Tone", { { cut1, octaves (2.5f) } }).macro (2, "Dirt", { { drive1, 0.6f } }).macro (3, "Faster", { { rate1, 0.375f } }).macro (4, "Megaphone", { { res1, 0.55f }, { warp1, 0.4f } }).warped (1, Warp::squeeze, 0).mono (0.1f),
            Make ("Laser Eviction").loud (1.00f).wave (1, W::due, 0.5f, 1.0f, 12).filter (1, F::low, 9000, 0.1f, 0.1f).env (1, 0, 0.6f, 0, 0.1f).env (2, 0, 0.16f, 0, 0.1f).link (env2, pitch1, bend (24)).link (env2, warp1, 0.4f).warped (1, Warp::sync, 0.1f)
                .macro (1, "Tone", { { cut1, octaves (-3) } }).macro (2, "Teeth", { { warp1, 0.6f } }).macro (3, "Slower", { { decay1, 0.25f }, { decay2, 0.25f } }).macro (4, "Double", { { det1, 0.4f } }).spread (1, 2, 10, 0.8f),
            Make ("Dead Line").loud (0.95f).wave (1, W::pulse, 0.7f, 0.5f, 24).warped (1, Warp::crush, 0.7f).wave (2, W::junk, 0.5f, 0.45f, 12).warped (2, Warp::crush, 0.5f).noise (NoiseType::vinyl, 0.6f, 0.9f).filter (1, F::band, 2200, 0.3f, 0.4f).env (1, 0.002f, 0.5f, 1, 0.1f)
                .lfo (1, bar, steps ({ 0, 0.8f, 0.3f, 1, 0.1f, 0.6f, 0, 0.9f, 0.2f, 0.2f, 1, 0.4f, 0, 0.7f, 0.5f, 0.1f }), false).lfo (2, half, steps ({ 0.2f, 1, 0.6f, 0.1f, 0.9f, 0.4f, 0, 0.7f }), false).link (lfo1, pos1, 0.3f).link (lfo1, cut1, octaves (1.6f)).link (lfo2, level1, 0.4f).link (lfo2, pos2, 0.5f).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Static", { { noiseLevel, 0.4f } }).macro (3, "Faster", { { rate1, 0.25f }, { rate2, 0.25f } }).macro (4, "Dirt", { { drive1, 0.5f } }),
            Make ("Empty House").loud (1.00f).noise (NoiseType::hiss, 1.0f, 0.95f).wave (1, W::due, 0, 0.2f, 12).filter (1, F::band, 500, 0.75f, 0, 0.4f).env (1, 1.0f, 0.5f, 1, 2.0f).lfo (1, bars2, wander).lfo (2, bar, wander).link (lfo1, cut1, octaves (2.4f)).link (lfo2, noiseLevel, 0.15f)
                .macro (1, "Tone", { { cut1, octaves (2) } }).macro (2, "Whistle", { { res1, 0.24f } }).macro (3, "Ghost", { { level1, 0.45f } }).macro (4, "Quicker", { { attack1, -0.4f }, { release1, -0.3f } }),
            Make ("Alarm Clause").loud (0.96f).wave (1, W::pulse, 0.1f, 0.85f, 12).filter (1, F::low, 5000, 0.1f, 0.15f).env (1, 0.002f, 0.3f, 1, 0.03f).lfo (1, quarter, square, false, true).link (lfo1, pitch1, bend (2)).lfo (2, sixteenth, square, false, true).link (lfo2, level1, -0.85f)
                .macro (1, "Tone", { { cut1, octaves (-2.5f) } }).macro (2, "Dirt", { { drive1, 0.55f } }).macro (3, "Thin", { { pos1, 0.6f } }).macro (4, "Faster", { { rate1, 0.25f }, { rate2, 0.125f } }).mono(),
        };
    }

    //==============================================================================
    // Each works dry as well as through its effects, which one button switches off
    std::vector<SynthPatch> riddim()
    {
        const Points yoy { { 0, 0.02f }, { 0.35f, 0.95f }, { 0.6f, 0.8f }, { 1, 0.02f } }, chop { { 0, 1 }, { 0.45f, 0.75f }, { 0.7f, 0 }, { 1, 0 } }, dip { { 0, 1 }, { 0.5f, 0 }, { 1, 1 } },
                     snap { { 0, 1 }, { 0.2f, 0.45f }, { 1, 0 } };
        return {
            Make ("Garnished Wages").loud (0.90f).wave (1, W::riddim, 0.1f, 1.0f).wave (2, W::due, 0.5f, 0.55f).filter (1, F::low24, 420, 0.35f, 0.5f).sub (0, 0.5f, 0).env (1, 0.002f, 0.4f, 1, 0.04f)
                .lfo (1, triplet, chop, true, true).link (lfo1, pos1, 0.7f).link (lfo1, cut1, octaves (4)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Speed", { { rate1, 0.25f } }).macro (4, "Shape", { { pos1, 0.5f } }).mono (0.04f)
                .fx (E::distortion, { { 0, 2 }, { 1, 16 }, { 2, 30 }, { 3, 9000 }, { 4, -8 } }).fx (E::ott, { { 0, 45 }, { 3, -1 } }).fx (E::clipper, { { 0, 3 }, { 1, -4 } }),
            Make ("Past Due Yoy").loud (1.00f).wave (1, W::yoy, 0.0f, 1.0f).warped (1, Warp::fm, 0.12f).wave (2, W::due, 0.5f, 0.6f).mouth (1, 0.05f, 0.3f, 0.35f, 0.6f).sub (0, 0.45f, 0).env (1, 0.003f, 0.4f, 1, 0.05f)
                .lfo (1, quarter, yoy, true, true).link (lfo1, pos1, 0.95f).link (lfo1, cut1, 0.85f).macro (1, "Mouth", { { cut1, 0.35f } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Rasp", { { warp1, 0.45f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.05f)
                .fx (E::saturator, { { 0, 12 }, { 1, 1 }, { 3, -5 } }).fx (E::ott, { { 0, 50 }, { 3, -1 } }).fx (E::clipper, { { 0, 2 }, { 1, -4 } }),
            Make ("Collar Growl").loud (1.00f).wave (1, W::growl, 0.2f, 1.0f).warped (1, Warp::fm, 0.25f).wave (2, W::growl, 0.6f, 0.7f, 12).filter (1, F::combMinus, 440, 0.7f, 0.35f, 1.0f, 0.6f).tuned (1).filter (2, F::low, 5000, 0.15f, 0.3f).sub (0, 0.42f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, quarter, dip, true, true).link (lfo1, pos1, 0.6f).link (lfo1, warp1, 0.35f).link (lfo1, cut1, octaves (0.6f)).macro (1, "Teeth", { { warp1, 0.4f } }).macro (2, "Hollow", { { mix1, 0.4f } }).macro (3, "Bite", { { pos1, 0.5f }, { pos2, 0.4f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.04f)
                .fx (E::distortion, { { 0, 0 }, { 1, 18 }, { 2, 25 }, { 3, 8000 }, { 4, -8 } }).fx (E::ott, { { 0, 40 }, { 3, -1 } }),
            Make ("Tin Can Audit").loud (0.95f).wave (1, W::metal, 0.15f, 0.9f).wave (2, W::due, 0.5f, 0.6f).filter (1, F::combMetal, 440, 0.72f, 0.3f, 1.0f, 0.55f).tuned (1).sub (0, 0.45f, 0).env (1, 0.001f, 0.35f, 1, 0.04f).env (2, 0, 0.2f, 0.1f, 0.06f)
                .lfo (1, eighth, snap, true, true).link (lfo1, pos1, 0.75f).link (env2, cut1, octaves (0.9f)).macro (1, "Tin", { { mix1, 0.4f } }).macro (2, "Ring", { { res1, 0.22f } }).macro (3, "Scrape", { { pos1, 0.5f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.03f)
                .fx (E::distortion, { { 0, 2 }, { 1, 14 }, { 2, 35 }, { 3, 10000 }, { 4, -7 } }).fx (E::ott, { { 0, 45 }, { 3, -1 } }).fx (E::clipper, { { 0, 2 }, { 1, -4 } }),
            Make ("Barking Bailiff").loud (1.00f).wave (1, W::throat, 0.1f, 1.0f).warped (1, Warp::sync, 0.1f).wave (2, W::pulse, 0.4f, 0.5f).filter (1, F::combVowel, 300, 0.5f, 0.4f, 0, 0.7f).sub (0, 0.45f, 0).env (1, 0.002f, 0.4f, 1, 0.05f).env (2, 0.03f, 0.16f, 0.05f, 0.08f)
                .link (env2, cut1, 0.75f).link (env2, pos1, 0.6f).link (env2, warp1, 0.25f).macro (1, "Mouth", { { cut1, 0.4f } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Slower", { { decay2, 0.25f } }).macro (4, "Snarl", { { warp1, 0.4f } }).mono (0.05f)
                .fx (E::saturator, { { 0, 14 }, { 1, 2 }, { 3, -6 } }).fx (E::ott, { { 0, 50 }, { 3, -1 } }),
            Make ("Debt Machine").loud (0.92f).wave (1, W::machine, 0.0f, 1.0f).wave (2, W::machine, 0.5f, 0.6f, 12).filter (1, F::low, 3500, 0.25f, 0.45f).sub (0, 0.45f, 0).env (1, 0.002f, 0.4f, 1, 0.04f)
                .lfo (1, half, steps ({ 0.0f, 0.8f, 0.2f, 1.0f, 0.4f, 0.1f, 0.9f, 0.6f }), false, true).link (lfo1, pos1, 0.9f).link (lfo1, cut1, octaves (1.2f)).macro (1, "Tone", { { cut1, octaves (-2.5f) } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Part", { { pos1, 0.5f }, { pos2, 0.5f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.02f)
                .fx (E::bitcrusher, { { 0, 7 }, { 1, 16000 }, { 2, 35 } }).fx (E::distortion, { { 0, 2 }, { 1, 14 }, { 2, 20 }, { 3, 9000 }, { 4, -8 } }).fx (E::ott, { { 0, 40 }, { 3, -1 } }),
            Make ("Grain Default").loud (0.90f).wave (1, W::growl, 0.0f, 1.0f).warped (1, Warp::grain, 0.0f).grains (1, 0.35f, 0.42f).wave (2, W::due, 0.5f, 0.5f).filter (1, F::combPlus, 440, 0.65f, 0.35f, 1.0f, 0.5f).tuned (1).sub (0, 0.45f, 0).env (1, 0.003f, 0.4f, 1, 0.06f)
                .lfo (1, quarter, yoy, true, true).link (lfo1, shift1, 0.35f).link (lfo1, pos1, 0.5f).macro (1, "Shift", { { shift1, 0.3f } }).macro (2, "Motion", { { motion1, 0.5f } }).macro (3, "Index", { { pos1, 0.5f } }).macro (4, "Comb", { { mix1, 0.4f }, { res1, 0.15f } }).mono (0.04f)
                .fx (E::distortion, { { 0, 0 }, { 1, 16 }, { 2, 20 }, { 3, 8500 }, { 4, -7 } }).fx (E::ott, { { 0, 50 }, { 3, -1 } }),
            Make ("Frozen Assets").loud (1.00f).wave (1, W::throat, 0.3f, 1.0f).warped (1, Warp::grain, 0.0f).grains (1, 0.0f, 0.5f).wave (2, W::throat, 0.7f, 0.7f).warped (2, Warp::grain, 0.0f).grains (2, 0.0f, 0.3f).filter (1, F::low, 4500, 0.2f, 0.45f).sub (0, 0.48f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, eighth, falling, true, true).link (lfo1, pos1, 0.65f).link (lfo1, shift1, 0.3f).macro (1, "Tone", { { cut1, octaves (-2.5f) } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Shift", { { shift1, -0.35f }, { shift2, 0.35f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.03f)
                .fx (E::saturator, { { 0, 14 }, { 1, 2 }, { 3, -6 } }).fx (E::ott, { { 0, 45 }, { 3, -1 } }).fx (E::clipper, { { 0, 2 }, { 1, -4 } }),
            Make ("Repo Truck").loud (0.92f).wave (1, W::due, 0.5f, 0.9f).warped (1, Warp::fm, 0.3f).wave (2, W::pulse, 0.5f, 0.6f).filter (1, F::combFlange, 440, 0.6f, 0.4f, 1.0f, 0.65f).tuned (1).filter (2, F::low24, 2500, 0.3f, 0.35f).sub (0, 0.45f, 0).env (1, 0.003f, 0.4f, 1, 0.06f)
                .lfo (1, half, round, true, true).link (lfo1, cut1, octaves (2.2f)).link (lfo1, warp1, 0.3f).macro (1, "Jet", { { cut1, octaves (1.5f) } }).macro (2, "Edge", { { res1, 0.25f }, { mix1, 0.3f } }).macro (3, "Metal", { { warp1, 0.4f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.06f)
                .fx (E::distortion, { { 0, 0 }, { 1, 18 }, { 2, 10 }, { 3, 7000 }, { 4, -8 } }).fx (E::ott, { { 0, 35 }, { 3, -1 } }),
            Make ("Pipe Burst").loud (0.68f).wave (1, W::junk, 0.4f, 0.9f).wave (2, W::due, 0.5f, 0.6f).filter (1, F::combString, 440, 0.75f, 0.4f, 1.0f, 0.65f).tuned (1).sub (0, 0.42f, 0).env (1, 0.001f, 0.35f, 1, 0.06f).env (2, 0, 0.12f, 0, 0.05f)
                .link (env2, cut1, octaves (1)).lfo (1, triplet, chop, true, true).link (lfo1, level1, 0.5f).link (lfo1, pos1, 0.5f).macro (1, "Pipe", { { mix1, 0.33f } }).macro (2, "Damp", { { res1, -0.5f } }).macro (3, "Junk", { { pos1, 0.55f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.02f)
                .fx (E::distortion, { { 0, 1 }, { 1, 12 }, { 2, 15 }, { 3, 8000 }, { 4, -7 } }).fx (E::ott, { { 0, 40 }, { 3, -1 } }),
            Make ("Third Notice").loud (0.90f).wave (1, W::riddim, 0.5f, 1.0f).warped (1, Warp::squeeze, 0.2f).spread (1, 2, 7, 0.25f).filter (1, F::low24, 380, 0.45f, 0.55f).sub (0, 0.5f, 0).env (1, 0.002f, 0.4f, 1, 0.03f)
                .lfo (1, bar, steps ({ 1, 0.1f, 1, 1, 0.1f, 0.7f, 0.1f, 1, 0.1f, 1, 0.4f, 0.1f }), false, true).link (lfo1, cut1, octaves (3.8f)).link (lfo1, warp1, 0.4f).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.4f } }).macro (3, "Shape", { { pos1, 0.4f } }).macro (4, "Double time", { { rate1, 0.125f } }).mono (0.02f)
                .fx (E::distortion, { { 0, 2 }, { 1, 14 }, { 2, 25 }, { 3, 9000 }, { 4, -8 } }).fx (E::ott, { { 0, 45 }, { 3, -1 } }),
            Make ("Sewer Lease").loud (0.95f).wave (1, W::growl, 0.4f, 0.9f).spread (1, 2, 9, 0.3f).wave (2, W::due, 1.0f, 0.55f).warped (2, Warp::fm, 0.25f).filter (1, F::combVowel, 250, 0.55f, 0.35f, 0, 0.75f).filter (2, F::low, 3800, 0.2f, 0.4f).sub (0, 0.45f, 0).env (1, 0.004f, 0.4f, 1, 0.08f)
                .lfo (1, half, round, true, true).lfo (2, bar, wander).link (lfo1, cut1, 0.8f).link (lfo2, pos1, 0.4f).macro (1, "Mouth", { { cut1, 0.4f } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Slime", { { warp2, 0.45f }, { pos1, 0.4f } }).macro (4, "Speed", { { rate1, 0.375f } }).mono (0.08f)
                .fx (E::saturator, { { 0, 12 }, { 1, 3 }, { 3, -6 } }).fx (E::ott, { { 0, 40 }, { 3, -1 } }),
            Make ("Interest Gremlin").loud (1.00f).wave (1, W::yoy, 0.3f, 1.0f, 12).warped (1, Warp::sync, 0.2f).wave (2, W::metal, 0.5f, 0.6f, 12).filter (1, F::combMinus, 440, 0.6f, 0.3f, 1.0f, 0.45f).tuned (1).sub (0, 0.42f, 0).env (1, 0.001f, 0.3f, 1, 0.03f)
                .lfo (1, sixteenth, snap, true, true).lfo (2, half, rising, true, true).link (lfo1, pos1, 0.6f).link (lfo2, warp1, 0.6f).macro (1, "Squeal", { { warp1, 0.5f } }).macro (2, "Hollow", { { mix1, 0.45f } }).macro (3, "Scrape", { { pos2, 0.5f }, { level2, 0.3f } }).macro (4, "Speed", { { rate1, -0.25f } }).mono (0.02f)
                .fx (E::distortion, { { 0, 0 }, { 1, 14 }, { 2, 25 }, { 3, 9500 }, { 4, -7 } }).fx (E::ott, { { 0, 45 }, { 3, -1 } }).fx (E::reverb, { { 0, 0.5f }, { 1, 25 }, { 6, 8 } }),
            Make ("Wage Laser").loud (0.76f).wave (1, W::due, 0.5f, 0.9f).warped (1, Warp::fm, 0.45f).wave (2, W::riddim, 0.7f, 0.6f).filter (1, F::combPlus, 440, 0.8f, 0.3f, 1.0f, 0.6f).tuned (1).sub (0, 0.42f, 0).env (1, 0.001f, 0.35f, 1, 0.04f).env (2, 0, 0.18f, 0, 0.05f)
                .link (env2, cut1, octaves (2.5f)).link (env2, warp1, 0.4f).macro (1, "Zap", { { cut1, octaves (1.2f) } }).macro (2, "Metal", { { warp1, 0.4f } }).macro (3, "Longer", { { decay2, 0.25f } }).macro (4, "Body", { { pos2, 0.3f }, { level2, 0.4f } }).mono (0.03f)
                .fx (E::saturator, { { 0, 10 }, { 1, 2 }, { 3, -5 } }).fx (E::ott, { { 0, 40 }, { 3, -1 } }).fx (E::clipper, { { 0, 2 }, { 1, -4 } }),
            Make ("Comb Over Budget").loud (0.95f).wave (1, W::due, 0.5f, 0.9f).spread (1, 3, 10, 0.4f).wave (2, W::due, 1.0f, 0.55f).filter (1, F::low24, 900, 0.3f, 0.5f).sub (0, 0.45f, 0).env (1, 0.002f, 0.4f, 1, 0.05f)
                .lfo (1, triplet, round, true, true).link (lfo1, cut1, octaves (2.6f)).macro (1, "Tone", { { cut1, octaves (1.8f) } }).macro (2, "Dirt", { { drive1, 0.45f } }).macro (3, "Squelch", { { res1, 0.4f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.05f)
                .fx (E::comb, { { 0, 0 }, { 2, 70 }, { 4, 2 }, { 5, 67 }, { 6, 55 }, { 9, 30 }, { 10, 6 }, { 11, 12 }, { 13, 25 }, { 15, 60 } }).fx (E::distortion, { { 0, 2 }, { 1, 14 }, { 3, 9000 }, { 4, -8 } }).fx (E::ott, { { 0, 45 }, { 3, -1 } }),
            Make ("Foreclosure Lead").loud (0.90f).wave (1, W::riddim, 0.6f, 0.9f, 12).spread (1, 3, 14, 0.6f).wave (2, W::yoy, 0.4f, 0.6f, 12).filter (1, F::low, 5200, 0.2f, 0.4f).sub (0, 0.35f, 0).env (1, 0.002f, 0.4f, 1, 0.07f).env (2, 0, 0.1f, 0, 0.05f)
                .link (env2, pitch1, bend (7)).lfo (1, eighth, dip, true, true).link (lfo1, pos1, 0.5f).link (lfo1, pos2, 0.5f).macro (1, "Tone", { { cut1, octaves (-2.5f) } }).macro (2, "Dirt", { { drive1, 0.5f } }).macro (3, "Shape", { { pos1, 0.4f }, { pos2, 0.5f } }).macro (4, "Speed", { { rate1, 0.25f } }).mono (0.06f)
                .fx (E::distortion, { { 0, 0 }, { 1, 12 }, { 2, 15 }, { 3, 10000 }, { 4, -6 } }).fx (E::ott, { { 0, 40 }, { 3, -1 } }).fx (E::reverb, { { 0, 0.8f }, { 1, 35 }, { 6, 10 } }),
            Make ("Dead Weight Sub").loud (0.92f).wave (1, W::due, 0.0f, 1.0f).filter (1, F::low24, 300, 0.0f, 0.2f).env (1, 0.003f, 0.5f, 1, 0.06f).macro (1, "Tone", { { pos1, 0.4f }, { cut1, octaves (2) } }).macro (2, "Dirt", { { drive1, 0.7f } })
                .macro (3, "Pluck", { { sustain1, -1.0f }, { decay1, -0.1f } }).macro (4, "Edge", { { warp1, 0.35f } }).warped (1, Warp::fm, 0.0f).mono (0.04f).fx (E::saturator, { { 0, 5 }, { 1, 0 }, { 2, 2500 }, { 3, -2 } }).fx (E::limiter, { { 0, 0 }, { 1, -3 } }),
        };
    }
}

std::vector<PatchGroup> makePresets()
{
    return { { "808s and subs", subs() }, { "Basses", basses() }, { "House basses", houseBasses() }, { "Bass house", bassHouse() }, { "Future house and bounce", futureBasses() }, { "Acid", acid() },
             { "Growls and wobbles", growls() }, { "Riddim", riddim() }, { "Leads", leads() }, { "Club stabs and leads", club() }, { "Plucks", plucks() }, { "Keys", keys() },
             { "Bells", bells() }, { "Pads", pads() }, { "Strings and brass", stringsAndBrass() }, { "Arps and rhythms", rhythms() }, { "Risers, hits and noise", effects() } };
}

} // namespace deadbeat
