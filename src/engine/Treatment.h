#pragma once

#include "Song.h"

namespace deadbeat
{

// What's done to a recording before it plays. These make new sounds and never touch the file. They're slow, so call them from a
// background thread. They return null if they're cancelled.
using IsCancelled = std::function<bool()>;

// Takes out steady noise, such as hiss, hum or a fan, after learning it from part of the sound: seconds from and to, or the quietest
// moments if both are 0. The amount runs from 0 to 1.
SamplePtr removeNoise (const SampleData&, double amount, double from, double to, const IsCancelled& = {});

// The same sound at the same pitch, that many times faster
SamplePtr stretch (const SampleData&, double speed, const IsCancelled& = {});

// Everything a clip needs done at this tempo. The keys tell results apart, and are empty when there's nothing to do.
struct Treatment
{
    Treatment (const AudioFile&, double bpm);
    SamplePtr apply (SamplePtr raw, const IsCancelled& = {}) const;                // straight through
    bool isNeeded() const       { return key.isNotEmpty(); }

    AudioFile audio;
    double speed = 1.0;
    juce::String cleanKey, key;                           // after taking the noise out, and after everything
};

} // namespace deadbeat
