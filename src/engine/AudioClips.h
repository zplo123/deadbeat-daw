#pragma once

#include "Mixer.h"

namespace deadbeat
{

// Plays the recordings and other long sounds on the playlist, in step with the song. Belongs to the audio thread.
class AudioClips
{
public:
    void prepare (double sampleRate)    { rate = sampleRate; voices = {}; }

    // Call at every step, so sounds start, stop and jump exactly where the song does
    void step (const SongPlan&, int step, bool jumped, double bpm);
    void stop();
    void render (Mixer&, int start, int numSamples);

private:
    struct Voice
    {
        SamplePtr sound;                  // null when it's free
        std::uint32_t clip = 0;
        int anchor = 0, track = 0, side = 0;
        double position = 0.0, increment = 1.0, from = 0.0, to = 0.0;    // it's only heard between those two
        double begins = 0.0, ends = 0.0, fadeIn = 0.0, fadeOut = 0.0;    // where its clip does, and how far each fade goes, in samples of the sound
        float level = 0.0f, gain = 1.0f, wantedGain = 1.0f;
        bool leaving = false, wanted = false;
    };

    std::array<Voice, 48> voices;
    double rate = 48000.0;
};

} // namespace deadbeat
