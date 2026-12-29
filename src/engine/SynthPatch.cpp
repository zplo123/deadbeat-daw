#include "SynthPatch.h"
#include "Comb.h"
#include "Mixer.h"
#include <complex>

namespace deadbeat
{

namespace
{
    const std::array<const char*, source::count> sourceKeys { "e1", "e2", "e3", "l1", "l2", "l3", "l4", "m1", "m2", "m3", "m4", "vel", "wheel" };
    const std::array<const char*, SynthPatch::numParts> partKeys { "osc1", "osc2", "sub", "noise", "filter1", "filter2" };

    std::array<ParamInfo, param::count> makeInfos()
    {
        std::array<ParamInfo, param::count> all;
        const auto fill = [&all] (int first, const juce::String& key, const juce::String& where, std::initializer_list<std::tuple<const char*, const char*, float>> list)
        {
            for (const auto& [k, name, initial] : list)
                all[(size_t) first++] = { key + "." + k, name, where + " " + juce::String (name).toLowerCase(), initial };
        };

        for (int i = 0; i < param::numOscs; ++i)
        {
            const juce::String n (i + 1);
            fill (param::osc (i, 0), "o" + n, "Osc " + n, { { "pos", "Position", 0.0f }, { "warp", "Warp", 0.0f }, { "uni", "Unison", 0.0f }, { "det", "Detune", 0.25f },
                                                             { "wide", "Width", 0.6f }, { "pitch", "Pitch", 0.5f }, { "level", "Level", 0.75f } });
        }
        fill (param::sub, "sub", "Sub", { { "pitch", "Pitch", 0.25f }, { "level", "Level", 0.6f } });
        fill (param::noise, "noise", "Noise", { { "tone", "Tone", 0.5f }, { "level", "Level", 0.25f } });
        for (int i = 0; i < param::numFilters; ++i)
        {
            const juce::String n (i + 1);
            fill (param::filter (i, 0), "f" + n, "Filter " + n, { { "cut", "Cutoff", i == 0 ? 1.0f : 0.3f }, { "res", "Reso", 0.0f }, { "drive", "Drive", 0.0f }, { "key", "Follow", 0.0f }, { "mix", "Mix", 1.0f } });
        }
        for (int i = 0; i < param::numEnvs; ++i)
        {
            const juce::String n (i + 1);
            fill (param::env (i, 0), "e" + n, "Env " + n, { { "a", "Attack", 0.06f }, { "d", "Decay", 0.42f }, { "s", "Sustain", i == 1 ? 0.15f : 0.7f }, { "r", "Release", 0.25f } });
        }
        for (int i = 0; i < param::numLfos; ++i)
        {
            const juce::String n (i + 1);
            fill (param::lfo (i, 0), "l" + n, "LFO " + n, { { "rate", "Rate", 0.5f }, { "fade", "Fade in", 0.0f } });
        }
        for (int i = 0; i < param::numMacros; ++i)
        {
            const auto name = "Macro " + juce::String (i + 1);
            all[(size_t) (param::macros + i)] = { "m" + juce::String (i + 1), name, name, 0.0f };
        }
        for (int i = 0; i < param::numOscs; ++i)
        {
            const juce::String n (i + 1);
            fill (param::grainMotion (i), "o" + n, "Osc " + n, { { "motion", "Motion", 0.5f }, { "shift", "Shift", 0.5f } });
        }
        all[param::glide] = { "glide", "Glide", "Glide", 0.0f };
        all[param::volume] = { "vol", "Volume", "Volume", 0.8f };
        all[param::wheel] = { "wheel", "Mod wheel", "Mod wheel", 0.0f };
        return all;
    }

    float numberFrom (const juce::var& v, float fallback, float low, float high)
    {
        return v.isDouble() || v.isInt() || v.isInt64() ? (float) juce::jlimit ((double) low, (double) high, (double) v) : fallback;
    }

    template <size_t n>
    int choiceFrom (const juce::var& v, const std::array<Choice, n>& choices, int fallback)
    {
        const auto key = v.toString();
        const auto found = std::find_if (choices.begin(), choices.end(), [&] (const Choice& c) { return key == c.key; });
        return found == choices.end() ? fallback : (int) (found - choices.begin());
    }

    juce::var itemOf (const juce::var& list, int index)    { return index < list.size() ? list[index] : juce::var(); }

