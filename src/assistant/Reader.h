#pragma once

#include <array>
#include <string>
#include <vector>

// Deadbeat's own small AI: it reads a request and says which of the things Deadbeat can do is being asked for,
// and which words name the track, the effect, the amount and so on. It runs on any PC, offline, in well under a millisecond.
// The numbers it learned are in assets/assistant.bin, made by tests/AssistantTrainer.h.
namespace deadbeat::assistant
{

// What can be asked for. Their order is saved in the model, so retrain after changing it.
enum class Verb
{
    play, stop, record, undo, redo,
    addSynth, addDrums, addAudio, removeTrack, duplicateTrack, renameTrack,
    mute, unmute, solo, unsolo, louder, quieter, setVolume, panLeft, panRight, panCentre,
    addEffect, removeEffect, effectOff, effectOn, turnUp, turnDown, setKnob,
    pickSound, nextSound, writeChords, writeBass, writeMelody, pickBeat, randomBeat, clearNotes, pickKit,
    setTempo, faster, slower, setKey, sidechain, sidechainOff,
    openWindow, closeWindow, metronome, songMode, clipMode, setLength, transposeUp, transposeDown,
    save, exportSong, checkLoudness, checkBalance, whatCanYouDo, unknown,
    help                                                        // from here on, one for each of Help's topics
};

// What words can stand for
enum class Tag { none, track, effect, knob, value, size, sound, genre, key, mood, pace, name, window, count };

// The questions it knows the answers to. The answers are in Help.cpp.
enum class Topic
{
    sidechain, record, monitor, latency, addTrack, addEffect, order, sends, automation, exportSong, saveChain, savePatch, duplicate, rename,
    loop, copyClip, resizeClip, stretch, tempoLock, pitchClip, denoise, consolidate, split, drumSounds, sampler, swing, triplets, rolls, patterns, randomize, longerBeat,
    generators, key, tempo, transpose, matrix, lfo, wavetables, graintables, synthEffects, combs, presets, dynamicEq, linearPhase, loudness, balance, targets, autoTune, vocoder, altarBoy, shaper,
    stream, midi, looks, undo, shortcuts, midSide, riddim, channel, metronome, count
};

inline constexpr int numTags = (int) Tag::count, numTopics = (int) Topic::count, numVerbs = (int) Verb::help + numTopics;

struct Word
{
    std::string text;                                           // in lower case
    int from = 0, to = 0;                                       // its place in what was typed
};
std::vector<Word> split (const std::string& typed);

struct Request
{
    Verb verb = Verb::unknown;
    Topic topic = Topic::count;                                 // when it's a question
    float sure = 0.0f;                                          // 0 to 1
    Verb other = Verb::unknown;                                 // the next most likely
    std::string typed;                                          // its part of what was typed
    std::array<std::string, numTags> words;                     // what names each thing, or empty

    const std::string& operator[] (Tag t) const    { return words[(size_t) t]; }
};

// One layer after another: letters to words, words to their neighbours twice over, then what each word is and what the whole asks for
struct Model
{
    static constexpr int buckets = 6144, wide = 32, hidden = 72, reach = 2, span = 2 * reach + 1, longest = 40;

    std::vector<float> letters;                                 // buckets x wide
    std::vector<float> first, firstBias;                        // hidden x (span x wide)
    std::vector<float> second, secondBias;                      // hidden x (span x hidden)
    std::vector<float> tags, tagBias;                           // numTags x hidden
    std::vector<float> starts, startBias;                       // 1 x hidden: whether another request starts at this word
    std::vector<float> verbs, verbBias;                         // numVerbs x (2 x hidden)

    Model();
    std::vector<std::vector<float>*> all();

    static std::vector<int> getFeatures (const std::string& word);

    struct Pass                                                 // kept for training
    {
        int count = 0;
        std::vector<std::vector<int>> features;
        std::vector<float> in, one, two, pool, tagScores, startScores, verbScores;
        std::vector<int> highest;
    };
    void run (const std::vector<std::string>& words, Pass&) const;

    std::string save() const;                                   // a byte for each number
    bool load (const void* data, size_t size);
};

class Reader
{
public:
    bool load (const void* data, size_t size)    { return model.load (data, size); }
    std::vector<Request> read (const std::string& typed) const;            // in order: "add a bass and put OTT on it" is two

    Model model;
};

void softmax (float* scores, int count);

} // namespace deadbeat::assistant
