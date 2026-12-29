#pragma once

#include "Effects.h"
#include "Song.h"

namespace deadbeat
{

// The mixer's channels: every drum of every drum machine, which play into one channel per machine, then one for each synth
// and audio track, two sends and the master.
namespace tracks
{
    inline constexpr int firstDrums = maxDrums * numPads, firstSynth = firstDrums + maxDrums, firstAudio = firstSynth + maxSynths, firstSend = firstAudio + maxAudio, numSends = 2, master = firstSend + numSends, count = master + 1;
    inline constexpr int maxEffects = 10;
    inline bool isSend (int track)      { return track >= firstSend && track < master; }
    inline bool isSource (int track)    { return track < firstSend; }
    inline bool isPad (int track)       { return track < firstDrums; }
    inline bool canDuck (int track)     { return track >= firstSynth && track < firstSend; }
    inline bool canTakeAudio (int track)        { return track >= firstDrums && track < firstSend; }   // whether an audio clip can be sent there
    inline int getPad (int machine, int pad)    { return machine * numPads + pad; }
    inline int getMachine (int padTrack)        { return firstDrums + padTrack / numPads; }   // the channel a drum plays into
    int getChannel (const Track&);                        // -1 for automation
    juce::String getKey (int track);                      // what a project calls it
    int fromKey (const juce::String&);                    // -1 if there's no such channel
}

struct TrackSettings
{
    static constexpr double minDb = -60.0, maxDb = 6.0;   // the bottom is silence
    static double toDb (float position);                  // how far up the fader, from 0 to 1
    static float toPosition (double db);

    double gainDb = 0.0, pan = 0.0;                       // pan runs from -1 to 1
    std::array<double, tracks::numSends> sendDb { minDb, minDb };
    double duck = 0.0;                                    // sidechain: how far it dips when a kick hits, up to 1 for silence. Only for synths and audio.
    bool mute = false, solo = false;
    std::vector<EffectSettings> effects;                  // top to bottom

    bool operator== (const TrackSettings&) const = default;
};

// A list of effects, as projects and mixer presets keep them
juce::var effectsToVar (const std::vector<EffectSettings>&);
std::vector<EffectSettings> effectsFromVar (const juce::var&);

// The whole mixer, as the project stores it.
struct MixerSettings
{
    std::array<TrackSettings, tracks::count> tracks;
    std::array<bool, tracks::numSends> sends {};          // the ones that have been created. There are none to begin with.

    // What a new project gets: a limiter to stop the master clipping
    static MixerSettings starter();
    bool operator== (const MixerSettings&) const = default;
};

// The mixer as the audio thread sees it. Never changed once made.
struct MixerPlan
{
    struct Slot
    {
        std::shared_ptr<Effect> effect;
        EffectValues values;
        bool on;
        std::uint32_t id;
        bool leaving;             // removed by the user, and fading out
        ShaperRack rack {};
    };

    struct Levels
    {
        float left = 1.0f, right = 1.0f, volume = 1.0f;
        std::array<float, tracks::numSends> sends {};
    };

    struct Track : Levels
    {
        std::vector<Slot> slots;

        // What the levels are made from, in case automation moves one
        double gainDb = 0.0, pan = 0.0;
        std::array<double, tracks::numSends> sendDb {};
        bool heard = true, muted = false;
        float duck = 0.0f;
        std::array<bool, tracks::numSends> reaches {};
        Levels getLevels (double gainDb, double pan, const std::array<double, tracks::numSends>& sendDb) const;
    };

    std::array<Track, tracks::count> tracks;
    std::array<std::vector<Slot>, maxAudio> live;         // each audio track's effects again, for your voice while you hear yourself
};

using MixerPlanPtr = std::shared_ptr<const MixerPlan>;

// Message thread: turns settings into plans, and owns the running effects.
class MixerPlanner
{
public:
    void prepare (double sampleRate);                     // only while audio is stopped
    MixerPlanPtr make (const MixerSettings&);
    MixerPlanPtr dropFinished();                          // a new plan if removed effects have faded out, else null
    void collectGarbage();
    float takeReduction (std::uint32_t effectId);
    std::shared_ptr<const ShaperScope> getScope (std::uint32_t effectId) const;    // null if it isn't a shaper
    std::shared_ptr<const SoundScope> getSound (std::uint32_t effectId) const;     // null if it doesn't show what it hears
    std::shared_ptr<const LoudnessScope> getLoudness (std::uint32_t effectId) const;
    std::shared_ptr<Effect> find (std::uint32_t effectId) const;

private:
    double rate = 48000.0;
    MixerSettings settings;
    std::vector<MixerPlanPtr> kept;                       // newest last
};

// Audio thread: runs the tracks.
class Mixer
{
public:
    static constexpr int maxChunk = 1024;