    // The first three there were. Older projects start from them, so they stay as they are.
    std::vector<SynthPatch> makeFirst()
    {
        using namespace param;
        using Values = std::initializer_list<std::pair<int, float>>;
        const auto make = [] (const char* name, std::array<const char*, numMacros> macroNames, Values values)
        {
            SynthPatch p;
            p.name = name;
            std::copy (macroNames.begin(), macroNames.end(), p.macros.begin());
            for (const auto& [index, value] : values)
                p.values[(size_t) index] = value;
            return p;
        };
        const auto semitones = [] (int n) { return (float) (n + 24) / 48.0f; };
        constexpr auto env = [] (int n) { return source::envs + n - 1; };
        constexpr auto lfo = [] (int n) { return source::lfos + n - 1; };
        constexpr auto macro = [] (int n) { return source::macros + n - 1; };

        auto rent = make ("Rent Money", { "Wobble", "Dirt", "Open", "Snap" },
                          { { osc (0, pos), 0.35f }, { osc (0, param::warp), 0.1f }, { osc (0, unison), 0.2f }, { osc (1, pos), 0.4f }, { osc (1, level), 0.5f }, { sub, semitones (0) },
                            { filter (0, cutoff), 0.38f }, { filter (0, reso), 0.35f }, { filter (0, drive), 0.2f }, { filter (0, follow), 0.5f }, { macros, 0.3f }, { macros + 3, 0.5f },
                            { param::lfo (0, rate), 0.625f }, { param::lfo (1, rate), 0.25f }, { glide, 0.2f }, { volume, 0.95f } });
        rent.on = { true, true, true, false, true, false };
        rent.table = { Wave::due, Wave::fold };
        rent.warp = { Warp::bend, Warp::none };
        rent.mono = true;
        rent.links = { { macro (1), filter (0, cutoff), 0.2f }, { env (2), filter (0, cutoff), 0.25f }, { lfo (2), osc (0, pos), 0.4f }, { macro (2), filter (0, drive), 0.6f },
                       { macro (3), filter (0, cutoff), 0.4f }, { macro (4), param::env (1, decay), -0.25f }, { source::velocity, filter (0, cutoff), 0.1f } };

        auto notice = make ("Final Notice", { "Scream", "Dirt", "Width", "Air" },
                            { { osc (0, pos), 0.5f }, { osc (0, param::warp), 0.25f }, { osc (0, unison), 0.4f }, { osc (0, detune), 0.4f }, { osc (0, width), 0.5f }, { osc (1, pos), 0.5f }, { osc (1, level), 0.45f },
                              { osc (1, pitch), semitones (-12) }, { filter (0, cutoff), 0.72f }, { filter (0, reso), 0.25f }, { filter (0, drive), 0.15f }, { param::env (0, decay), 0.5f },
                              { param::env (1, decay), 0.45f }, { param::lfo (0, rate), 0.625f }, { param::lfo (0, fadeIn), 0.4f }, { glide, 0.18f } });
        notice.on = { true, true, false, false, true, false };
        notice.table = { Wave::pulse, Wave::due };
        notice.warp = { Warp::sync, Warp::none };
        notice.links = { { env (2), osc (0, param::warp), 0.45f }, { lfo (1), osc (0, pitch), 0.1f }, { macro (1), osc (0, param::warp), 0.5f }, { macro (2), filter (0, drive), 0.7f },
                         { macro (3), osc (0, width), 0.5f }, { macro (4), filter (0, cutoff), 0.28f }, { source::wheel, filter (0, reso), 0.4f } };

        auto choir = make ("Broke Choir", { "Mouth", "Breath", "Drift", "Bright" },
                           { { osc (0, pos), 0.15f }, { osc (0, unison), 0.4f }, { osc (0, detune), 0.4f }, { osc (0, width), 0.8f }, { osc (1, pos), 0.6f }, { osc (1, param::warp), 0.2f }, { osc (1, unison), 0.27f },
                             { osc (1, detune), 0.35f }, { osc (0, level), 0.95f }, { osc (1, level), 0.65f }, { volume, 0.95f }, { noise + 1, 0.2f }, { filter (0, cutoff), 0.4f }, { filter (0, reso), 0.35f }, { macros, 0.2f }, { macros + 2, 0.3f },
                             { param::env (0, attack), 0.4f }, { param::env (0, sustain), 0.9f }, { param::env (0, release), 0.5f }, { param::env (2, attack), 0.55f }, { param::lfo (0, rate), 0.125f }, { param::lfo (1, rate), 0.25f } });
        choir.on = { true, true, false, true, true, false };
        choir.table = { Wave::vowel, Wave::due };
        choir.warp = { Warp::none, Warp::fm };
        choir.route = { Route::first, Route::first };
        choir.filter[0] = FilterType::vowel;
        choir.links = { { lfo (1), osc (0, pos), 0.5f }, { lfo (2), osc (1, pos), -0.3f }, { macro (1), filter (0, cutoff), 0.6f }, { macro (2), noise + 1, 0.5f },
                        { env (3), noise + 1, 0.15f }, { macro (3), osc (0, detune), 0.4f }, { macro (4), filter (0, mix), -0.5f } };

        return { rent, notice, choir };
    }
}

float LfoShape::at (float x) const
{
    size_t i = 0;
    while (i + 2 < points.size() && x >= points[i + 1].x)
        ++i;

    const auto& a = points[i];
    const auto& b = points[i + 1];
    const auto width = b.x - a.x;
    auto along = width <= 0.0f ? 1.0f : juce::jlimit (0.0f, 1.0f, (x - a.x) / width);
    if (smooth)
        along = 0.5f - 0.5f * std::cos (along * juce::MathConstants<float>::pi);
    return a.y + (b.y - a.y) * along;
}

std::array<float, param::count> SynthPatch::initialValues()
{
    std::array<float, param::count> v;
    for (int i = 0; i < param::count; ++i)
        v[(size_t) i] = ParamInfo::get (i).initial;
    return v;
}

const std::vector<SynthPatch>& SynthPatch::factory()
{
    static const auto patches = []
    {
        // A plain saw with everything open, as other synths start from
        SynthPatch blank;
        blank.values[(size_t) param::osc (0, param::pos)] = 0.5f;
        std::vector<SynthPatch> all { blank };
        for (const auto& g : groups())
            all.insert (all.end(), g.patches.begin(), g.patches.end());
        return all;
    }();
    return patches;
}

const std::vector<PatchGroup>& SynthPatch::groups()
{
    static const auto all = []
    {
        auto made = makePresets();
        const auto first = makeFirst();
        for (const auto& [patch, group] : { std::pair (0, "Basses"), { 1, "Leads" }, { 2, "Pads" } })
            for (auto& g : made)
                if (g.name == group)
                    g.patches.insert (g.patches.begin(), first[(size_t) patch]);
        return made;
    }();
    return all;
}

const SynthPatch& SynthPatch::factory (const juce::String& name)
{
    const auto& all = factory();
    const auto found = std::find_if (all.begin(), all.end(), [&] (const SynthPatch& p) { return p.name == name; });
    return found != all.end() ? *found : all.front();
}

bool SynthPatch::canLink (int from, int to)
{
    if (from < 0 || from >= source::count || to < 0 || to >= param::count || to == param::wheel)
        return false;

    // Nothing may move its own settings
    if (from < source::lfos)
        return to < param::env (from, 0) || to >= param::env (from + 1, 0);
    if (from < source::macros)
        return to < param::lfo (from - source::lfos, 0) || to >= param::lfo (from - source::lfos + 1, 0);
    return from >= source::velocity || to != param::macros + from - source::macros;
}

bool SynthPatch::link (int from, int to, float amount)
{
    if (! canLink (from, to) || links.size() >= maxLinks
        || std::any_of (links.begin(), links.end(), [=] (const Link& l) { return l.source == from && l.target == to; }))
        return false;

    links.push_back ({ from, to, amount });
    return true;
}

bool SynthPatch::isLinked (int target) const
{
    return std::any_of (links.begin(), links.end(), [=] (const Link& l) { return l.target == target; });
}

juce::String SynthPatch::sourceName (int s) const
{
    return s == source::velocity ? "Velocity" : s == source::wheel ? "Mod wheel"
         : s >= source::macros ? macros[(size_t) (s - source::macros)]
         : s >= source::lfos ? "LFO " + juce::String (s - source::lfos + 1) : "Env " + juce::String (s + 1);
}

juce::var SynthPatch::toVar() const
{
    auto* root = new juce::DynamicObject();
    const auto list = [] (const auto& items, auto&& each)
    {
        juce::Array<juce::var> all;
        for (const auto& item : items)
            all.add (each (item));
        return juce::var (all);
    };

    root->setProperty ("name", name);
    if (label.isNotEmpty())
        root->setProperty ("label", label);
    auto* numbers = new juce::DynamicObject();
    for (int i = 0; i < param::count; ++i)
        numbers->setProperty (ParamInfo::get (i).key, (double) values[(size_t) i]);
    root->setProperty ("values", juce::var (numbers));

    juce::Array<juce::var> parts;
    for (size_t i = 0; i < partKeys.size(); ++i)
        if (on[i])
            parts.add (partKeys[i]);
    root->setProperty ("on", parts);
    root->setProperty ("waves", list (table, [] (int i) { return waveChoices[(size_t) i].key; }));
    if (std::any_of (ownTable.begin(), ownTable.end(), [] (const juce::String& t) { return t.isNotEmpty(); }))
        root->setProperty ("ownWaves", list (ownTable, [] (const juce::String& t) { return t; }));
    root->setProperty ("warps", list (warp, [] (int i) { return warpChoices[(size_t) i].key; }));
    root->setProperty ("routes", list (route, [] (int i) { return routeChoices[(size_t) i].key; }));
    root->setProperty ("filters", list (filter, [] (int i) { return filterChoices[(size_t) i].key; }));
    root->setProperty ("sub", subChoices[(size_t) subShape].key);
    root->setProperty ("noise", noiseChoices[(size_t) noiseType].key);
    root->setProperty ("macros", list (macros, [] (const juce::String& m) { return m; }));
    root->setProperty ("oneNote", mono);
    root->setProperty ("lfos", list (lfos, [&] (const LfoShape& l)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("points", list (l.points, [] (const LfoShape::Point& p) { return juce::Array<juce::var> { (double) p.x, (double) p.y }; }));
        o->setProperty ("smooth", l.smooth);
        o->setProperty ("eachNote", l.perNote);
        return juce::var (o);
    }));
    root->setProperty ("links", list (links, [] (const Link& l)
    {
        return juce::Array<juce::var> { sourceKeys[(size_t) l.source], ParamInfo::get (l.target).key, (double) l.amount };
    }));
    if (! effects.empty())
    {
        root->setProperty ("effects", effectsToVar (effects));
        root->setProperty ("effectsOn", effectsOn);
    }
    return root;
}

