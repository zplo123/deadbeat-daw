#include "Shaper.h"
#include "ShaperShapes.h"

namespace deadbeat
{

namespace
{
    using namespace shapes;
    using K = ShaperKind;
    using U = ShaperUnit;

    // Lengths, in the order of shaperLengths()
    enum Length { x128, x64, x32, x16t, x16, x8t, x8, x4t, x8d, x4, x4d, half, bar, bars2, bars4, bars8, bars16, bars32 };

    // Knobs, in the order of ShaperInfo
    namespace timeKnob   { enum { range, jumps }; }
    namespace cut        { enum { type, stereo, dirt }; enum { low12, low24, high12, high24, band, notch, peak }; }
    namespace dirt       { enum { style, tone, output }; enum { warm, tube, hard, octave, fold, sharp }; }
    namespace lofi       { enum { jitter, soften }; }
    namespace hiss       { enum { type, low, high, level }; enum { white, pink, rumble, crackle }; }
    namespace swirl      { enum { type, mode, stereo }; enum { flanger, phaser }; enum { rich, hollow }; }
    namespace room       { enum { decay, size, delay, low, high, width }; }

    // The height of the filter's curve for a cutoff, of the noise's for a level, and so on
    float hz (float f)          { return std::log2 (f / 20.0f) / 10.0f; }
    float centre (float f)      { return std::log2 (f / 50.0f) / 7.3f; }
    float dB (float v)          { return std::pow (10.0f, v / 20.0f); }
    float drive (float v)       { return v / 36.0f; }
    float bits (float v)        { return (v - 1.0f) / 15.0f; }
    float rate (float f)        { return 1.0f + std::log2 (f / 44100.0f) / 8.0f; }
    float semitones (float v)   { return 0.5f + v / 48.0f; }

    // Builds a preset one shaper at a time. Everything after unit() is about that shaper, in every band until band() names one.
    struct Make
    {
        ShaperSettings s;
        int chosen = -1;

        Make& unit (K kind, int length, const ShaperWave& wave)
        {
            s.units.emplace_back (kind).length = length;
            chosen = -1;
            each ([&] (ShaperBand& b) { b.waves[0] = wave; b.mix = 100.0f; });
            return *this;
        }
        Make& band (int which, const ShaperWave& wave)     { chosen = which; each ([&] (ShaperBand& b) { b.waves[0] = wave; }); return *this; }
        Make& split (float low, float high = U::noHigh)    { s.units.back().lowSplit = low; s.units.back().highSplit = high; return *this; }
        Make& second (const ShaperWave& wave)              { each ([&] (ShaperBand& b) { b.waves[1] = wave; }); return *this; }
        Make& knob (int which, float value)                { each ([&] (ShaperBand& b) { b.knobs[(size_t) which] = value; }); return *this; }
        Make& mix (float percent)                          { each ([&] (ShaperBand& b) { b.mix = percent; }); return *this; }
        Make& smooth (float percent)                       { s.units.back().smooth = percent; return *this; }
        Make& follow (float percent, float from, float attack, float release)
        {
            each ([&] (ShaperBand& b) { b.follow = percent; b.threshold = from; b.attack = attack; b.release = release; });
            return *this;
        }
        Make& on (U::Restart restart)                      { s.units.back().restart = restart; s.units.back().once = true; return *this; }
        operator ShaperSettings() const                    { return s; }

    private:
        template <typename Change>
        void each (Change change)
        {
            auto& bands = s.units.back().bands;
            if (chosen >= 0)
                change (bands[(size_t) chosen]);
            else
                for (auto& b : bands)
                    change (b);
        }
    };

    //==========================================================================
    // For Time: which part of the turn plays when, counted in steps. Going slower or backwards has to stay behind what has played.
    struct Part { float at, length, from, speed = 1.0f; };
    ShaperWave plays (float count, const std::vector<Part>& parts)
    {
        std::vector<Point> points;
        for (const auto& p : parts)
        {
            points.push_back ({ p.at / count, 1.0f - (p.at - p.from) / count });
            points.push_back ({ (p.at + p.length) / count, 1.0f - (p.at + p.length - p.from - p.speed * p.length) / count });
        }
        return make (points);
    }

    // For Time: plays the steps of a bar in another order
    ShaperWave order (const std::vector<int>& from)
    {
        std::vector<Part> parts;
        for (size_t i = 0; i < from.size(); ++i)
            if (! parts.empty() && parts.back().from + parts.back().length == (float) from[i])
                parts.back().length += 1.0f;
            else
                parts.push_back ({ (float) i, 1.0f, (float) from[i] });
        return plays ((float) from.size(), parts);
    }

    // A hit that dies away on each step, as loud as its number from 0 to 9
    ShaperWave hits (const char* levels, float high = 1.0f, float low = 0.0f, float bend = -0.5f, float open = 0.9f)
    {
        std::vector<Point> points;
        const auto count = (float) std::strlen (levels);
        for (int i = 0; levels[i] != 0; ++i)
        {
            const auto from = (float) i / count, to = ((float) i + open) / count, top = low + (high - low) * (float) (levels[i] - '0') / 9.0f;
            points.push_back ({ from, low });
            points.push_back ({ from, top, bend });
            points.push_back ({ to, low });
        }
        points.push_back ({ 1.0f, low });
        return make (points);
    }

    // Steps with the heights spelled out, from 0 to 9
    ShaperWave spelled (const char* levels, float low = 0.0f, float high = 1.0f)
    {
        std::vector<float> heights;
        for (int i = 0; levels[i] != 0; ++i)
            heights.push_back (low + (high - low) * (float) (levels[i] - '0') / 9.0f);
        return steps (heights);
    }

    // A number of swells in one turn, each {how many of the turn's parts it lasts}, for wobbles that change speed
    ShaperWave wobbles (const std::vector<float>& lengths, float low, float high)
    {
        auto total = 0.0f, at = 0.0f;
        for (const auto l : lengths)
            total += l;
        std::vector<Point> points { { 0.0f, low, 0.0f, true } };
        for (const auto l : lengths)
        {
            points.push_back ({ (at + l * 0.5f) / total, high, 0.0f, true });
            points.push_back ({ (at + l) / total, low, 0.0f, true });
            at += l;
        }
        return make (points);
    }

