#pragma once

#include "Reader.h"
#include "engine/Project.h"
#include <functional>
#include <optional>

namespace deadbeat::assistant
{

// What only the app itself can do, for it to see to after a request is carried out
enum class Act
{
    none, play, stop, record, undo, redo, playSong, playClip, metronome, save, exportSong,
    showPlaylist, showMixer, showNotes, showSound, showEffect, showSettings, showAudio, closeWindow, loadKit
};

struct Place                                                    // what a request is about
{
    std::uint32_t track = 0;                                    // of the song, or 0 for one that's only on the mixer
    int channel = -1, pad = -1;                                 // on the mixer, and which drum
    bool isFound() const    { return channel >= 0 || track != 0; }
};

struct Outcome
{
    juce::String say;                                           // a few words
    bool done = false;
    Act act = Act::none;
    std::uint32_t track = 0, effect = 0;                        // to go to
    juce::String find;                                          // what to point at, by its title
    struct Choice { juce::String words; juce::String request; std::optional<Request> meant {}; };
    std::vector<Choice> choices;                                // when it has to ask, each with what to do if it's picked
};

struct HelpAnswer
{
    const char* say;
    Act act;                                                    // which opens the right place
    const char* find;                                           // the title of what to point at there, or empty
    static const HelpAnswer& get (Topic);
};

// Carries out requests on a project. It never plays, shows or saves anything itself.
class Doer
{
public:
    struct Setting
    {
        std::uint32_t chosen = 0;                               // the track being worked on
        int bar = 0, bars = 4;                                  // and where
        const std::vector<SynthPatch>* patches = nullptr;       // every synth sound there is, or null for the built-in ones
        std::function<bool (Project&, int machine, const juce::String& genre)> useKit;      // false if there's no such kit. An empty genre is any.
    };

    explicit Doer (juce::Random& r) : random (r) {}

    Outcome perform (const Request&, Project&, const Setting&);

    static juce::String describe (const Request&);              // such as "Mute: bass". Empty if it makes no sense.

    // What words mean, given what's in a project
    static Place findPlace (const std::string& words, const Project&, std::uint32_t chosen);
    static std::optional<EffectType> findEffect (const std::string& words);
    static std::optional<std::pair<int, bool>> findKey (const std::string& words, bool minorNow);
    static std::optional<double> findNumber (const std::string& words);          // halves and percents are out of 100
    static int findBeat (const std::string& genre, juce::Random&, int except = -1);  // in DrumChoice::all(), or -1
    static double getSize (const std::string& words);                            // 1 for the usual amount
    int findPatch (const std::string& words, const std::vector<SynthPatch>&, const juce::String& now = {});   // -1 if nothing's like it
    static double alike (const juce::String&, const juce::String&);              // 0 to 1

private:
    Outcome change (const Request&, Project&, const Setting&);
    Outcome write (const Request&, Project&, const Setting&, Note::By);
    Outcome turn (const Request&, Project&, const Setting&);
    juce::Random& random;
};

} // namespace deadbeat::assistant