void SynthPatch::renewEffects()
{
    for (auto& e : effects)
        e.id = EffectSettings::newId();
}

SynthPatch SynthPatch::fromVar (const juce::var& root)
{
    SynthPatch p;
    if (! root.isObject())
        return p;

    p.name = root["name"].toString().substring (0, 60);
    if (p.name.isEmpty())
        p.name = "Unnamed";
    p.label = root["label"].toString().substring (0, 40);

    for (int i = 0; i < param::count; ++i)
        p.values[(size_t) i] = numberFrom (root["values"][juce::Identifier (ParamInfo::get (i).key)], ParamInfo::get (i).initial, 0.0f, 1.0f);

    if (const auto* parts = root["on"].getArray())
        for (size_t i = 0; i < partKeys.size(); ++i)
            p.on[i] = parts->contains (partKeys[i]);

    for (int i = 0; i < param::numOscs; ++i)
    {
        p.table[(size_t) i] = choiceFrom (itemOf (root["waves"], i), waveChoices, 0);
        p.ownTable[(size_t) i] = itemOf (root["ownWaves"], i).toString().substring (0, 200);
        p.warp[(size_t) i] = choiceFrom (itemOf (root["warps"], i), warpChoices, 0);
        p.route[(size_t) i] = choiceFrom (itemOf (root["routes"], i), routeChoices, 0);
    }
    for (int i = 0; i < param::numFilters; ++i)
        p.filter[(size_t) i] = choiceFrom (itemOf (root["filters"], i), filterChoices, p.filter[(size_t) i]);
    p.subShape = choiceFrom (root["sub"], subChoices, 0);
    p.noiseType = choiceFrom (root["noise"], noiseChoices, 0);
    p.mono = (bool) root["oneNote"];
    p.effects = effectsFromVar (root["effects"]);
    p.effectsOn = ! root["effectsOn"].isBool() || (bool) root["effectsOn"];

    for (int i = 0; i < param::numMacros; ++i)
        if (const auto named = itemOf (root["macros"], i).toString().substring (0, 24); named.isNotEmpty())
            p.macros[(size_t) i] = named;

    for (int i = 0; i < param::numLfos; ++i)
    {
        const auto item = itemOf (root["lfos"], i);
        auto& lfo = p.lfos[(size_t) i];
        if (! item.isObject())
            continue;

        lfo.smooth = (bool) item["smooth"];
        lfo.perNote = (bool) item["eachNote"];
        std::vector<LfoShape::Point> points;
        const auto& list = item["points"];
        for (int n = 0; n < juce::jmin ((int) LfoShape::maxPoints, list.size()); ++n)
        {
            const auto after = points.empty() ? 0.0f : points.back().x;
            points.push_back ({ juce::jmax (after, numberFrom (itemOf (list[n], 0), after, 0.0f, 1.0f)), numberFrom (itemOf (list[n], 1), 0.0f, 0.0f, 1.0f) });
        }
        if (points.size() >= 2)
        {
            points.front().x = 0.0f;
            points.back().x = 1.0f;
            lfo.points = std::move (points);
        }
    }

    const auto& list = root["links"];
    for (int i = 0; i < list.size(); ++i)
    {
        const auto from = itemOf (list[i], 0).toString(), to = itemOf (list[i], 1).toString();
        for (int s = 0; s < source::count; ++s)
            for (int t = 0; t < param::count; ++t)
                if (from == sourceKeys[(size_t) s] && to == ParamInfo::get (t).key)
                    p.link (s, t, numberFrom (itemOf (list[i], 2), 0.3f, -1.0f, 1.0f));
    }
    return p;
}