    void prepare (double sampleRate);
    void setPlan (const MixerPlanPtr&);
    juce::AudioBuffer<float>& getTrack (int track)    { quietFor[(size_t) track] = 0; clean[(size_t) track] = false; return buffers[(size_t) track]; }

    // Automation, until the next clearMoves(). Positions run from 0 to 1.
    void clearMoves();
    void move (const Target&, float position);
    void clear (int numSamples);
    void silence();                                                  // forgets every echo and tail
    void setNote (int track, float note)    { played[(size_t) track] = note; }    // what a synth is playing, for effects that follow it
    void setKey (int notes)    { songKey = notes; }                  // of the song, for Auto-tune
    void hitKick (int machine, int offset);                          // from a drum machine, this far into what's processed next

    // Mixes every track into the master one
    void process (int numSamples, double bpm, double beat = -1.0);   // beat is where the song is, or -1 if it's stopped

    // Your own voice, through a track's effects and volume but without waiting for anything else. Add it to the finished mix.
    // Put it in this buffer before process(), which gives the sends their share.
    juce::AudioBuffer<float>& getLive (int audioTrack)    { liveTrack = audioTrack; return live; }
    const juce::AudioBuffer<float>& getLiveResult() const { return live; }
    int getLiveLatency (int audioTrack) const             { return liveLatency[(size_t) (audioTrack - tracks::firstAudio)]; }

    float getMasterGain() const    { return masterGain; }  // for sounds that skip the mixer but should follow its volume
    int getLatency() const         { return totalLatency; }

    std::array<PeakMeter, tracks::count> meters;

private:
    struct Channel
    {
        juce::SmoothedValue<float> left { 1.0f }, right { 1.0f }, volume { 1.0f };      // the last is for what its drums send
        std::array<juce::SmoothedValue<float>, tracks::numSends> sends;
        juce::SmoothedValue<float> duck;
        StereoDelayLine lineUp;                           // keeps tracks in time with ones whose effects add delay
    };

    struct Move { float volume = -1.0f, pan = -1.0f; std::array<float, tracks::numSends> sends { -1.0f, -1.0f }; bool on = false, wasOn = false; };
    struct EffectMove { std::uint32_t effect; int param; float position; };

    void setLevels (int track, const MixerPlan::Levels&);
    void applyMoves();
    void updateLatency();
    void runEffects (int track, int numSamples, double bpm, double beat);
    void runSlots (const std::vector<MixerPlan::Slot>&, juce::AudioBuffer<float>&, int numSamples, double bpm, double beat, bool skipOff, int late);
    void runLive (int numSamples, double bpm, double beat);
    void makeDip (int numSamples, double bpm);

    MixerPlanPtr plan;
    std::array<Move, tracks::count> moves;
    std::array<EffectMove, 64> effectMoves;
    size_t numEffectMoves = 0;
    std::array<int, tracks::count> quietFor {};           // samples since anything was put on it
    std::array<bool, tracks::count> clean {};             // whether the buffer is known to be empty. Effects write to it even when nothing goes in.
    double rate = 48000.0;
    int songKey = 0xfff;
    std::array<float, tracks::count> played = [] { std::array<float, tracks::count> n {}; n.fill (-1.0f); return n; }();
    float noteNow = -1.0f;
    std::array<Channel, tracks::count> channels;
    std::array<juce::AudioBuffer<float>, tracks::count> buffers;
    StereoDelayLine dryLineUp;                            // the same, for everything that skips the sends
    float masterGain = 1.0f;
    int totalLatency = 0;

    juce::AudioBuffer<float> live;
    int liveTrack = -1;                                   // set for one process() at a time
    juce::SmoothedValue<float> liveLeft, liveRight;
    std::array<int, maxAudio> liveLatency {};

    // The dip every kick makes, which each track takes as much of as it wants
    std::array<int, 128> newKicks {};                     // where kicks start in what's processed next, before any waiting
    size_t numNewKicks = 0;
    std::array<int, 128> kicks {};                        // samples until each one is heard, soonest first
    size_t numKicks = 0;
    std::array<float, maxChunk> dip {};
    bool dipping = false;
    int dipAge = -1, kickDelay = 0;                       // samples since the last kick, or -1 once it's over
    float dipNow = 0.0f, dipFrom = 0.0f;
};

} // namespace deadbeat