    // Shapes shared by several
    ShaperWave pump()                       { return make ({ { 0.0f, 0.0f }, { 0.06f, 0.0f }, { 0.75f, 1.0f, 0.0f, true }, { 1.0f, 1.0f } }); }
    ShaperWave dip (float to, float back)   { return make ({ { 0.0f, to }, { 0.05f, to }, { back, 1.0f, 0.0f, true }, { 1.0f, 1.0f } }); }
    ShaperWave lastPart (float from, float before, float after)    { return make ({ { 0.0f, before }, { from, before }, { from, after }, { 1.0f, after } }); }

    using Entry = std::pair<ShaperSettings::Preset, ShaperSettings>;
    struct Group { const char* name; std::vector<Entry> all; };

    //==========================================================================
    std::vector<Entry> pumps()
    {
        return {
            { { "Sidechain", "Pumps on every beat" },
              Make().unit (K::volume, x4, pump()) },
            { { "Kick ducking", "Dips when your kick really hits" },
              Make().unit (K::volume, x4, pump()).on (U::onKick) },
            { { "Tight duck", "Just gets out of the kick's way" },
              Make().unit (K::volume, x4, make ({ { 0.0f, 0.0f }, { 0.08f, 0.05f }, { 0.36f, 1.0f, 0.0f, true }, { 1.0f, 1.0f } })).on (U::onKick) },
            { { "Big room pump", "Deep, and slow to come back" },
              Make().unit (K::volume, x4, make ({ { 0.0f, 0.0f }, { 0.12f, 0.0f, 0.35f }, { 0.9f, 1.0f, 0.0f, true }, { 1.0f, 1.0f } })) },
            { { "French pump", "Filter and volume breathe together" },
              Make().unit (K::filter, x4, make ({ { 0.0f, hz (420) }, { 0.7f, hz (15000), 0.0f, true }, { 1.0f, hz (15000) } })).knob (cut::type, cut::low12).second (flat (0.2f))
                    .unit (K::drive, bar, flat (drive (7))).knob (dirt::style, dirt::warm)
                    .unit (K::volume, x4, dip (0.08f, 0.7f)) },
            { { "Lows only", "Ducks the bass and leaves the rest alone" },
              Make().unit (K::volume, x4, flat (1.0f)).split (170).band (U::low, pump()).on (U::onKick) },
            { { "Mix ducking", "Lows dip most, highs least" },
              Make().unit (K::volume, x4, dip (0.45f, 0.5f)).split (160, 4000).band (U::low, dip (0.0f, 0.65f)).band (U::high, dip (0.75f, 0.35f)).on (U::onKick) },
            { { "Off-beat swell", "Rises between the beats" },
              Make().unit (K::volume, x4, make ({ { 0.0f, 0.0f }, { 0.12f, 0.0f, 0.2f }, { 0.62f, 1.0f }, { 0.92f, 1.0f }, { 1.0f, 0.0f } })).smooth (12) },
            { { "Eighth pump", "Twice as busy, half as deep" },
              Make().unit (K::volume, x8, dip (0.25f, 0.8f)) },
            { { "Breathing pad", "Slow and soft, for pads" },
              Make().unit (K::volume, half, make ({ { 0.0f, 0.12f, 0.0f, true }, { 0.72f, 1.0f, 0.0f, true }, { 1.0f, 0.12f, 0.0f, true } })).smooth (25)
                    .unit (K::filter, half, make ({ { 0.0f, hz (700), 0.0f, true }, { 0.72f, hz (9000), 0.0f, true }, { 1.0f, hz (700), 0.0f, true } })).knob (cut::type, cut::low12) },
            { { "Pumping space", "The room breathes, the sound stays put" },
              Make().unit (K::reverb, x4, flat (1.0f)).second (make ({ { 0.0f, 0.0f }, { 0.1f, 0.0f }, { 0.8f, 0.75f, 0.0f, true }, { 1.0f, 0.75f } })).knob (room::decay, 4).knob (room::size, 80).knob (room::low, 300).mix (70) },
        };
    }

    std::vector<Entry> gates()
    {
        return {
            { { "Trance gate", "Chops it into a rhythm" },
              Make().unit (K::volume, bar, gate ("x.xx.xx.x.xx.x.x", 0.75f)).smooth (10) },
            { { "Sixteenths", "Even, tight and steady" },
              Make().unit (K::volume, x4, hits ("9696", 1.0f, 0.0f, 0.25f, 0.72f)).knob (0, 3).smooth (12) },
            { { "Off-beats", "Only the gaps between the beats" },
              Make().unit (K::volume, x4, gate (".x", 0.88f)).smooth (14) },
            { { "Triplet gate", "Three to a beat, rolling" },
              Make().unit (K::volume, x4, hits ("967", 1.0f, 0.0f, 0.25f, 0.78f)).knob (0, 3).smooth (12) },
            { { "Three three two", "The rhythm behind half of pop" },
              Make().unit (K::volume, half, gate ("XXxXXxXx", 0.7f)).smooth (14) },
            { { "Trap chop", "Holds, then a run of quick cuts" },
              Make().unit (K::volume, bar, gate ("XXXx..XxX.x.xxxx", 0.62f)).smooth (12) },
            { { "Swing chop", "Late on every other step" },
              Make().unit (K::volume, x8, make ({ { 0.0f, 1.0f }, { 0.42f, 1.0f }, { 0.42f, 0.0f }, { 0.64f, 0.0f }, { 0.64f, 0.8f }, { 0.93f, 0.8f }, { 0.93f, 0.0f }, { 1.0f, 0.0f } })).smooth (12) },
            { { "Ping gate", "Chopped, and thrown side to side" },
              Make().unit (K::volume, half, hits ("96796976", 1.0f, 0.0f, 0.1f, 0.75f)).knob (0, 4).smooth (12)
                    .unit (K::pan, half, spelled ("90907290", 0.12f, 0.88f)).smooth (14) },
            { { "Melted chords", "A gate that opens a new colour each step" },
              Make().unit (K::filter, bar, spelled ("3725849362748596", hz (450), hz (9000))).knob (cut::type, cut::low24).second (flat (0.35f)).smooth (16)
                    .unit (K::volume, bar, hits ("9079907990799797", 1.0f, 0.0f, 0.2f, 0.85f)).knob (0, 4).smooth (12) },
            { { "Plucked", "Turns anything held into short notes" },
              Make().unit (K::filter, x8, make ({ { 0.0f, hz (9000), -0.75f }, { 0.8f, hz (260) }, { 1.0f, hz (260) } })).knob (cut::type, cut::low24).second (flat (0.25f)).smooth (6)
                    .unit (K::volume, x8, make ({ { 0.0f, 1.0f, -0.55f }, { 0.92f, 0.0f }, { 1.0f, 0.0f } })).knob (0, 4).smooth (8) },
            { { "Fading echoes", "One hit, then three quieter ones" },
              Make().unit (K::volume, half, hits ("9531", 1.0f, 0.0f, -0.2f, 0.9f)).knob (0, 4).smooth (8)
                    .unit (K::reverb, half, steps ({ 1.0f, 0.7f, 0.5f, 0.4f })).knob (room::decay, 1.6f).mix (35) },
            { { "Broken signal", "Drops out like a bad call" },
              Make().unit (K::crush, bars2, spelled ("9992999929929999", bits (3), 1.0f)).second (spelled ("9992999929929999", rate (3500), 1.0f))
                    .unit (K::volume, bars2, gate ("XXXxXX.XxXXx.XxX", 0.55f)).smooth (6) },
        };
    }