//==============================================================================
const ParamInfo& ParamInfo::get (int index)
{
    static const auto infos = makeInfos();
    return infos[(size_t) index];
}

juce::String paramName (const SynthPatch& p, int index)
{
    const auto macro = index - param::macros;
    if (index < param::sub && index % param::perOsc == param::pos && p.warp[(size_t) (index / param::perOsc)] == Warp::grain)
        return "Index";
    return macro >= 0 && macro < param::numMacros ? p.macros[(size_t) macro] : ParamInfo::get (index).name;
}

juce::String paramLabel (const SynthPatch& p, int index)
{
    const auto macro = index - param::macros;
    return macro >= 0 && macro < param::numMacros ? p.macros[(size_t) macro] : ParamInfo::get (index).label;
}

juce::String paramText (const SynthPatch& p, int index, float v)
{
    using namespace param;
    const auto percent = juce::String (juce::roundToInt (v * 100.0f)) + "%";
    const auto time = [v]
    {
        const auto s = toSeconds (v);
        return s < 1.0f ? juce::String (juce::roundToInt (s * 1000.0f)) + "ms" : juce::String (s, 1) + "s";
    };

    if (isPitch (index))
    {
        const auto semitones = juce::roundToInt (v * 48.0f - 24.0f);
        return (semitones > 0 ? "+" : "") + juce::String (semitones);
    }
    if (index < sub)
        return index % perOsc == unison ? juce::String (toUnison (v)) : percent;
    if (index >= filters && index < envs && (index - filters) % perFilter == cutoff)
    {
        const auto f = (index - filters) / perFilter, type = p.filter[(size_t) f];
        if (type == FilterType::vowel || type == FilterType::combVowel)
            return std::array { "oo", "oh", "ah", "eh", "ee" }[(size_t) juce::roundToInt (v * 4.0f)];
        if (isTunedComb (type) && p.values[(size_t) filter (f, follow)] > 0.995f)
        {
            // Following the note, what matters is how far it is from it
            const auto semitones = 12.0f * std::log2 (toHz (v) / 261.63f);
            return (semitones > 0.05f ? "+" : "") + juce::String (std::abs (semitones) < 0.05f ? 0.0f : semitones, 1) + "st";
        }
        const auto hz = toHz (v);
        return hz < 1000.0f ? juce::String (juce::roundToInt (hz)) + "Hz" : juce::String (hz / 1000.0f, 1) + "k";
    }
    if (index >= envs && index < lfos)
        return (index - envs) % perEnv == sustain ? percent : time();
    if (index >= lfos && index < macros)
        return (index - lfos) % perLfo == rate ? juce::String (std::array { "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/32" }[(size_t) juce::roundToInt (v * 8.0f)]) : time();
    if (index >= grains)
        return (index - grains) % 2 == 0 ? (v <= 0.0f ? juce::String ("Still") : juce::String (juce::roundToInt (toGrainSpeed (v) * 100.0f)) + "%")
                                         : (v > 0.501f ? "+" : "") + juce::String (juce::roundToInt (v * 48.0f - 24.0f)) + "st";
    if (index == glide)
        return v <= 0.0f ? juce::String ("Off") : time();
    return percent;
}

