#pragma once

#include "AudioClips.h"
#include "LatencyTest.h"
#include "Mixer.h"
#include "Recording.h"
#include "Song.h"
#include "Synth.h"
#include "Transport.h"
#include <juce_audio_devices/juce_audio_devices.h>

namespace deadbeat
{

// Passes a slow, signed outline of the output to the header's heartbeat line.
class ScopeFeed
{
public:
    static constexpr int samplesPerPoint = 512;

    void push (const float* samples, int numSamples);
    int pull (float* destination, int maxPoints);

private:
    juce::AbstractFifo fifo { 1024 };
    std::array<float, 1024> points {};
    float extreme = 0.0f;
    int counted = 0;
};

// A copy of the finished sound for the stream mirror, without the metronome or anything else only you should hear.
class StreamFeed
{
public:
    static constexpr int size = 1 << 15;

    void push (const float* left, const float* right, int numSamples);   // audio thread
    int getNumReady() const                     { return fifo.getNumReady(); }
    void read (float* left, float* right, int numSamples);               // the mirror's thread; no more than are ready
    void skip (int numSamples)                  { fifo.finishedRead (juce::jmin (numSamples, fifo.getNumReady())); }

    std::atomic<bool> wanted { false };
    std::atomic<double> rate { 48000.0 };
    std::atomic<int> blockSize { 512 };

private:
    juce::AbstractFifo fifo { size };
    std::array<std::array<float, size>, 2> samples {};
};

// Something played by hand, on a MIDI keyboard or on screen.
struct KeyEvent
{
    enum class Type { down, up, allUp, pedal, bend, wheel };
    Type type;
    int synth = 0, pitch = 0;
    float value = 0.0f;       // volume as a percentage, semitones, or 0 to 1
};

// Everything that makes sound. It doesn't know about the UI, and render() works without a sound card.
class Engine final : public juce::AudioIODeviceCallback
{
public:
    Transport transport;
    std::atomic<bool> metronomeOn { true };
    std::atomic<bool> hearInput { false };

    std::array<PeakMeter, 2> inputMeters, outputMeters;
    ScopeFeed scope;
    StreamFeed stream;
    std::atomic<int> inputTrack { tracks::firstAudio };   // the mixer channel you hear the input through
    std::atomic<int> inputSide { 0 };    // 1 or 2 uses only the left or right input, for both sides

    float takeTrackPeak (int track)                { return mixer.meters[(size_t) track].take(); }
    float takeReduction (std::uint32_t effectId)   { return planner.takeReduction (effectId); }
    std::shared_ptr<const ShaperScope> getScope (std::uint32_t effectId) const    { return planner.getScope (effectId); }
    std::shared_ptr<const SoundScope> getSound (std::uint32_t effectId) const     { return planner.getSound (effectId); }
    std::shared_ptr<const LoudnessScope> getLoudness (std::uint32_t effectId) const    { return planner.getLoudness (effectId); }

    // Swaps in new drum sounds. Call from the message thread, like the ones below.
    void setKit (int machine, KitPtr);
    void setSong (SongPlanPtr);
    void setMixer (const MixerSettings&);
    void setSynth (int index, const SynthPatch&);

    // Plays a sound outside the song, for auditioning. The stream mirror won't carry it.
    void audition (SamplePtr, const PadSettings&);
    void stopAudition();

    // Fades everything out in a moment, whatever it is: held keys, echoes and all
    void silence()    { silenceWanted = true; }

    // The same for notes on the piano roll, with one of the synths' sounds. Up to maxChord of them sound together.
    static constexpr int maxChord = 8;
    void auditionNotes (int synth, const std::vector<int>& pitches, int volume);

    // Plays a synth by hand, through its mixer track. Can be called from any thread.
    void press (const KeyEvent&);
    void holdKey (int synth, int pitch, int volume);     // instead of any others; lasts until releaseKeys()
    void releaseKeys();

    // Counts in a bar, then plays from a beat while writing the input to a file
    void startRecording (std::shared_ptr<Recording>, double beat, bool countIn);
    void stopRecording();                                // and stops playing. The caller finishes the file.
    int getCountIn() const         { return countShown; }    // beats left before it starts, or 0
    bool isRecording() const       { return recordingNow; }
    int getTimesOpened() const     { return timesOpened; }   // counts every time the audio device starts
    int getLatency() const         { return latencyShown; }  // samples between a note being played and coming out
    int getLiveLatency() const     { return liveShown; }     // and between your voice coming in and going out, which doesn't wait for the song
    // Plays the test instead of everything else until it's done. Null stops it.
    void setLatencyTest (std::shared_ptr<LatencyTest>);
    const SynthScope& getSynthScope (int index) const    { return synths[(size_t) index].scope; }

