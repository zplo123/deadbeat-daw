#pragma once

#include "Drums.h"
#include "SynthPatch.h"
#include <set>
#include <vector>

namespace deadbeat
{

inline constexpr int maxDrums = 4, maxSynths = 12, maxAudio = 12, maxAutomation = 32, stepsPerBar = 16;
inline constexpr int ticksPerStep = 36, ticksPerBar = ticksPerStep * stepsPerBar,   // fine enough for triplets and every roll
                     mostSwing = ticksPerStep / 2;

// Times below are in steps, which are sixteenth notes.
struct Note
{
    static constexpr int maxPitch = 127;
    enum class By : std::uint8_t { you, chords, bass, melody };

    int pitch = 60, start = 0, length = 4, volume = 80;   // volume is a percentage
    std::uint32_t id = newId();
    By by = By::you;                                      // or the button that wrote it, which replaces it when any of them is pressed again

    static std::uint32_t newId();                         // unique while Deadbeat is running, and not saved
    bool operator== (const Note&) const = default;
};

// A sound file on the playlist, such as a recording. The file itself is never changed: what's done to it is worked out when it's loaded.
struct AudioFile
{
    static constexpr double minGainDb = -36.0, maxGainDb = 24.0;

    juce::String path;
    double seconds = 0.0, skip = 0.0, gainDb = 0.0;       // skip is how far in it starts, which lines recordings up with the song
    double firstSkip = 0.0;                               // and what that was before anything was done to it
    int side = 0;                                         // 1 or 2 plays only its left or right, in the middle
    int channel = -1;                                     // the mixer channel it plays through: a synth's or an audio track's, or -1 for its own track's
    double tempo = 0.0;                                   // the one it's in time with. The song's tempo stretches it from there, or 0 leaves its speed alone.
    double stretch = 1.0;                                 // how many times as long it has been made by hand, on top of that
    double clean = 0.0;                                   // how much noise is taken out, up to 1
    double noiseFrom = 0.0, noiseTo = 0.0;                // seconds into the file where there's only noise, or both 0 to find some
    double pitch = 0.0;                                   // semitones, which leaves its length alone
    bool tape = false;                                    // stretching it moves its pitch as well
    bool backwards = false;                               // the whole file, so skip is then from its end
    double fadeIn = 0.0, fadeOut = 0.0;                   // seconds, at the ends of its clip
    SoundShape shape;                                     // the parts of it that suit a recording

    static constexpr double maxPitch = 24.0, maxFade = 10.0;

    static constexpr double slowest = 0.25, fastest = 4.0;
    double getTempo (double bpm) const                    { return (tempo > 0.0 ? tempo : bpm) * stretch; }
    double getSpeed (double bpm) const                    { return juce::jlimit (slowest, fastest, bpm / getTempo (bpm)); }
    double toSeconds (double steps, double bpm) const     { return steps * 15.0 / getTempo (bpm); }    // of the file, from steps of the song
    bool operator== (const AudioFile&) const = default;
};

// A knob that automation can move.
struct Target
{
    enum class What { none, volume, pan, sendA, sendB, effect, synth };
    What what = What::none;
    int index = 0;                                        // a mixer track, or for What::synth, which synth
    std::uint32_t effect = 0;                             // the id of its EffectSettings
    int param = 0;
    bool operator== (const Target&) const = default;
};

// One drum's line of a beat, for all of its bars. A bar is 16 steps, 12 for triplets, or 24 for triplets twice as fast.
struct DrumRow
{
    static constexpr int maxSteps = 24, maxRoll = 4;
    static constexpr std::array<int, 3> grids { 16, 12, 24 };

    int steps = 16;
    std::vector<std::uint8_t> hits;                       // how many times it plays within each step: 0 for not at all, more than 1 for a roll. It stops at the last hit.

    int get (int step) const                              { return juce::isPositiveAndBelow (step, (int) hits.size()) ? hits[(size_t) step] : 0; }
    void set (int step, int times);
    int getTicks() const                                  { return ticksPerBar / steps; }
    bool plays (int tick, int swing = 0) const;           // a tick of the pattern, with every second straight step that many ticks late
    void setSteps (int);                                  // each hit goes to the nearest place on the new grid
    bool isEmpty() const                                  { return hits.empty(); }
    bool operator== (const DrumRow&) const = default;
};

// What a clip plays: drum hits, a melody, a sound file, or a curve that moves a knob. Every clip has one of its own, so changing it changes nothing else.
struct Pattern
{
    enum class Kind { drums, notes, audio, automation };
    static constexpr int maxBars = 64;