    std::vector<Entry> times()
    {
        return {
            { { "Half-time", "Half speed, bar by bar" },
              Make().unit (K::time, bar, line (1.0f, 0.5f)) },
            { { "Long half-time", "Half speed over two bars" },
              Make().unit (K::time, bars2, line (1.0f, 0.5f)) },
            { { "Dark half-time", "Slow, filtered and wide, for trap melodies" },
              Make().unit (K::time, bar, line (1.0f, 0.5f))
                    .unit (K::filter, bar, make ({ { 0.0f, hz (5200), 0.0f, true }, { 0.5f, hz (2200), 0.0f, true }, { 1.0f, hz (5200), 0.0f, true } })).knob (cut::type, cut::low12)
                    .unit (K::width, bar, flat (0.72f)).split (150).band (U::low, flat (0.0f))
                    .unit (K::reverb, bar, flat (0.8f)).knob (room::decay, 3.2f).knob (room::low, 300).knob (room::high, 5000).mix (45) },
            { { "Half-time highs", "Only the top half slows down" },
              Make().unit (K::time, bar, flat (1.0f)).split (250).band (U::middle, line (1.0f, 0.5f)) },
            { { "Stutter", "Repeats at the end of each bar" },
              Make().unit (K::time, bar, plays (16, { { 0, 13, 0 }, { 13, 1, 12 }, { 14, 1, 12 }, { 15, 1, 12 } })) },
            { { "Triplet stutter", "The last beat rolls in triplets" },
              Make().unit (K::time, bar, plays (24, { { 0, 19, 0 }, { 19, 1, 18 }, { 20, 1, 18 }, { 21, 1, 18 }, { 22, 1, 18 }, { 23, 1, 18 } }))
                    .unit (K::volume, bar, make ({ { 0.0f, 1.0f }, { 0.75f, 1.0f }, { 0.75f, 0.55f }, { 1.0f, 1.0f } })) },
            { { "Speeding up", "Repeats that get shorter and shorter" },
              Make().unit (K::time, bar, plays (32, { { 0, 4, 0 }, { 4, 4, 0 }, { 8, 4, 0 }, { 12, 4, 0 }, { 16, 2, 0 }, { 18, 2, 0 }, { 20, 2, 0 }, { 22, 2, 0 },
                                                      { 24, 1, 0 }, { 25, 1, 0 }, { 26, 1, 0 }, { 27, 1, 0 }, { 28, 0.5f, 0 }, { 28.5f, 0.5f, 0 }, { 29, 0.5f, 0 }, { 29.5f, 0.5f, 0 }, { 30, 0.5f, 0 }, { 30.5f, 0.5f, 0 }, { 31, 0.5f, 0 }, { 31.5f, 0.5f, 0 } })) },
            { { "Beat repeat", "Loops the first beat of every bar" },
              Make().unit (K::time, bar, plays (4, { { 0, 1, 0 }, { 1, 1, 0 }, { 2, 1, 0 }, { 3, 1, 0 } })) },
            { { "Remix", "Shuffles the bar into a new beat" },
              Make().unit (K::time, bar, order ({ 0, 1, 2, 3, 0, 1, 6, 7, 2, 3, 0, 1, 4, 5, 4, 4 })) },
            { { "Second-hand loop", "Two bars, with a different ending each time" },
              Make().unit (K::time, bars2, order ({ 0, 1, 2, 3, 4, 5, 2, 2, 8, 9, 0, 1, 4, 4, 4, 4, 16, 17, 18, 19, 16, 17, 22, 23, 8, 9, 18, 18, 20, 20, 20, 20 })) },
            { { "Reverse ending", "The last beat plays backwards" },
              Make().unit (K::time, bar, plays (4, { { 0, 3, 0 }, { 3, 1, 3, -1 } })) },
            { { "Back and forth", "Half a bar forward, then rewound" },
              Make().unit (K::time, bar, plays (4, { { 0, 2, 0 }, { 2, 2, 2, -1 } })) },
            { { "Everything backwards", "Each beat reversed" },
              Make().unit (K::time, x4, plays (1, { { 0, 0.5f, 0, -1 }, { 0.5f, 0.5f, 0.5f, -1 } })) },
            { { "Double time", "Twice as fast, in half-bar pieces" },
              Make().unit (K::time, half, plays (1, { { 0, 0.5f, -0.5f, 2 }, { 0.5f, 0.5f, -0.5f, 2 } })) },
            { { "Glitch fill", "Falls apart on the last two beats" },
              Make().unit (K::time, bar, plays (32, { { 0, 16, 0 }, { 16, 3, 8 }, { 19, 1, 16 }, { 20, 1, 16 }, { 21, 1, 16 }, { 22, 2, 22, -1 }, { 24, 2, 4 }, { 26, 1, 24 }, { 27, 1, 24 },
                                                      { 28, 0.5f, 24 }, { 28.5f, 0.5f, 24 }, { 29, 0.5f, 24 }, { 29.5f, 0.5f, 24 }, { 30, 2, 28, 0.5f } }))
                    .unit (K::crush, bar, lastPart (0.8125f, 1.0f, bits (6))).second (lastPart (0.8125f, 1.0f, rate (9000))) },
        };
    }