float linkSemitones (float amount)
{
    const auto size = 24.0f * amount * amount;
    return std::copysign (size < 1.0f ? size : std::round (size), amount);
}

juce::String linkText (const Link& l)
{
    if (! param::isPitch (l.target))
        return (l.amount > 0.0f ? "+" : "") + juce::String (juce::roundToInt (l.amount * 100.0f)) + "%";

    const auto semitones = linkSemitones (l.amount);
    return (source::isLfo (l.source) ? juce::String::charToString (0xb1) : semitones > 0.0f ? "+" : "")
           + juce::String (source::isLfo (l.source) ? std::abs (semitones) : semitones, std::abs (semitones) < 1.0f ? 2 : 0) + "st";
}

float envelopeFall (float x)
{
    constexpr float end = 0.018315639f;   // e^-4
    return (std::exp (-4.0f * x) - end) / (1.0f - end);
}

float filterQ (float reso)    { return 0.6f + reso * reso * 11.0f; }

std::array<float, 3> vowelHz (float cutoff)
{
    // Where a voice resonates when singing oo, oh, ah, eh and ee
    static constexpr float sung[5][3] { { 300, 870, 2240 }, { 460, 900, 2430 }, { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 } };
    const auto place = juce::jlimit (0.0f, 1.0f, cutoff) * 4.0f;
    const auto first = juce::jmin (3, (int) place);
    std::array<float, 3> hz;
    for (size_t i = 0; i < 3; ++i)
        hz[i] = sung[first][i] + (sung[first + 1][i] - sung[first][i]) * (place - (float) first);
    return hz;
}

