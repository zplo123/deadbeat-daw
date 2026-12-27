#include "Shaper.h"
#include "ShaperShapes.h"

namespace deadbeat
{

namespace
{
    using namespace shapes;

    // The shapes every kind can use, between two heights that suit it
    std::vector<ShaperInfo::Shape> basics (float low, float high)
    {
        const auto mid = (low + high) * 0.5f;
        return { { "Sine", swell (low, high) },
                 { "Triangle", make ({ { 0.0f, low }, { 0.5f, high }, { 1.0f, low } }) },
                 { "Ramp up", line (low, high) },
                 { "Ramp down", line (high, low) },
                 { "Pluck", line (high, low, -0.7f) },
                 { "Square", steps ({ high, low }) },
                 { "Four steps", steps ({ low, mid, high, mid }) },
                 { "Eight steps", steps ({ low, high, mid, low, high, high, low, mid }) } };
    }

    std::vector<ShaperInfo::Shape> join (std::vector<ShaperInfo::Shape> first, const std::vector<ShaperInfo::Shape>& more)
    {
        first.insert (first.end(), more.begin(), more.end());
        return first;
    }

    juce::String percent (float v)    { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
    juce::String asHz (float hz)      { return hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz"; }

    double number (const juce::var& v, double fallback, double low, double high)
    {
        return v.isDouble() || v.isInt() || v.isInt64() ? juce::jlimit (low, high, (double) v) : fallback;
    }

    juce::var itemOf (const juce::var& list, int i)    { return juce::isPositiveAndBelow (i, list.size()) ? list[i] : juce::var(); }

    int lengthCalled (const juce::String& name, int fallback)
    {
        const auto& all = shaperLengths();
        for (size_t i = 0; i < all.size(); ++i)
            if (name == all[i].name)
                return (int) i;
        return fallback;
    }

    constexpr std::array<const char*, 3> restartKeys { "song", "hits", "kick" };
}

//==============================================================================
double ShaperWave::between (const Point& a, const Point& b, double along)
{
    if (a.bend != 0.0f)
    {
        const auto k = (1.0 + a.bend) / (1.0 - a.bend);
        along = along / (along + k * (1.0 - along));
    }
    if (a.soft && b.soft)      along = along * along * (3.0 - 2.0 * along);
    else if (a.soft)           along = along * along;
    else if (b.soft)           along = along * (2.0 - along);
    return a.y + ((double) b.y - a.y) * along;
}

double ShaperWave::at (double x, size_t& i) const
{
    if (i + 1 >= points.size() || x < points[i].x)
        i = 0;
    while (i + 2 < points.size() && x >= points[i + 1].x)
        ++i;
    const auto &a = points[i], &b = points[i + 1];
    const auto width = (double) b.x - a.x;
    return width <= 0.0 ? b.y : between (a, b, juce::jlimit (0.0, 1.0, (x - a.x) / width));
}

void ShaperWave::sort()
{
    std::stable_sort (points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.x < b.x; });
    for (auto& p : points)
    {
        p.x = juce::jlimit (0.0f, 1.0f, p.x);
        p.y = juce::jlimit (0.0f, 1.0f, p.y);
        p.bend = juce::jlimit (-0.96f, 0.96f, p.bend);
    }
    if (points.empty())
        points.push_back ({ 0.0f, 1.0f });
    if (points.front().x > 0.0f)
        points.insert (points.begin(), { 0.0f, points.front().y });
    if (points.back().x < 1.0f)
        points.push_back ({ 1.0f, points.back().y });
    if (points.size() < 2)
        points.push_back ({ 1.0f, points.back().y });
    points.front().x = 0.0f;
    points.back().x = 1.0f;
    if (points.size() > maxPoints)
        points.erase (points.begin() + (std::ptrdiff_t) maxPoints - 1, points.end() - 1);
}

void ShaperWave::flipAcross()
{
    std::vector<Point> turned;
    for (size_t i = points.size(); i-- > 0;)
    {
        auto p = points[i];
        p.x = 1.0f - p.x;
        p.bend = i > 0 ? -points[i - 1].bend : 0.0f;       // the line before it is now the one after
        turned.push_back (p);
    }
    points = std::move (turned);
}

void ShaperWave::flipOver()
{
    for (auto& p : points)
        p.y = 1.0f - p.y;
}

void ShaperWave::faster()
{
    if (points.size() * 2 > maxPoints)
        return;
    const auto once = points;
    for (auto& p : points)
        p.x *= 0.5f;
    for (auto p : once)
    {
        p.x = 0.5f + p.x * 0.5f;
        if (p.x > 0.5f || p.y != points.back().y || points.back().x < 0.5f)
            points.push_back (p);
        else
        {
            points.back().bend = p.bend;                   // the same place, so one will do
            points.back().soft = points.back().soft && p.soft;
        }
    }
}

void ShaperWave::turn (float by)
{
    by -= std::floor (by);
    if (by < 1.0e-5f || points.size() + 2 > maxPoints)
        return;

    // Cut the line where the new start will be, unless a point is there already
    const auto cut = 1.0f - by;
    const auto isThere = [=] (const Point& p) { return std::abs (p.x - cut) < 1.0e-4f; };
    if (std::none_of (points.begin(), points.end(), isThere))
    {
        const auto height = (float) at (cut);
        auto next = std::find_if (points.begin(), points.end(), [=] (const Point& p) { return p.x > cut; });
        const auto bend = next == points.begin() ? 0.0f : std::prev (next)->bend;
        points.insert (next, { cut, height, bend });
    }
    const auto first = std::find_if (points.begin(), points.end(), isThere);
    const auto last = std::find_if (points.rbegin(), points.rend(), isThere).base() - 1;

    std::vector<Point> turned;
    for (auto p = last; p != points.end(); ++p)
    {
        turned.push_back (*p);
        turned.back().x = p == last ? 0.0f : p->x - cut;
    }
    for (auto p = points.begin(); p <= first; ++p)
    {
        if (p == points.begin() && std::abs (p->y - turned.back().y) < 1.0e-4f)       // the old end and start meet, at the same height
        {
            turned.back().bend = p->bend;
            turned.back().soft = turned.back().soft && p->soft;
            continue;
        }
        turned.push_back (*p);
        turned.back().x = p == first ? 1.0f : p->x + by;
    }
    points = std::move (turned);
    sort();
}

void ShaperWave::stamp (float from, float to, std::vector<Point> inside)
{
    const auto before = (float) at (juce::jmax (0.0, from - 1.0e-5)), after = (float) at (to);
    std::vector<Point> all;
    for (const auto& p : points)
        if (p.x < from - 1.0e-4f)
            all.push_back (p);
    if (from > 1.0e-4f)
        all.push_back ({ from, before });
    for (auto p : inside)
    {
        p.x = from + p.x * (to - from);
        if (all.empty() || std::abs (all.back().x - p.x) > 1.0e-5f || std::abs (all.back().y - p.y) > 1.0e-4f)
            all.push_back (p);
        else
            all.back() = p;
    }
    if (to < 1.0f - 1.0e-4f && std::abs (all.back().y - after) > 1.0e-4f)
        all.push_back ({ to, after });
    for (const auto& p : points)
        if (p.x > to + 1.0e-4f)
            all.push_back (p);
    if (all.size() > maxPoints)
        return;
    points = std::move (all);
    sort();
}

float ShaperWave::getMiddle() const
{
    constexpr int parts = 64;
    auto sum = 0.0;
    size_t near = 0;
    for (int i = 0; i < parts; ++i)
        sum += at ((i + 0.5) / parts, near);
    return (float) (sum / parts);
}

void ShaperWave::shift (float by)
{
    for (auto& p : points)
        p.y = juce::jlimit (0.0f, 1.0f, p.y + by);
}

juce::var ShaperWave::toVar() const
{
    juce::Array<juce::var> list;
    for (const auto& p : points)
        list.add (juce::Array<juce::var> { (double) p.x, (double) p.y, (double) p.bend, p.soft ? 1 : 0 });
    return list;
}

ShaperWave ShaperWave::fromVar (const juce::var& list, const ShaperWave& fallback)
{
    ShaperWave w;
    w.points.clear();
    for (int i = 0; i < juce::jmin ((int) maxPoints, list.size()); ++i)
        w.points.push_back ({ (float) number (itemOf (list[i], 0), 0.0, 0.0, 1.0), (float) number (itemOf (list[i], 1), 0.0, 0.0, 1.0),
                              (float) number (itemOf (list[i], 2), 0.0, -0.96, 0.96), number (itemOf (list[i], 3), 0.0, 0.0, 1.0) > 0.5 });
    if (w.points.size() < 2)
        return fallback;
    w.sort();
    return w;
}

//==============================================================================
const std::vector<ShaperLength>& shaperLengths()
{
    static const std::vector<ShaperLength> all { { "1/128", 0.03125 }, { "1/64", 0.0625 }, { "1/32", 0.125 }, { "1/16 triplet", 1.0 / 6.0 }, { "1/16", 0.25 }, { "1/8 triplet", 1.0 / 3.0 },
        { "1/8", 0.5 }, { "1/4 triplet", 2.0 / 3.0 }, { "1/8 dotted", 0.75 }, { "1/4", 1.0 }, { "1/4 dotted", 1.5 }, { "1/2", 2.0 }, { "1 bar", 4.0 }, { "2 bars", 8.0 },
        { "4 bars", 16.0 }, { "8 bars", 32.0 }, { "16 bars", 64.0 }, { "32 bars", 128.0 } };
    return all;
}

const ShaperInfo& ShaperInfo::get (ShaperKind kind)
{
    using U = EffectParam::Unit;
    static const auto filterHz = [] (float y) { return 20.0f * std::exp2 (10.0f * y); };
    static const auto swirlHz = [] (float y) { return 50.0f * std::exp2 (7.3f * y); };

    static const std::array<ShaperInfo, numShaperKinds> all { {
        { "volume", "Volume", "Ducks, gates and pumps",
            { { "Volume", 1.0f, [] (float y) { return y < 0.001f ? juce::String ("Silent") : juce::String (20.0 * std::log10 (y), 1) + " dB"; } } },
            { { "trim", "Level", -24, 24, 0, 0, U::dB } },
            join ({ { "Sidechain", make ({ { 0.0f, 0.0f }, { 0.06f, 0.0f }, { 0.75f, 1.0f, 0.0f, true }, { 1.0f, 1.0f } }) },
                    { "Short duck", make ({ { 0.0f, 0.0f }, { 0.3f, 1.0f, 0.0f, true }, { 1.0f, 1.0f } }) },
                    { "Long duck", make ({ { 0.0f, 0.0f }, { 0.2f, 0.0f, 0.3f }, { 1.0f, 1.0f } }) },
                    { "Gate in four", gate ("xxxx") },
                    { "Trance gate", gate ("x.xx.xx.x.xx.x.x", 0.75f) },
                    { "Trim", make ({ { 0.0f, 1.0f }, { 0.25f, 1.0f, 0.4f }, { 0.6f, 0.0f }, { 1.0f, 0.0f } }) } }, basics (0.0f, 1.0f)) },
        { "time", "Time", "Stutters, half-time, reverse and tape stops",
            { { "Time", 1.0f, [] (float y) { return y > 0.999f ? juce::String ("Now") : percent (1.0f - y) + " back"; } } },
            { { "range", "Reaches back", 0, 5, 0, 2.5f, U::choice, { "One turn", "1 bar", "2 bars", "4 bars", "10 ms", "20 ms" } },
              { "jumps", "Jumps", 0, 1, 0, 0.5f, U::choice, { "Smooth", "Instant" } } },
            { { "Half-time", line (1.0f, 0.5f) },
              { "Repeat twice", make ({ { 0.0f, 1.0f }, { 0.5f, 1.0f }, { 0.5f, 0.5f }, { 1.0f, 0.5f } }) },
              { "Repeat four", steps ({ 1.0f, 0.75f, 0.5f, 0.25f }) },
              { "Repeat eight", steps ({ 1.0f, 0.875f, 0.75f, 0.625f, 0.5f, 0.375f, 0.25f, 0.125f }) },
              { "End stutter", make ({ { 0.0f, 1.0f }, { 0.75f, 1.0f }, { 0.8125f, 1.0f }, { 0.8125f, 0.9375f }, { 0.875f, 0.9375f }, { 0.875f, 0.875f }, { 0.9375f, 0.875f }, { 0.9375f, 0.8125f }, { 1.0f, 0.8125f } }) },
              { "Reverse", make ({ { 0.0f, 1.0f }, { 0.5f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } }) },
              { "Reverse end", make ({ { 0.0f, 1.0f }, { 0.75f, 1.0f }, { 1.0f, 0.5f } }) },
              { "Tape stop", make ({ { 0.0f, 1.0f }, { 0.5f, 1.0f, 0.0f, true }, { 1.0f, 0.75f } }) },
              { "Scratch", make ({ { 0.0f, 1.0f, 0.0f, true }, { 0.2f, 0.85f, 0.0f, true }, { 0.4f, 0.98f, 0.0f, true }, { 0.6f, 0.8f, 0.0f, true }, { 0.8f, 0.97f, 0.0f, true }, { 1.0f, 0.9f, 0.0f, true } }) },
              { "Normal", flat (1.0f) } } },
        { "filter", "Filter", "Wobbles, sweeps and wahs",
            { { "Cutoff", 1.0f, [] (float y) { return asHz (filterHz (y)); } }, { "Resonance", 0.1f, percent } },
            { { "type", "Type", 0, 6, 1, 3, U::choice, { "Low 12", "Low 24", "High 12", "High 24", "Band", "Notch", "Peak" } },
              { "stereo", "Stereo", -60, 60, 0, 0, U::semitones },
              { "dirt", "Dirt", 0, 30, 0, 12, U::dB } },
            basics (0.25f, 0.85f) },
        { "drive", "Drive", "Distortion that moves with the beat",
            { { "Drive", 0.0f, [] (float y) { return juce::String (y * 36.0f, 1) + " dB"; } } },
            { { "style", "Style", 0, 5, 0, 2.5f, U::choice, { "Warm", "Tube", "Hard", "Octave", "Fold", "Sharp fold" } },
              { "tone", "Tone", -100, 100, 0, 0, U::percent },
              { "output", "Output", -24, 12, 0, -6, U::dB } },
            basics (0.0f, 0.7f) },
        { "crush", "Crush", "Lo-fi, fewer bits and a slower rate",
            { { "Bits", 1.0f, [] (float y) { return y > 0.999f ? juce::String ("All") : juce::String (1.0f + 15.0f * y, 1) + " bits"; } },
              { "Rate", 1.0f, [] (float y) { return y > 0.999f ? juce::String ("Full") : asHz (44100.0f * std::exp2 (-8.0f * (1.0f - y))); } } },
            { { "jitter", "Jitter", 0, 100, 0, 50, U::percent },
              { "soften", "Soften", 0, 100, 0, 50, U::percent } },
            basics (0.15f, 0.75f) },
        { "noise", "Noise", "Hiss, crackle and risers on top",
            { { "Noise", 0.0f, [] (float y) { return y < 0.01f ? juce::String ("Silent") : juce::String (40.0 * std::log10 (y), 1) + " dB"; } } },
            { { "type", "Type", 0, 3, 0, 1.5f, U::choice, { "White", "Pink", "Rumble", "Crackle" } },
              { "low", "Low cut", 20, 8000, 120, 400, U::hz },
              { "high", "High cut", 200, 20000, 16000, 4000, U::hz },
              { "level", "Level", -48, 12, -12, -12, U::dB } },
            basics (0.0f, 0.8f) },
        { "pitch", "Pitch", "Dives, risers and jumps",
            { { "Pitch", 0.5f, [] (float y) { return juce::String (std::abs (y - 0.5f) < 0.002f ? 0.0f : (y - 0.5f) * 48.0f, 1) + " st"; } } },
            { { "grain", "Grain", 15, 120, 50, 50, U::ms } },
            join ({ { "Octave jumps", steps ({ 0.5f, 0.75f, 0.5f, 0.25f }) },
                    { "Fall", make ({ { 0.0f, 0.5f }, { 0.5f, 0.5f, 0.4f }, { 1.0f, 0.0f } }) },
                    { "Rise", line (0.5f, 1.0f) },
                    { "Fifths", steps ({ 0.5f, 0.5f + 7.0f / 48.0f, 0.75f, 0.5f + 7.0f / 48.0f }) },
                    { "Normal", flat (0.5f) } }, basics (0.46f, 0.54f)) },
        { "swirl", "Swirl", "Flanging and phasing",
            { { "Centre", 0.5f, [] (float y) { return asHz (swirlHz (y)); } }, { "Feedback", 0.5f, percent } },
            { { "type", "Type", 0, 1, 0, 0.5f, U::choice, { "Flanger", "Phaser" } },
              { "mode", "Mode", 0, 1, 0, 0.5f, U::choice, { "Rich", "Hollow" } },
              { "stereo", "Stereo", -60, 60, 3, 0, U::semitones } },
            basics (0.2f, 0.8f) },
        { "reverb", "Reverb", "Space only where you want it",
            { { "Send", 1.0f, percent }, { "Volume", 0.5f, [] (float y) { return percent (2.0f * y); } } },
            { { "decay", "Decay", 0.3f, 12, 2.5f, 2.5f, U::seconds },
              { "size", "Size", 0, 100, 60, 50, U::percent },
              { "delay", "Pre-delay", 0, 150, 10, 40, U::ms },
              { "low", "Low cut", 20, 1000, 200, 200, U::hz },
              { "high", "High cut", 1000, 20000, 9000, 5000, U::hz },
              { "width", "Width", 0, 100, 100, 50, U::percent } },
            join ({ { "Last quarter", gate ("...X") }, { "On two and four", gate (".x.x", 0.8f) } }, basics (0.0f, 1.0f)) },
        { "pan", "Pan", "From side to side",
            { { "Pan", 0.5f, [] (float y) { const auto p = juce::roundToInt ((y - 0.5f) * 200.0f); return p == 0 ? juce::String ("Middle") : juce::String (std::abs (p)) + (p > 0 ? "% left" : "% right"); } } },
            { { "keep", "Keep both sides", 0, 1, 1, 0.5f, U::choice, { "No", "Yes" } } },
            basics (0.1f, 0.9f) },
        { "width", "Width", "From mono to extra wide",
            { { "Width", 0.5f, [] (float y) { return percent (2.0f * y); } } },
            { { "gain", "Level", -24, 24, 0, 0, U::dB } },
            basics (0.0f, 0.9f) },
    } };
    return all[(size_t) kind];
}

//==============================================================================
ShaperUnit::ShaperUnit (ShaperKind k) : kind (k)
{
    length = lengthCalled (kind == ShaperKind::volume ? "1/4" : "1 bar", 9);
    const auto& info = ShaperInfo::get (kind);
    for (auto& band : bands)
    {
        band.waves[0] = info.shapes.front().wave;
        if (info.lanes.size() > 1)
            band.waves[1] = flat (info.lanes[1].rest);
        for (size_t i = 0; i < info.knobs.size(); ++i)
            band.knobs[i] = info.knobs[i].initial;
    }
    if (kind == ShaperKind::reverb)
        bands[middle].mix = bands[low].mix = bands[high].mix = 60.0f;
}

double ShaperUnit::getBeats() const    { return shaperLengths()[(size_t) length].beats; }

const ShaperUnit* ShaperSettings::find (ShaperKind k) const
{
    const auto found = std::find_if (units.begin(), units.end(), [k] (const ShaperUnit& u) { return u.kind == k; });
    return found != units.end() ? &*found : nullptr;
}

const ShaperSettings& ShaperRack::get() const
{
    static const ShaperSettings empty;
    return settings != nullptr ? *settings : empty;
}

void ShaperScope::clear()
{
    for (auto& unit : units)
    {
        for (auto* row : { &unit.in, &unit.out })
            for (auto& value : *row)
                value = 0.0f;
        unit.place = -1.0f;
    }
}

juce::var ShaperSettings::toVar() const
{
    juce::Array<juce::var> list;
    for (const auto& u : units)
    {
        const auto& info = ShaperInfo::get (u.kind);
        auto* unit = new juce::DynamicObject();
        unit->setProperty ("kind", info.key);
        unit->setProperty ("on", u.on);
        unit->setProperty ("length", shaperLengths()[(size_t) u.length].name);
        unit->setProperty ("restart", restartKeys[(size_t) u.restart]);
        unit->setProperty ("once", u.once);
        unit->setProperty ("smooth", (double) u.smooth);
        unit->setProperty ("low", (double) u.lowSplit);
        unit->setProperty ("high", (double) u.highSplit);
        unit->setProperty ("solo", u.solo);
        juce::Array<juce::var> bands;
        for (const auto& b : u.bands)
        {
            auto* band = new juce::DynamicObject();
            juce::Array<juce::var> waves;
            for (size_t i = 0; i < info.lanes.size(); ++i)
                waves.add (b.waves[i].toVar());
            band->setProperty ("waves", waves);
            band->setProperty ("mix", (double) b.mix);
            band->setProperty ("follow", (double) b.follow);
            band->setProperty ("attack", (double) b.attack);
            band->setProperty ("release", (double) b.release);
            band->setProperty ("threshold", (double) b.threshold);
            auto* knobs = new juce::DynamicObject();
            for (size_t i = 0; i < info.knobs.size(); ++i)
                knobs->setProperty (info.knobs[i].key, (double) b.knobs[i]);
            band->setProperty ("knobs", juce::var (knobs));
            bands.add (juce::var (band));
        }
        unit->setProperty ("bands", bands);
        list.add (juce::var (unit));
    }
    return list;
}

ShaperSettings ShaperSettings::fromVar (const juce::var& list)
{
    ShaperSettings s;
    for (int n = 0; n < juce::jmin (64, list.size()); ++n)
    {
        const auto& item = list[n];
        for (int k = 0; k < numShaperKinds; ++k)
        {
            const auto& info = ShaperInfo::get ((ShaperKind) k);
            if (item["kind"].toString() != info.key || s.find ((ShaperKind) k) != nullptr)
                continue;

            ShaperUnit u ((ShaperKind) k);
            u.on = ! item["on"].isBool() || (bool) item["on"];
            u.length = lengthCalled (item["length"].toString(), u.length);
            for (size_t r = 0; r < restartKeys.size(); ++r)
                if (item["restart"].toString() == restartKeys[r])
                    u.restart = (int) r;
            u.once = item["once"].isBool() && (bool) item["once"];
            u.smooth = (float) number (item["smooth"], 0.0, 0.0, 100.0);
            u.lowSplit = (float) number (item["low"], ShaperUnit::noLow, ShaperUnit::noLow, 18000.0);
            u.highSplit = (float) number (item["high"], ShaperUnit::noHigh, juce::jmax (40.0, u.lowSplit * 1.1), ShaperUnit::noHigh);
            u.solo = (int) number (item["solo"], -1.0, -1.0, 2.0);
            for (int i = 0; i < 3; ++i)
            {
                const auto from = itemOf (item["bands"], i);
                if (! from.isObject())
                    continue;
                auto& band = u.bands[(size_t) i];
                for (size_t w = 0; w < info.lanes.size(); ++w)
                    band.waves[w] = ShaperWave::fromVar (itemOf (from["waves"], (int) w), band.waves[w]);
                band.mix = (float) number (from["mix"], band.mix, 0.0, 100.0);
                band.follow = (float) number (from["follow"], 0.0, -100.0, 100.0);
                band.attack = (float) number (from["attack"], band.attack, 0.1, 500.0);
                band.release = (float) number (from["release"], band.release, 1.0, 2000.0);
                band.threshold = (float) number (from["threshold"], band.threshold, -60.0, 0.0);
                for (size_t p = 0; p < info.knobs.size(); ++p)
                    band.knobs[p] = (float) number (from["knobs"][juce::Identifier (info.knobs[p].key)], info.knobs[p].initial, info.knobs[p].low, info.knobs[p].high);
            }
            s.units.push_back (std::move (u));
        }
    }
    return s;
}

} // namespace deadbeat