    std::vector<Entry> tapes()
    {
        return {
            { { "Tape stop", "Slows to a halt" },
              Make().unit (K::time, bar, make ({ { 0.0f, 1.0f }, { 0.5f, 1.0f, 0.0f, true }, { 1.0f, 0.75f } }))
                    .unit (K::volume, bar, make ({ { 0.0f, 1.0f }, { 0.9f, 1.0f, 0.3f }, { 1.0f, 0.0f } })) },
            { { "Quick brake", "Grinds down on the last beat" },
              Make().unit (K::time, bar, make ({ { 0.0f, 1.0f }, { 0.75f, 1.0f, 0.0f, true }, { 1.0f, 0.875f } }))
                    .unit (K::volume, bar, make ({ { 0.0f, 1.0f }, { 0.94f, 1.0f }, { 1.0f, 0.0f } })) },
            { { "Spin up", "Each bar starts from a standstill" },
              Make().unit (K::time, bar, make ({ { 0.0f, 1.0f }, { 0.25f, 0.875f, 0.0f, true }, { 0.25f, 1.0f }, { 1.0f, 1.0f } })) },
            { { "Scratch", "A hand on the record" },
              Make().unit (K::time, bar, make ({ { 0.0f, 1.0f }, { 0.75f, 1.0f, 0.0f, true }, { 0.8f, 0.92f, 0.0f, true }, { 0.85f, 0.99f, 0.0f, true }, { 0.9f, 0.88f, 0.0f, true }, { 0.95f, 0.98f, 0.0f, true }, { 1.0f, 0.86f, 0.0f, true } }))
                    .unit (K::volume, bar, make ({ { 0.0f, 1.0f }, { 0.796f, 1.0f }, { 0.796f, 0.35f }, { 0.81f, 0.35f }, { 0.81f, 1.0f }, { 0.896f, 1.0f }, { 0.896f, 0.35f }, { 0.91f, 0.35f }, { 0.91f, 1.0f }, { 1.0f, 1.0f } })).smooth (8) },
            { { "Worn tape", "Drifts in and out of tune" },
              Make().unit (K::time, bars2, make ({ { 0.0f, 0.8f, 0.0f, true }, { 0.17f, 0.35f, 0.0f, true }, { 0.31f, 0.7f, 0.0f, true }, { 0.52f, 0.2f, 0.0f, true }, { 0.74f, 0.85f, 0.0f, true }, { 0.88f, 0.45f, 0.0f, true }, { 1.0f, 0.8f, 0.0f, true } })).knob (timeKnob::range, 5)
                    .unit (K::drive, bar, flat (drive (8))).knob (dirt::style, dirt::warm).knob (dirt::output, -4.5f).knob (dirt::tone, -15)
                    .unit (K::filter, bar, flat (hz (9500))).knob (cut::type, cut::low12) },
            { { "Seasick", "A slow, heavy bend for chords" },
              Make().unit (K::time, half, swell (0.05f, 0.95f)).knob (timeKnob::range, 5)
                    .unit (K::reverb, bar, flat (0.7f)).knob (room::decay, 2.8f).knob (room::high, 5000).mix (35) },
            { { "Dusty record", "Crackle, no deep lows, no sparkle" },
              Make().unit (K::noise, bar, flat (0.8f)).knob (hiss::type, hiss::crackle).knob (hiss::low, 300).knob (hiss::high, 9000).knob (hiss::level, -10)
                    .unit (K::time, bar, make ({ { 0.0f, 0.5f, 0.0f, true }, { 0.25f, 0.62f, 0.0f, true }, { 0.75f, 0.38f, 0.0f, true }, { 1.0f, 0.5f, 0.0f, true } })).knob (timeKnob::range, 5)
                    .unit (K::drive, bar, flat (drive (6))).knob (dirt::style, dirt::tube)
                    .unit (K::filter, bar, flat (hz (6500))).knob (cut::type, cut::low12)
                    .unit (K::width, bar, flat (0.3f)) },
        };
    }

    std::vector<Entry> filters()
    {
        return {
            { { "Slow sweep", "Opens and closes over eight bars" },
              Make().unit (K::filter, bars8, swell (hz (350), hz (14000))).knob (cut::type, cut::low24).second (flat (0.25f)) },
            { { "Auto-wah", "Opens as you play louder" },
              Make().unit (K::filter, bar, flat (hz (320))).knob (cut::type, cut::low24).second (flat (0.48f)).follow (55, -40, 8, 170) },
            { { "Funk quack", "A sharper wah, on every hit" },
              Make().unit (K::filter, x8, make ({ { 0.0f, hz (350), 0.0f, true }, { 0.22f, hz (2600), 0.0f, true }, { 1.0f, hz (350), 0.0f, true } })).knob (cut::type, cut::peak).second (flat (0.42f)).mix (55).on (U::onHits) },
            { { "Random steps", "A new tone every sixteenth" },
              Make().unit (K::filter, bar, spelled ("2718281828459045", hz (260), hz (7500))).knob (cut::type, cut::low24).second (flat (0.45f)).smooth (14) },
            { { "Acid run", "Squelches that climb through the bar" },
              Make().unit (K::filter, bar, hits ("4364557456766879", hz (6500), hz (180), -0.45f, 1.0f)).knob (cut::type, cut::low24).knob (cut::dirt, 6).second (line (0.45f, 0.7f)).smooth (6) },
            { { "Talking", "Says something like wow" },
              Make().unit (K::filter, half, make ({ { 0.0f, hz (320), 0.0f, true }, { 0.3f, hz (1100), 0.0f, true }, { 0.55f, hz (700), 0.0f, true }, { 0.8f, hz (2100), 0.0f, true }, { 1.0f, hz (320), 0.0f, true } })).knob (cut::type, cut::band).knob (cut::dirt, 12).second (flat (0.42f)).mix (85)
                    .unit (K::volume, bar, flat (1.0f)).knob (0, 7) },
            { { "Thin out", "Loses its body by the end of the bar" },
              Make().unit (K::filter, bar, make ({ { 0.0f, 0.0f }, { 0.25f, 0.0f, 0.2f }, { 1.0f, hz (1400) } })).knob (cut::type, cut::high12).second (flat (0.2f)) },
            { { "Notch drift", "A hollow spot that wanders" },
              Make().unit (K::filter, bars2, swell (hz (300), hz (5000))).knob (cut::type, cut::notch).knob (cut::stereo, 5).second (flat (0.1f)) },
            { { "Two hands", "Lows and highs swept against each other" },
              Make().unit (K::filter, bar, flat (1.0f)).split (350).knob (cut::type, cut::low24)
                    .band (U::low, swell (hz (90), hz (900))).band (U::middle, make ({ { 0.0f, hz (12000), 0.0f, true }, { 0.5f, hz (900), 0.0f, true }, { 1.0f, hz (12000), 0.0f, true } })).second (flat (0.3f)) },
        };
    }