float filterDb (int type, float cutoff, float reso, float hz)
{
    if (isTunedComb (type))
        return Comb::getDb ((Comb::Kind) (type - FilterType::combPlus), toHz (cutoff), reso, combDamping (type), hz);
    if (type == FilterType::combVowel)                       // drawn as it would be for the C below the middle one
        return filterDb (FilterType::vowel, cutoff, reso, hz) + Comb::getDb (Comb::plus, 130.81f, reso, combDamping (type), hz);

    using Complex = std::complex<float>;
    const auto db = [] (Complex h) { return 20.0f * std::log10 (juce::jmax (1.0e-4f, std::abs (h))); };
    const auto x = hz / toHz (cutoff);
    const Complex s (0.0f, x);
    const auto k = 1.0f / filterQ (reso);
    const auto under = s * s + s * k + 1.0f;

    switch (type)
    {
        case FilterType::low:      return db (1.0f / under);
        case FilterType::low24:    return db (1.0f / under / (s * s + s / 0.8f + 1.0f));
        case FilterType::high:     return db (s * s / under);
        case FilterType::band:     return db (s * k * (1.0f + 1.8f * reso) / under);
        case FilterType::notch:    return db ((s * s + 1.0f) / under);
        case FilterType::comb:
        {
            const auto feedback = 0.4f + reso * 0.55f;
            return db ((1.0f - 0.7f * feedback) / (1.0f - feedback * std::polar (1.0f, -juce::MathConstants<float>::twoPi * x)));
        }
        default:
        {
            Complex sum;
            const auto formants = vowelHz (cutoff);
            constexpr float loud[] { 1.6f, 1.1f, 0.7f };
            for (size_t i = 0; i < 3; ++i)
            {
                const Complex f (0.0f, hz / formants[i]);
                const auto narrow = 1.0f / (4.0f + reso * 10.0f);
                sum += loud[i] * f * narrow / (f * f + f * narrow + 1.0f);
            }
            return db (sum);
        }
    }
}

} // namespace deadbeat