    std::uint32_t id = Note::newId();
    Kind kind = Kind::notes;
    juce::String name;                                    // of a sound file or a knob. The rest go by their track's name.
    int bars = 1;
    std::array<DrumRow, numPads> rows;
    std::vector<Note> notes;
    AudioFile audio;
    Target target;
    LfoShape curve;                                       // over the whole pattern, with the knob's range from 0 to 1

    // After this many steps it repeats. Sound files never do.
    int getSteps() const                                  { return kind == Kind::audio ? 1 << 20 : bars * stepsPerBar; }
    int getLength (double bpm) const;                     // what a new clip gets, in steps
    bool isEmpty() const                                  { return notes.empty() && std::all_of (rows.begin(), rows.end(), [] (const DrumRow& r) { return r.isEmpty(); }); }
    bool sounds (const Pattern& other) const;             // whether they play the same, and go by the same name
    int getHit (int pad, int step) const                  { return rows[(size_t) pad].get (step); }
    bool hasHit (int pad, int step) const                 { return getHit (pad, step) != 0; }
    void setHit (int pad, int step, int times)            { rows[(size_t) pad].set (step, times); }
    void repeatTo (int steps);                            // writes out what it would repeat up to there, and gets as many bars as that takes
    bool addBars (int front, int back);                   // empty ones. A curve stays where it was at that end. False if it can't.
    bool operator== (const Pattern&) const = default;
};

// A line of the playlist, with one sound: a drum machine, a synth or recordings. Or one knob, moved by automation.
struct Track
{
    std::uint32_t id = Note::newId();
    Pattern::Kind kind = Pattern::Kind::notes;
    juce::String name;
    int slot = 0;                                         // which of the drum machines, synths or audio channels is its own. Audio tracks can share one, for takes that overlap.
    bool off = false;                                     // for automation, which has no place on the mixer to mute it
    int swing = 0;                                        // for drums, how late every second step is, up to 100 for half a step

    int getSwingTicks() const                             { return (swing * mostSwing + 50) / 100; }

    bool operator== (const Track&) const = default;
};

// A pattern on the playlist, played with the sound of the track it's on. It repeats if the clip is longer than the pattern.
struct Clip
{
    std::uint32_t id = Note::newId(), pattern = 0, track = 0;
    int start = 0, length = stepsPerBar;
    int offset = 0;                                       // steps into the pattern where it begins, after a split
    double trimStart = 0.0, trimEnd = 0.0;                // for sound files, the part of its first and last step that's cut off
    bool muted = false;                                   // still there, but not heard and not part of the song's length

    int getEnd() const                                    { return start + length; }
    bool operator== (const Clip&) const = default;
};

// A named place in the song, such as the hook. It lasts until the next one.
struct Section
{
    juce::String name;
    int bar = 0;
    bool operator== (const Section&) const = default;
};

// Clips on the clipboard, each with what it plays
struct Copied
{
    Clip clip;
    Pattern pattern;
};

struct Song
{
    static constexpr int maxBars = 999, barsWhenEmpty = 16;

    std::vector<Track> tracks;                            // from the top
    std::vector<Pattern> patterns;
    std::vector<Clip> clips;                              // later ones are drawn on top
    std::vector<Section> sections;                        // in order
    int keyRoot = 0;                                      // 0 is C
    bool keyMinor = true;
    int keyMoved = 0;                                     // how far changes of key have moved the notes in all, so trying lots of keys can't carry them away

    // A drum machine and three synths
    static Song starter();

    const Track* findTrack (std::uint32_t track) const;
    Track* findTrack (std::uint32_t track)                { return const_cast<Track*> (std::as_const (*this).findTrack (track)); }
    const Track* findSlot (Pattern::Kind, int slot) const;
    int getFreeSlot (Pattern::Kind) const;                // -1 when there are as many as there can be
    Track* addTrack (Pattern::Kind, const juce::String& name = {});   // null if there's no room
    const Track* getLine (std::uint32_t track, int start, int length);    // an audio track on the same channel as this one with room there, or a new one just under it
    void removeTrack (std::uint32_t track);               // and everything on it
    void moveTrack (std::uint32_t track, int by);