    std::vector<Entry> basses()
    {
        return {
            { { "Wobble bass", "A filter that growls" },
              Make().unit (K::filter, x4t, swell (hz (120), hz (5200))).knob (cut::type, cut::low24).knob (cut::dirt, 9).second (flat (0.42f)) },
            { { "Changing wobble", "Slow, then triplets, then fast" },
              Make().unit (K::filter, bar, wobbles ({ 3, 3, 1, 1, 1, 0.75f, 0.75f, 0.75f, 0.75f }, hz (110), hz (5500))).knob (cut::type, cut::low24).knob (cut::dirt, 10).second (flat (0.45f)) },
            { { "Riddim chop", "Tight triplets with a bite" },
              Make().unit (K::drive, bar, flat (drive (14))).split (110).band (U::low, flat (0.0f)).band (U::middle, flat (drive (14))).knob (dirt::style, dirt::hard).knob (dirt::output, -2.5f)
                    .unit (K::filter, x8t, make ({ { 0.0f, hz (4200), -0.35f }, { 0.75f, hz (160) }, { 1.0f, hz (160) } })).split (110).knob (cut::type, cut::low24).second (flat (0.4f)).band (U::low, flat (1.0f)).second (flat (0.0f)).smooth (8) },
            { { "Growl", "Folds and vowels, with the sub left clean" },
              Make().unit (K::drive, half, make ({ { 0.0f, drive (6), 0.0f, true }, { 0.5f, drive (17), 0.0f, true }, { 1.0f, drive (6), 0.0f, true } })).split (120).knob (dirt::style, dirt::fold).knob (dirt::output, -7.5f).band (U::low, flat (0.0f))
                    .unit (K::filter, x4, make ({ { 0.0f, hz (380), 0.0f, true }, { 0.45f, hz (2300), 0.0f, true }, { 1.0f, hz (380), 0.0f, true } })).split (120).knob (cut::type, cut::peak).second (flat (0.4f)).mix (45).band (U::low, flat (0.5f)).mix (0)
                    .unit (K::width, bar, flat (0.7f)).split (120).band (U::low, flat (0.0f)) },
            { { "Tearout", "Sharp folds that jump with the beat" },
              Make().unit (K::drive, bar, spelled ("9593959895939769", drive (6), drive (26))).split (120).knob (dirt::style, dirt::sharp).knob (dirt::tone, -20).knob (dirt::output, -2.5f).smooth (8).band (U::low, flat (0.0f))
                    .unit (K::filter, x4, make ({ { 0.0f, hz (9000), -0.4f }, { 0.85f, hz (450) }, { 1.0f, hz (450) } })).split (120).knob (cut::type, cut::low24).second (flat (0.3f)).band (U::low, flat (1.0f)).second (flat (0.0f)) },
            { { "Moving reese", "Phasing on top, steady below" },
              Make().unit (K::swirl, bars2, swell (centre (260), centre (3200))).split (140).knob (swirl::type, swirl::phaser).knob (swirl::stereo, 6).second (flat (0.62f)).band (U::low, flat (0.5f)).mix (0)
                    .unit (K::width, bar, flat (0.75f)).split (140).band (U::low, flat (0.0f)) },
            { { "808 dirt", "Grit you can hear on a phone" },
              Make().unit (K::drive, bar, flat (drive (18))).split (95).knob (dirt::style, dirt::tube).knob (dirt::tone, -25).knob (dirt::output, -2).mix (60).band (U::low, flat (drive (4))).knob (dirt::tone, 0) },
            { { "Big bass", "Mono lows, wide gritty top" },
              Make().unit (K::drive, bar, flat (drive (14))).split (130).knob (dirt::output, -2.5f).mix (60).band (U::low, flat (0.0f))
                    .unit (K::width, bar, flat (0.75f)).split (130).band (U::low, flat (0.0f)) },
            { { "Octave bite", "Adds an octave up on the off-beats" },
              Make().unit (K::drive, x4, make ({ { 0.0f, 0.0f }, { 0.5f, 0.0f }, { 0.5f, drive (16), -0.2f }, { 1.0f, drive (3) } })).split (120).knob (dirt::style, dirt::octave).smooth (12).band (U::low, flat (0.0f)) },
            { { "Bass in pieces", "A chopped bass line from one held note" },
              Make().unit (K::pitch, bar, make ({ { 0.0f, 0.5f }, { 0.75f, 0.5f }, { 0.75f, semitones (-5) }, { 0.875f, semitones (-5) }, { 0.875f, semitones (-2) }, { 1.0f, semitones (-2) } })).knob (0, 70)
                    .unit (K::volume, bar, gate ("XXx.Xx.xXx.XXxXx", 0.7f)).smooth (14) },
        };
    }

