#pragma once

#include "Project.h"

namespace deadbeat
{

// Everything needed to play a song without the app
struct ExportJob
{
    Project project;
    std::array<KitPtr, maxDrums> kits;
    SongPlanPtr plan;
    double sampleRate = 48000.0;
    int from = 0, to = -1;                                // steps, or -1 for the end of the song
    bool isPart = false;                                  // to go back into the song: never clipped, whatever its level
};

// Only these clips, which all play through one channel, as they sound before that channel's own effects and volume. Played back through it,
// they sound the same. The kits, plan and sample rate are left to fill in.
ExportJob makePart (const Project&, const std::set<std::uint32_t>& clips, int channel);

// Plays the song from start to end as fast as it can, then until its echoes have died away, into a WAV file.
// Call from a background thread. Progress runs from 0 to 1, and returning false cancels, which leaves no file behind.
juce::Result exportSong (const ExportJob&, const juce::File&, const std::function<bool (double progress)>& onProgress, double* secondsHeard = nullptr);

} // namespace deadbeat