    const Pattern* find (std::uint32_t pattern) const;
    Pattern* find (std::uint32_t pattern)                 { return const_cast<Pattern*> (std::as_const (*this).find (pattern)); }
    const Clip* findClip (std::uint32_t clip) const;
    Clip* findClip (std::uint32_t clip)                   { return const_cast<Clip*> (std::as_const (*this).findClip (clip)); }
    const Clip* findClipNear (std::uint32_t track, int start, int length) const;    // on that track: there, or else the closest to it
    Pattern& add (const Track&);                          // a new, empty one
    Clip& place (std::uint32_t pattern, std::uint32_t track, int start, int length);
    const Clip* addClip (std::uint32_t track, int start, int length);     // an empty one, or null if there's no room. It stops at the next clip.
    const Clip* paste (const Pattern&, std::uint32_t track, int start, int length);    // a copy of it, or null as above, or if that track can't play it
    const Clip* duplicateClip (std::uint32_t clip);       // just after it, or in the first gap after that. Null if there's none.
    std::vector<Copied> copy (const std::set<std::uint32_t>& clips) const;
    std::vector<std::uint32_t> paste (const std::vector<Copied>&, int start);     // all together, in the first place from there on with room for them
    int findRoom (std::uint32_t track, int start, int length) const;      // the first free place from there on, or -1
    int getRoomFrom (std::uint32_t track, int start, int length) const;   // how much of that is free, up to the next clip. 0 or less if there's a clip there.
    void split (std::uint32_t clip, int step);
    // Drags the edges of a clip. If it gets longer it can repeat what's in it, or else have room for more.
    void resize (std::uint32_t clip, int start, int end, bool repeats);
    void resizeSound (std::uint32_t clip, double start, double end, double bpm);  // shows more or less of the file, as far as it goes
    void repeatSound (std::uint32_t clip, int end);       // with copies of it, up to there
    void stretchSound (std::uint32_t clip, int start, int end, double bpm);       // the same sound, faster or slower
    void setStretch (std::uint32_t clip, double stretch, double bpm);             // to this many times its own length, starting where it does now
    void turnSound (std::uint32_t clip, double bpm);      // plays the part of it that's heard backwards, or forwards again
    void revertSound (std::uint32_t clip, double bpm);    // all of it, as it was recorded or brought in, in the same place
    void setPatternBars (std::uint32_t pattern, int bars); // a beat is repeated to fill new ones; notes past the new end go, and a clip that was exactly as long stays that way
    void tidy();                                          // after any change: clips that share a pattern get their own, and unused ones go
    juce::String freeName (const juce::String& like) const;        // for a pattern
    juce::String freeTrackName (const juce::String& like) const;
    juce::String getCopyName (const juce::String& track) const;    // "Synth 1" gives "Synth 2", and "Vocals" gives "Vocals 2"
    int getEnd (bool withMuted) const;                    // in steps, or 0 if there's nothing
    int getBars() const;                                  // up to the end of the last clip that's heard
    bool isInKey (int pitch) const;
    juce::String getKeyName() const;                      // such as "F# minor"
    // Every melody, chord and bassline goes with it, unless it was in that key already
    void changeKey (int root, bool minor, bool moveNotes);
    bool isFree (std::uint32_t track, int start, int length) const;
    double findStep (std::uint32_t pattern, double songStep) const;   // where the song is within a pattern, or -1

    bool operator== (const Song&) const = default;
};

juce::String pitchName (int pitch);                       // counts octaves as FL Studio does, so 60 is C5

// What to play, as the audio thread sees it. Never changed once made.
using SoundFinder = std::function<SamplePtr (const AudioFile&)>;

struct SongPlan
{
    struct Part { size_t pattern; int start, length, offset; std::uint32_t clip; int slot; double trimStart = 0.0, trimEnd = 0.0; int swing = 0; };

    // Everything that moves one knob, in the order it happens
    struct Move
    {
        Target target;
        std::vector<Part> parts;
    };

    std::vector<Pattern> patterns;
    std::vector<Part> parts;
    std::vector<SamplePtr> sounds;                        // one for each pattern, and null for those that aren't sound files
    std::vector<Move> moves;
    int bars = Song::barsWhenEmpty;
    int key = 0xfff;                                      // the notes in it, with C as the first bit
    bool hasFineHits = false;                             // drum hits between the steps

    float getValue (const Move&, double step) const;      // from 0 to 1, or -1 before its first clip. It stays put after each one.

    static std::shared_ptr<const SongPlan> forSong (const Song&, const SoundFinder& = {});
    static std::shared_ptr<const SongPlan> forPlace (const Song&, int firstBar, int numBars, const SoundFinder& = {});    // just those bars, to loop
};

using SongPlanPtr = std::shared_ptr<const SongPlan>;

} // namespace deadbeat