    std::vector<Entry> drums()
    {
        return {
            { { "Punch", "Sharper hits, shorter tails" },
              Make().unit (K::volume, x4, make ({ { 0.0f, 1.0f }, { 0.1f, 1.0f, -0.15f }, { 0.75f, 0.42f }, { 1.0f, 0.42f } })).knob (0, 2.5f).on (U::onHits) },
            { { "Tight drums", "Cuts each hit short" },
              Make().unit (K::volume, x8, make ({ { 0.0f, 1.0f }, { 0.35f, 1.0f, 0.1f }, { 0.85f, 0.04f }, { 1.0f, 0.04f } })).on (U::onHits).smooth (6) },
            { { "Snare room", "Space on two and four only" },
              Make().unit (K::reverb, bar, gate (".x.x", 0.6f)).knob (room::decay, 1.3f).knob (room::size, 45).knob (room::low, 350).mix (100) },
            { { "Eighties snare", "A big room, slammed shut" },
              Make().unit (K::reverb, half, gate (".X")).second (make ({ { 0.0f, 0.0f }, { 0.5f, 0.0f }, { 0.5f, 1.0f }, { 0.84f, 0.85f }, { 0.86f, 0.0f }, { 1.0f, 0.0f } })).knob (room::decay, 3).knob (room::size, 70).knob (room::delay, 0).knob (room::low, 300).mix (80) },
            { { "Parallel crush", "Lo-fi dirt tucked under the clean hits" },
              Make().unit (K::drive, bar, flat (drive (20))).knob (dirt::style, dirt::hard).knob (dirt::output, -5).mix (35)
                    .unit (K::crush, bar, flat (bits (7))).second (flat (rate (12000))).knob (lofi::soften, 40).mix (35) },
            { { "Hat bounce", "Highs move left and right" },
              Make().unit (K::pan, half, flat (0.5f)).split (30, 5000).band (U::high, spelled ("28374655", 0.0f, 1.0f)).smooth (16) },
            { { "Hat groove", "Makes stiff hats swing" },
              Make().unit (K::volume, x4, flat (1.0f)).split (30, 5500).band (U::high, spelled ("9486", 0.1f, 1.0f)).smooth (12) },
            { { "Loop breaker", "Rolls and rewinds a drum loop" },
              Make().unit (K::time, bars2, plays (32, { { 0, 12, 0 }, { 12, 1, 12 }, { 13, 1, 12 }, { 14, 0.5f, 12 }, { 14.5f, 0.5f, 12 }, { 15, 0.5f, 12 }, { 15.5f, 0.5f, 12 }, { 16, 8, 16 }, { 24, 2, 24, -1 }, { 26, 2, 16 }, { 28, 1, 28 }, { 29, 1, 28 }, { 30, 2, 28, 0.5f } }))
                    .unit (K::drive, bar, flat (drive (8))).knob (dirt::style, dirt::warm).knob (dirt::output, -2.5f) },
            { { "Mono kick, wide rest", "Keeps the low end solid" },
              Make().unit (K::width, bar, flat (0.62f)).split (150, 6000).band (U::low, flat (0.0f)).band (U::high, flat (0.85f)) },
            { { "Pitched fill", "Drums tumble down on the last beat" },
              Make().unit (K::pitch, bar, make ({ { 0.0f, 0.5f }, { 0.75f, 0.5f }, { 0.75f, semitones (5) }, { 0.8125f, semitones (5) }, { 0.8125f, semitones (0) }, { 0.875f, semitones (0) }, { 0.875f, semitones (-5) }, { 0.9375f, semitones (-5) }, { 0.9375f, semitones (-12) }, { 1.0f, semitones (-12) } })).knob (0, 40)
                    .unit (K::time, bar, plays (16, { { 0, 13, 0 }, { 13, 1, 12 }, { 14, 1, 12 }, { 15, 1, 12 } })) },
        };
    }

    std::vector<Entry> vocals()
    {
        return {
            { { "Reverb throws", "Space on the last beat only" },
              Make().unit (K::reverb, bar, gate ("...X")).knob (room::decay, 3.5f).knob (room::size, 75).knob (room::low, 350).mix (90) },
            { { "Telephone", "Small, nasal and gritty" },
              Make().unit (K::drive, bar, flat (drive (12))).knob (dirt::style, dirt::hard)
                    .unit (K::filter, bar, flat (hz (1250))).knob (cut::type, cut::band).second (flat (0.02f))
                    .unit (K::width, bar, flat (0.0f)).knob (0, 1) },
            { { "Telephone ending", "Clean, then a phone call on the last beat" },
              Make().unit (K::filter, bar, lastPart (0.75f, 0.0f, hz (750))).knob (cut::type, cut::high24).second (flat (0.15f)).smooth (15)
                    .unit (K::drive, bar, lastPart (0.75f, 0.0f, drive (14))).knob (dirt::style, dirt::hard).smooth (15)
                    .unit (K::width, bar, lastPart (0.75f, 0.5f, 0.0f)).smooth (15) },
            { { "Vocal chop", "Cuts and repeats one line into a hook" },
              Make().unit (K::time, bar, order ({ 0, 1, 2, 0, 1, 2, 0, 1, 8, 9, 10, 8, 9, 10, 8, 8 }))
                    .unit (K::volume, bar, gate ("XXxXXxXxXXxXXxxx", 0.8f)).smooth (14)
                    .unit (K::reverb, bar, flat (0.5f)).knob (room::decay, 1.8f).knob (room::low, 350).mix (30) },
            { { "Octave double", "A low twin under your voice" },
              Make().unit (K::pitch, bar, flat (semitones (-12))).knob (0, 60).mix (38)
                    .unit (K::volume, bar, flat (1.0f)).knob (0, 2.5f) },
            { { "Demon drops", "The last beat falls an octave" },
              Make().unit (K::pitch, bar, make ({ { 0.0f, 0.5f }, { 0.75f, 0.5f }, { 0.79f, semitones (-12) }, { 1.0f, semitones (-12) } })).knob (0, 65)
                    .unit (K::reverb, bar, lastPart (0.75f, 0.1f, 1.0f)).knob (room::decay, 2.5f).knob (room::low, 300).mix (45) },
            { { "Space behind", "Reverb that steps back while you sing" },
              Make().unit (K::reverb, bar, flat (1.0f)).knob (room::decay, 3).knob (room::size, 70).knob (room::delay, 35).knob (room::low, 400).knob (room::high, 7000).mix (45).follow (-80, -36, 10, 350)
                    .unit (K::width, bar, flat (0.62f)) },
            { { "Air chops", "Only the breath and sparkle gets cut up" },
              Make().unit (K::volume, x4, flat (1.0f)).split (30, 3200).band (U::high, hits ("9595", 1.0f, 0.08f, 0.2f, 0.7f)).smooth (14) },
            { { "Whisper wide", "Highs spread out, words stay centred" },
              Make().unit (K::width, bar, flat (0.5f)).split (250, 2500).band (U::low, flat (0.1f)).band (U::high, flat (0.95f))
                    .unit (K::noise, bar, flat (0.6f)).knob (hiss::low, 6000).knob (hiss::high, 14000).knob (hiss::level, -26) },
            { { "Stutter hook", "Doubles the last word" },
              Make().unit (K::time, half, plays (8, { { 0, 6, 0 }, { 6, 1, 5 }, { 7, 0.5f, 5 }, { 7.5f, 0.5f, 5 } }))
                    .unit (K::reverb, half, lastPart (0.75f, 0.0f, 0.8f)).knob (room::decay, 2).knob (room::low, 350).mix (40) },
        };
    }