    // Frees kits and samples the audio thread has finished with. Call every so often.
    void collectGarbage();

    void prepare (double newSampleRate);
    void render (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples);

    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                           float* const* outputs, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

private:
    static constexpr int maxChunk = Mixer::maxChunk;

    struct Click
    {
        void start (bool accent, double sampleRate);
        float next();

        double phase = 0.0, increment = 0.0;
        float level = 0.0f, decay = 0.0f;
    };

    void publish (MixerPlanPtr);
    void takeMessages();
    void playKeys();
    void moveKnobs();
    void addLive (juce::AudioBuffer<float>& mix, bool isLive, int count);
    void fadeForSilence (juce::AudioBuffer<float>& mix, int count);
    std::array<const float*, 2> findInputs (const float* const* inputs, int numInputs, int start) const;
    void renderSong (int count);
    void playStep (std::int64_t step);
    void playDrums (std::int64_t tick, int offset);
    void renderChunk (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int start, int count);

    double sampleRate = 48000.0;
    Click click;
    std::array<SamplePlayer, maxDrums> drums;
    SamplePlayer auditions;
    AudioClips clips;
    std::array<Synth, maxSynths> synths;
    Synth previewSynth;
    std::array<KitPtr, maxDrums> kits;   // audio thread's current kits
    SongPlanPtr song;                    // and song
    std::int64_t lastStep = -1;
    double loopedBeats = 0.0;            // so slow LFOs carry on when a pattern repeats
    Mixer mixer;

    juce::SpinLock messageLock;          // held only for a pointer swap; the audio thread never waits for it
    std::array<KitPtr, maxDrums> newKits;
    SongPlanPtr newSong;
    std::array<int, maxChord> newNotes {};
    int numNewNotes = 0, newNoteVolume = 0, newNoteSynth = 0;
    std::array<SynthPlanPtr, maxSynths> newSynths;
    std::shared_ptr<Recording> newRecording;
    bool recordingChanged = false, newCountIn = false;
    double newRecordingBeat = 0.0;
    std::shared_ptr<LatencyTest> newLatencyTest;
    bool latencyTestChanged = false;
    MixerPlanPtr newPlan;
    SamplePtr newAudition;
    PadSettings newAuditionSettings;
    bool auditionChanged = false;

    juce::SpinLock keyLock;              // between threads that press keys; the audio thread only reads
    juce::AbstractFifo keyFifo { 256 };
    std::array<KeyEvent, 256> keyEvents;

    std::array<KeyEvent, 256> waiting;   // audio thread: keys to play, oldest first
    size_t numWaiting = 0;
    bool pedalDown = false;
    std::atomic<bool> silenceWanted { false };
    bool hushing = false;
    float room = 1.0f;                   // how far the mix is turned down, so your voice on top of it doesn't clip
    float hush = 1.0f;                   // the volume while silence() works
    std::array<bool, 128> underPedal {};
    bool hadMoves = false;
    double songBeat = -1.0;
    std::shared_ptr<Recording> recording;
    std::shared_ptr<LatencyTest> latencyTest;
    int countLeft = 0;                   // samples of count-in
    double countBeats = 0.0;
    std::atomic<int> countShown { 0 }, latencyShown { 0 }, liveShown { 0 };
    std::atomic<bool> recordingNow { false };
    std::atomic<int> timesOpened { 0 };

    std::vector<std::shared_ptr<Recording>> keptRecordings;   // message thread
    std::vector<std::shared_ptr<LatencyTest>> keptLatencyTests;
    std::vector<KitPtr> keptKits;
    std::vector<SongPlanPtr> keptSongs;
    std::vector<SynthPlanPtr> keptSynths;
    std::vector<SamplePtr> keptSamples;
    MixerPlanner planner;

    juce::AudioBuffer<float> privateMix { 2, maxChunk };   // metronome and auditions, which only you hear
    StereoDelayLine clickLineUp;                           // keeps the metronome in time with the mixer
};

} // namespace deadbeat
