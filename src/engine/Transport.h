#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace deadbeat
{

// Fraction of a sample by which a grid point may be "early" and still land on that sample.
// It absorbs floating-point error, so a beat is never skipped or played twice.
inline constexpr double gridTolerance = 1.0e-4;

// Calls fn (sampleOffset, gridIndex) for each multiple of gridBeats inside a run of samples.
// Consecutive runs hit every grid point exactly once, whatever the block size.
template <typename Fn>
void forEachGridPoint (double startBeat, double beatsPerSample, int numSamples, double gridBeats, Fn&& fn)
{
    const auto start = startBeat / gridBeats;
    const auto step = beatsPerSample / gridBeats;

    for (auto index = (std::int64_t) std::floor (start - step * (1.0 - gridTolerance)) + 1;; ++index)
    {
        const auto offset = std::max (0.0, std::ceil (((double) index - start) / step - gridTolerance));

        if (offset >= (double) numSamples)
            return;

        fn ((int) offset, index);
    }
}

// Song position in beats. Controls can be called from any thread; process() belongs to the audio thread.
class Transport
{
public:
    static constexpr int beatsPerBar = 4;

    void play()                      { playing = true; }
    void pause()                     { playing = false; }
    void stop()                      { playing = false; seek (0.0); }
    void seek (double target)        { target = std::max (0.0, target); pendingSeek = target; shownBeat = target; }
    void setTempo (double newBpm)    { bpm = newBpm; }
    void setLength (int bars)        { lengthBeats = (double) (bars * beatsPerBar); }
    void setEndless (bool on)        { endless = on; }      // carry on past the end instead of looping

    double getTempo() const          { return bpm; }
    bool isPlaying() const           { return playing; }
    double getBeat() const           { return shownBeat; }
    double getLengthBeats() const    { return lengthBeats; }

    // Calls fn (sampleOffset, numSamples, startBeat, beatsPerSample) for each continuous stretch of
    // song in this block. A block that crosses the end of the song is split where it loops.
    template <typename Fn>
    void process (int numSamples, double sampleRate, Fn&& fn)
    {
        const auto wanted = pendingSeek.exchange (noSeek);

        if (wanted >= 0.0)
            beat = wanted;

        if (playing)
        {
            const auto length = endless ? 1.0e9 : lengthBeats.load();
            const auto perSample = bpm.load() / 60.0 / sampleRate;

            if (beat >= length)
                beat = std::fmod (beat, length);

            for (int offset = 0; offset < numSamples;)
            {
                const auto toEnd = std::max (1.0, std::ceil ((length - beat) / perSample - gridTolerance));
                const auto count = (int) std::min ((double) (numSamples - offset), toEnd);

                fn (offset, count, beat, perSample);

                beat += count * perSample;
                offset += count;

                if (beat >= length - perSample * gridTolerance)
                    beat = std::max (0.0, beat - length);
            }
        }

        if (playing || wanted >= 0.0)
            shownBeat = beat;
    }

private:
    static constexpr double noSeek = -1.0;

    std::atomic<bool> playing { false }, endless { false };
    std::atomic<double> bpm { 84.0 }, lengthBeats { 64.0 }, pendingSeek { noSeek }, shownBeat { 0.0 };
    double beat = 0.0;
};

} // namespace deadbeat
