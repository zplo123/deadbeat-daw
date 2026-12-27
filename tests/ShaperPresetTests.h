#pragma once

#include "ShaperTests.h"

namespace deadbeat
{

// What each of the shaper's presets does to a beat, a bass and some chords
struct ShaperPresetCheck
{
    enum Material { beat, bass, chords, numMaterials };
    static constexpr const char* names[] { "beat", "bass", "chords" };

    // At 120 beats a minute, all peaking around a half
    static Stereo play (Material what, size_t count)
    {
        Stereo s (count);
        juce::Random random (5);
        auto low = 0.0f;
        const auto saw = [] (double hz, size_t i) { const auto p = hz * (double) i / 48000.0; return (float) (2.0 * (p - std::floor (p)) - 1.0); };
        for (size_t i = 0; i < count; ++i)
        {
            auto left = 0.0f, right = 0.0f;
            if (what == beat)
            {
                const auto kick = (double) (i % 24000) / 48000.0, snare = (double) ((i + 24000) % 48000) / 48000.0, hat = (double) (i % 12000) / 48000.0;
                const auto n = random.nextFloat() * 2.0f - 1.0f;
                left = 0.45f * (float) (std::sin (juce::MathConstants<double>::twoPi * (50.0 * kick + 6.0 * (1.0 - std::exp (-kick * 30.0)))) * std::exp (-kick * 9.0))
                     + 0.25f * n * (float) std::exp (-snare * 14.0) + 0.1f * n * (float) std::exp (-hat * 50.0);
                right = left;
            }
            else if (what == bass)
            {
                low += 0.12f * (saw (55.0, i) - low);
                left = right = 0.5f * low;
            }
            else
                for (const auto hz : { 220.0, 261.63, 329.63, 440.0 })
                {
                    left += 0.1f * saw (hz * 0.998, i);
                    right += 0.1f * saw (hz * 1.003, i);
                }
            s.l[i] = left;
            s.r[i] = right;
        }
        return s;
    }

    struct Result { double change = 0.0, moved = 0.0; float peak = 0.0f; bool finite = true; };
    static Result measure (const ShaperSettings& settings, Material what)
    {
        // All of the longest turn, up to eight bars
        auto beats = 8.0;
        for (const auto& u : settings.units)
            beats = juce::jmax (beats, juce::jmin (32.0, u.getBeats()));
        const auto count = (size_t) (beats * 24000.0);
        const auto before = play (what, count);
        auto after = before;
        std::vector<int> kicks;
        for (size_t k = 0; k < count; k += 24000)
            kicks.push_back ((int) k);
        ShaperTests::run (after, settings, 480, true, kicks);

        Result r;
        auto in = 0.0, out = 0.0, apart = 0.0;
        for (size_t i = 0; i < count; ++i)
        {
            const auto a = (double) before.l[i], b = (double) before.r[i], c = (double) after.l[i], d = (double) after.r[i];
            in += a * a + b * b;
            out += c * c + d * d;
            apart += (a - c) * (a - c) + (b - d) * (b - d);
        }
        r.change = 10.0 * std::log10 (out / in + 1.0e-12);
        r.moved = 10.0 * std::log10 (apart / in + 1.0e-12);
        r.peak = after.peak();
        r.finite = after.isFinite();
        return r;
    }
};

struct ShaperPresetTests final : juce::UnitTest
{
    // Every other one in each half
    explicit ShaperPresetTests (int h) : UnitTest (h == 0 ? "Presets1" : "Presets2"), half (h) {}
    const int half;

    void runTest() override
    {
        using Check = ShaperPresetCheck;
        beginTest ("The shaper's presets: sorted, named once, and each one is heard without getting out of hand");
        juce::StringArray names;
        for (const auto& group : ShaperSettings::presets())
        {
            expect (group.presets.size() >= 6, group.name);
            for (const auto& preset : group.presets)
            {
                const juce::String title (preset.name);
                expect (! names.contains (title), title + " is there twice");
                names.add (title);
                if (names.size() % 2 != half)
                    continue;
                const auto s = ShaperSettings::fromPreset (title);
                for (const auto& u : s.units)
                    for (const auto& b : u.bands)
                        for (const auto& w : b.waves)
                        {
                            expect (w.points.size() <= ShaperWave::maxPoints && w.points.front().x == 0.0f && std::abs (w.points.back().x - 1.0f) < 1.0e-4f, title + " has a curve that doesn't fit");
                            for (size_t i = 0; i < w.points.size(); ++i)
                                expect (w.points[i].y >= 0.0f && w.points[i].y <= 1.0f && (i == 0 || w.points[i].x >= w.points[i - 1].x), title + " has a point out of place");
                        }

                auto mostMoved = -100.0;
                for (const auto what : { Check::beat, Check::bass, Check::chords })
                {
                    const auto r = Check::measure (s, what);
                    const auto where = title + " on the " + Check::names[what];
                    expect (r.finite, where);
                    expect (r.peak < 1.2f, where + " reaches " + juce::String (r.peak));
                    expect (r.change < 6.0, where + " is " + juce::String (r.change, 1) + " dB louder");
                    mostMoved = juce::jmax (mostMoved, r.moved);
                }
                expect (mostMoved > -26.0, title + " can hardly be heard");
            }
        }
        expect (names.size() > 95, juce::String (names.size()));
        expect (ShaperSettings::fromPreset ("No such thing").units.empty());
    }
};

// --shapers: how much louder, how different and how high each preset gets, for setting their levels
inline int measureShaperPresets (int part, int parts)
{
    using Check = ShaperPresetCheck;
    auto n = 0;
    for (const auto& group : ShaperSettings::presets())
        for (const auto& preset : group.presets)
        {
            if (n++ % parts != part)
                continue;
            juce::String line;
            line << group.name << "|" << preset.name;
            for (const auto what : { Check::beat, Check::bass, Check::chords })
            {
                const auto r = Check::measure (ShaperSettings::fromPreset (preset.name), what);
                line << "|" << juce::String (r.change, 1) << " " << juce::String (r.moved, 1) << " " << juce::String (r.peak, 2);
            }
            std::cout << line << std::endl;
        }
    return 0;
}

} // namespace deadbeat