    std::vector<Entry> spaces()
    {
        return {
            { { "Auto-pan", "Side to side" },
              Make().unit (K::pan, half, swell (0.1f, 0.9f)) },
            { { "Slow drift", "Wanders across over four bars" },
              Make().unit (K::pan, bars4, make ({ { 0.0f, 0.5f, 0.0f, true }, { 0.22f, 0.82f, 0.0f, true }, { 0.4f, 0.42f, 0.0f, true }, { 0.68f, 0.15f, 0.0f, true }, { 0.85f, 0.62f, 0.0f, true }, { 1.0f, 0.5f, 0.0f, true } })) },
            { { "Ping-pong", "Hard left and right on each eighth" },
              Make().unit (K::pan, x4, steps ({ 0.9f, 0.1f })).smooth (16) },
            { { "Slow phaser", "Deep, warm and lazy" },
              Make().unit (K::swirl, bars4, swell (centre (250), centre (2600))).knob (swirl::type, swirl::phaser).knob (swirl::stereo, 4).second (flat (0.6f)) },
            { { "Underwater", "Muffled, swaying and wet" },
              Make().unit (K::filter, bars2, swell (hz (420), hz (1100))).knob (cut::type, cut::low24).knob (cut::stereo, 4).second (flat (0.3f))
                    .unit (K::swirl, bar, swell (centre (180), centre (900))).knob (swirl::type, swirl::phaser).second (flat (0.4f)).mix (70)
                    .unit (K::reverb, bar, flat (0.8f)).knob (room::decay, 3.5f).knob (room::high, 3000).mix (50) },
            { { "Jet flanger", "The classic plane overhead" },
              Make().unit (K::swirl, bars4, make ({ { 0.0f, centre (4500), 0.0f, true }, { 0.5f, centre (260), 0.0f, true }, { 1.0f, centre (4500), 0.0f, true } })).knob (swirl::type, swirl::flanger).knob (swirl::stereo, 2).second (flat (0.55f)).mix (85) },
            { { "Metal steps", "A ringing new pitch each eighth" },
              Make().unit (K::swirl, bar, spelled ("35274961", centre (180), centre (1800))).knob (swirl::type, swirl::flanger).knob (swirl::stereo, 0).second (flat (0.85f)).smooth (12).mix (65) },
            { { "Dream wash", "A huge room that swells in" },
              Make().unit (K::reverb, bar, flat (1.0f)).second (make ({ { 0.0f, 0.15f, 0.0f, true }, { 0.7f, 0.8f, 0.0f, true }, { 1.0f, 0.15f, 0.0f, true } })).knob (room::decay, 7).knob (room::size, 95).knob (room::low, 300).knob (room::high, 7000).mix (52)
                    .unit (K::width, bar, flat (0.7f)) },
            { { "Opening up", "Mono to wide, every two bars" },
              Make().unit (K::width, bars2, make ({ { 0.0f, 0.0f }, { 0.75f, 0.8f, 0.0f, true }, { 1.0f, 0.8f } })) },
            { { "Wide top, solid bottom", "Safe stereo for a whole mix" },
              Make().unit (K::width, bar, flat (0.6f)).split (140, 4500).band (U::low, flat (0.0f)).band (U::high, flat (0.72f)) },
        };
    }

    std::vector<Entry> builds()
    {
        return {
            { { "Riser", "Builds over four bars" },
              Make().unit (K::filter, bars4, line (0.0f, 0.65f, 0.3f)).knob (cut::type, cut::high12)
                    .unit (K::noise, bars4, line (0.0f, 0.8f, 0.4f))
                    .unit (K::reverb, bars4, line (0.25f, 0.85f)).knob (room::decay, 5).mix (60) },
            { { "Long riser", "Eight bars, climbing in pitch at the end" },
              Make().unit (K::pitch, bars8, make ({ { 0.0f, 0.5f }, { 0.75f, 0.5f, 0.3f }, { 1.0f, semitones (12) } })).knob (0, 60)
                    .unit (K::filter, bars8, line (0.0f, hz (900), 0.45f)).knob (cut::type, cut::high12).second (flat (0.2f))
                    .unit (K::noise, bars8, line (0.0f, 0.85f, 0.5f)).knob (hiss::low, 800)
                    .unit (K::reverb, bars8, line (0.1f, 1.0f)).knob (room::decay, 5).mix (50) },
            { { "Snare roll", "Quarters, eighths, sixteenths, then a blur" },
              Make().unit (K::time, bars4, plays (128, [] { std::vector<Part> all;
                        for (const auto& [from, to, size] : std::vector<std::array<float, 3>> { { 0, 32, 8 }, { 32, 64, 8 }, { 64, 96, 4 }, { 96, 112, 2 }, { 112, 128, 1 } })
                            for (auto at = from; at < to; at += size)
                                all.push_back ({ at, size, from });
                        return all; }()))
                    .unit (K::filter, bars4, line (0.0f, hz (600), 0.4f)).knob (cut::type, cut::high12)
                    .unit (K::volume, bars4, line (0.55f, 1.0f)) },
            { { "Faster and faster", "A gate that speeds up over two bars" },
              Make().unit (K::volume, bars2, make ([] { std::vector<Point> p;
                        for (const auto& [from, to, size] : std::vector<std::array<float, 3>> { { 0, 8, 2 }, { 8, 16, 1 }, { 16, 24, 0.5f }, { 24, 28, 0.25f } })
                            for (auto at = from; at < to; at += size * 2)
                                for (const auto& q : { Point { at, 1.0f }, Point { at + size * 1.2f, 1.0f }, Point { at + size * 1.2f, 0.0f }, Point { at + size * 2, 0.0f } })
                                    p.push_back ({ q.x / 32.0f, q.y });
                        p.push_back ({ 28.0f / 32.0f, 1.0f });
                        p.push_back ({ 1.0f, 1.0f });
                        return p; }())).smooth (14)
                    .unit (K::filter, bars2, line (hz (700), 1.0f, 0.2f)).knob (cut::type, cut::low24).second (flat (0.3f)) },
            { { "Drop the last beat", "Silence before the drop" },
              Make().unit (K::reverb, bars4, make ({ { 0.0f, 0.0f }, { 0.9f, 0.0f }, { 0.9375f, 1.0f }, { 1.0f, 0.0f } })).knob (room::decay, 3).knob (room::low, 300).mix (60)
                    .unit (K::volume, bars4, make ({ { 0.0f, 1.0f }, { 0.9375f, 1.0f }, { 0.9375f, 0.0f }, { 1.0f, 0.0f } })).smooth (20) },
            { { "Drain", "Everything sinks under water, then snaps back" },
              Make().unit (K::filter, bars4, make ({ { 0.0f, 1.0f }, { 0.5f, 1.0f, 0.15f }, { 1.0f, hz (180) } })).knob (cut::type, cut::low24).second (flat (0.25f))
                    .unit (K::width, bars4, make ({ { 0.0f, 0.5f }, { 0.5f, 0.5f }, { 1.0f, 0.0f } })) },
            { { "Downlifter", "Falls away over two bars" },
              Make().unit (K::pitch, bars2, line (0.5f, semitones (-24), 0.2f)).knob (0, 70)
                    .unit (K::noise, bars2, line (0.75f, 0.0f, -0.3f)).knob (hiss::low, 300).knob (hiss::high, 8000)
                    .unit (K::filter, bars2, line (1.0f, hz (300))).knob (cut::type, cut::low24)
                    .unit (K::reverb, bars2, flat (0.8f)).knob (room::decay, 5).mix (50) },
            { { "Siren climb", "Pitch swings wider as it rises" },
              Make().unit (K::pitch, bars2, make ([] { std::vector<Point> p { { 0.0f, 0.5f, 0.0f, true } };
                        for (int i = 1; i < 16; ++i)
                            p.push_back ({ (float) i / 16.0f, semitones ((i % 2 == 0 ? -0.25f : 1.0f) * (float) i * 0.75f), 0.0f, true });
                        p.push_back ({ 1.0f, 0.5f, 0.0f, true });
                        return p; }())).knob (0, 50)
                    .unit (K::reverb, bars2, line (0.3f, 1.0f)).knob (room::decay, 4).mix (45) },
        };
    }

