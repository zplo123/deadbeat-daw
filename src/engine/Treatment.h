#pragma once

#include "Song.h"

namespace deadbeat
{

// What's done to a recording before it plays. These make new sounds and never touch the file. They're slow, so call them from a
// background thread. They return null if they're cancelled.
// Takes out steady noise, such as hiss, hum or a fan, after learning it from part of the sound: seconds from and to, or the quietest
// moments if both are 0. The amount runs from 0 to 1.
SamplePtr removeNoise (const SampleData&, double amount, double from, double to, const IsCancelled& = {});

// The same sound at the same pitch, that many times faster. A single voice or drum is done in a different way from music, and if it isn't
// said which it is, it's worked out by listening.
enum class Material { unknown, voice, music };
SamplePtr stretch (const SampleData&, double speed, const IsCancelled& = {}, Material = Material::unknown);

// Everything a clip needs done at this tempo, a step at a time, so changing a later one doesn't do the earlier ones again. The keys tell
// results apart.
struct Treatment
{
    enum class Kind { clean, turn, time, tone };
    struct Step { Kind kind; juce::String key; };

    Treatment (const AudioFile&, double bpm);
    SamplePtr apply (size_t step, SamplePtr from, const IsCancelled& = {}) const;
    SamplePtr apply (SamplePtr raw, const IsCancelled& = {}) const;                // straight through
    bool isNeeded() const                { return ! steps.empty(); }
    juce::String getKey() const          { return steps.empty() ? juce::String() : steps.back().key; }

    AudioFile audio;
    double speed = 1.0;
    std::vector<Step> steps;
};

} // namespace deadbeat