    std::vector<Entry> lofis()
    {
        return {
            { { "Lo-fi", "Crushed, narrow and warm" },
              Make().unit (K::crush, bar, flat (0.55f)).second (flat (0.72f)).knob (lofi::soften, 50)
                    .unit (K::width, bar, flat (0.2f))
                    .unit (K::drive, bar, flat (drive (7))).knob (dirt::output, -2.5f) },
            { { "Cassette", "Hiss, sway and rounded highs" },
              Make().unit (K::noise, bar, flat (0.7f)).knob (hiss::type, hiss::pink).knob (hiss::low, 900).knob (hiss::high, 9000).knob (hiss::level, -26)
                    .unit (K::time, bar, make ({ { 0.0f, 0.6f, 0.0f, true }, { 0.3f, 0.4f, 0.0f, true }, { 0.55f, 0.65f, 0.0f, true }, { 0.8f, 0.38f, 0.0f, true }, { 1.0f, 0.6f, 0.0f, true } })).knob (timeKnob::range, 4)
                    .unit (K::drive, bar, flat (drive (9))).knob (dirt::style, dirt::warm).knob (dirt::output, -3.5f)
                    .unit (K::filter, bar, flat (hz (8000))).knob (cut::type, cut::low12) },
            { { "Game console", "Four bits and proud" },
              Make().unit (K::crush, bar, flat (bits (4))).second (flat (rate (11000))).knob (lofi::soften, 15) },
            { { "Bit steps", "A new sample rate every step" },
              Make().unit (K::crush, bar, flat (bits (10))).second (spelled ("9537482695316284", rate (1400), 0.98f)).knob (lofi::soften, 30).smooth (6) },
            { { "Melting", "Clean at the start, dust by the end" },
              Make().unit (K::crush, bars2, line (bits (12), bits (3), 0.2f)).second (line (0.99f, rate (2200))).knob (lofi::soften, 35) },
            { { "Broken speaker", "Rattles when it gets loud" },
              Make().unit (K::drive, bar, flat (drive (3))).knob (dirt::style, dirt::sharp).follow (55, -30, 2, 90)
                    .unit (K::filter, bar, flat (hz (850))).knob (cut::type, cut::peak).second (flat (0.15f)).mix (50)
                    .unit (K::width, bar, flat (0.1f)).knob (0, -4) },
            { { "Bad radio", "Static between the stations" },
              Make().unit (K::filter, bars2, make ({ { 0.0f, hz (1100) }, { 0.4f, hz (1100), 0.0f, true }, { 0.5f, hz (2600), 0.0f, true }, { 0.6f, hz (1000), 0.0f, true }, { 1.0f, hz (1100) } })).knob (cut::type, cut::band).second (flat (0.05f))
                    .unit (K::noise, bars2, make ({ { 0.0f, 0.35f }, { 0.4f, 0.35f }, { 0.5f, 0.95f, 0.0f, true }, { 0.6f, 0.35f }, { 1.0f, 0.35f } })).knob (hiss::low, 500).knob (hiss::high, 6000).knob (hiss::level, -14)
                    .unit (K::width, bar, flat (0.0f)).knob (0, 6.5f) },
        };
    }

    const std::vector<Group>& everything()
    {
        static const std::vector<Group> all { { "Pumps and ducks", pumps() }, { "Gates and rhythms", gates() }, { "Half-time and stutters", times() }, { "Tape and vinyl", tapes() },
                                              { "Filter movement", filters() }, { "Bass", basses() }, { "Drums", drums() }, { "Vocals", vocals() },
                                              { "Space and width", spaces() }, { "Builds and drops", builds() }, { "Lo-fi and broken", lofis() } };
        return all;
    }
}

//==============================================================================
const std::vector<ShaperSettings::PresetGroup>& ShaperSettings::presets()
{
    static const std::vector<PresetGroup> all = []
    {
        std::vector<PresetGroup> groups;
        for (const auto& g : everything())
        {
            auto& group = groups.emplace_back (PresetGroup { g.name, {} });
            for (const auto& [preset, settings] : g.all)
                group.presets.push_back (preset);
        }
        return groups;
    }();
    return all;
}

ShaperSettings ShaperSettings::fromPreset (const juce::String& name)
{
    for (const auto& group : everything())
        for (const auto& [preset, settings] : group.all)
            if (name == preset.name)
                return settings;
    return {};
}

} // namespace deadbeat
