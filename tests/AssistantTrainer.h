#pragma once

#include "assistant/Reader.h"
#include "engine/DrumPatterns.h"
#include "engine/Effects.h"
#include "engine/SynthPatch.h"
#include <atomic>
#include <iostream>
#include <map>
#include <thread>

#ifdef _MSC_VER
 #pragma float_control (precise, off, push)       // sums may be done in any order, which is several times quicker
#endif

// Teaches the assistant: thousands of ways of asking for each thing Deadbeat can do, made up from the phrases below and
// from Deadbeat's own lists of effects, knobs, beats and sounds. Run with --train <file to write>.
namespace deadbeat::assistant
{

struct Example
{
    std::vector<std::string> words;
    std::vector<int> tags;
    std::vector<bool> starts;
    std::vector<int> verbs;                                     // one for each request in it
};

class Phrases
{
public:
    Phrases()
    {
        const auto low = [] (const juce::String& s) { return s.toLowerCase().toStdString(); };
        auto& effects = lists["effect"];
        effects = { "reverb", "verb", "delay", "echo", "ott", "distortion", "dist", "saturation", "overdrive", "compression", "comp", "compressor", "limiter", "chorus", "flanger", "phaser", "eq", "equalizer", "parametric eq",
                    "dynamic eq", "autotune", "auto tune", "auto-tune", "pitch correction", "vocoder", "bit crusher", "bitcrush", "low pass", "lowpass", "high pass", "highpass filter", "filter", "comb", "comb filter", "gate", "noise gate",
                    "tape", "vinyl", "stutter", "shaper", "shaper cox", "altar boy", "alter boy", "ring mod", "tremolo", "autopan", "exciter", "clipper", "convolver", "loudness meter", "tonal balance", "ping pong delay", "widener", "de-esser" };
        for (const auto& g : EffectGroup::all())
            for (const auto t : g.types)
            {
                const auto name = low (EffectInfo::get (t).name);
                for (int i = 0; i < 3; ++i)
                    effects.push_back (name);
                for (const auto& p : EffectInfo::get (t).params)
                    if (const juce::String called (p.label); called.length() > 2 && ! called.containsAnyOf ("0123456789"))
                        lists["knob"].push_back (low (called));
            }
        auto& knobs = lists["knob"];
        for (int i = 0; i < param::count; ++i)
            if (const juce::String called (ParamInfo::get (i).name); called.length() > 2 && ! called.containsAnyOf ("0123456789"))
                knobs.push_back (low (called));
        for (int i = 0; i < 8; ++i)
            for (const auto* k : { "swing", "cutoff", "decay", "attack", "release", "mix", "wet", "feedback", "drive", "resonance", "reso", "tone", "amount", "speed", "rate", "glide", "detune", "unison", "position", "sub", "noise", "pitch", "formant", "threshold",
                                   "ratio", "depth", "size", "reverb", "delay", "distortion", "sidechain", "treble", "highs", "lows", "mids", "low end", "top end", "wobble", "width", "filter", "macro 1", "macro 2", "macro 3", "macro 4", "ott", "send" })
                knobs.push_back (k);
        for (const auto& g : DrumGenre::all())
            for (int i = 0; i < 2; ++i)
                lists["genre"].push_back (low (g.name));
        for (const auto* g : { "hip-hop", "hiphop", "boom bap", "dnb", "d&b", "drum and bass", "dubstep", "riddim", "ukg", "garage", "uk garage", "trap", "drill", "house", "deep house", "techno", "lofi", "lo-fi", "reggaeton", "pop", "rock", "phonk", "jersey club", "afrobeat", "afrobeats", "trance", "breakbeat", "rnb", "r&b", "edm" })
            lists["genre"].push_back (g);
        // Ones there are no beats for, so it hears them and can say so
        for (const auto* g : { "country", "jazz", "metal", "ska", "salsa", "gospel", "blues", "folk", "samba", "tango", "waltz", "punk", "grunge", "swing", "bossa nova", "new wave" })
            lists["genre"].push_back (g);
        for (const auto& g : SynthPatch::groups())
            for (const auto& p : g.patches)
                lists["patch"].push_back (low (p.name));
        const juce::StringArray notes { "c", "c#", "db", "d", "d#", "eb", "e", "f", "f#", "gb", "g", "g#", "ab", "a", "a#", "bb", "b", "c sharp", "f sharp", "g sharp", "d sharp", "b flat", "e flat", "a flat" };
        for (const auto& n : notes)
        {
            for (const auto* s : { " minor", " major", " min", " maj", " minor", " major" })
                lists["key"].push_back ((n + s).toStdString());
            if (n.length() < 3)
            {
                lists["key"].push_back ((n + "m").toStdString());
                lists["note"].push_back (n.toStdString());
            }
        }
        lists["track"] = { "bass", "bass", "bassline", "sub", "808", "lead", "lead synth", "synth", "synth 1", "synth 2", "synth 3", "synth one", "pad", "pads", "pluck", "keys", "piano", "bells", "strings", "arp", "drums", "drums", "drum machine", "drums 1", "drums 2", "beat",
                           "kick", "snare", "clap", "hats", "hat", "hi hats", "hihat", "open hat", "perc", "percussion", "vocals", "vocal", "vox", "voice", "audio 1", "audio 2", "audio track", "master", "whole mix", "mix", "track", "this track", "that", "it", "it", "it", "this", "this one",
                           "growl", "wobble", "second synth", "first synth", "last track", "melody", "chords", "everything", "adlibs", "ad libs", "backing vocals", "main vocal", "chop", "sample", "fx", "riser", "yoy" };
        lists["value"] = { "half", "max", "maximum", "zero", "full", "minimum", "halfway", "nothing", "all the way" };
        lists["size"] = { "a bit", "a little", "a little bit", "a lot", "way", "slightly", "much", "a tiny bit", "a touch", "a ton", "tons", "loads", "just a hair", "a tad", "really", "lil bit", "a lil", "way way", "heaps", "significantly", "some" };
        lists["mood"] = { "sad", "dark", "happy", "hopeful", "moody", "uplifting", "emotional", "evil", "angry", "chill", "bright", "melancholy", "spooky", "scary", "cheerful", "gloomy", "heartbreak", "sinister", "euphoric", "depressing" };
        lists["pace"] = { "busy", "calm", "simple", "fast", "slow", "crazy", "minimal", "chill", "complex", "basic", "medium", "hectic", "sparse", "energetic", "laid back" };
        lists["name"] = { "lead 2", "big bass", "growl one", "main", "intro", "my synth", "drop bass", "vox dry", "dave", "wobbler", "chops", "verse", "hook", "bass", "lead", "top line", "boom", "reese", "fatty", "808", "pad thing", "yoy", "monster", "the beast", "low end" };
        lists["window"] = { "mixer", "playlist", "piano roll", "drum machine", "synth", "settings", "editor", "arrangement", "sampler", "effects", "eq", "matrix", "audio settings", "sounds", "drum sounds", "shaper" };
        lists["adjective"] = { "dark", "fat", "phat", "heavy", "nasty", "dirty", "warm", "soft", "big", "huge", "gritty", "deep", "metallic", "bright", "aggressive", "filthy", "mean", "smooth", "clean", "wobbly", "distorted", "lush", "airy", "detuned", "squelchy", "sick", "gnarly", "evil", "hollow", "wide", "plucky", "glassy", "classic", "mellow", "punchy", "talking", "robotic" };
        lists["kind"] = { "bass", "bass", "bass", "sub", "808", "growl", "growl bass", "wobble", "wobble bass", "riddim bass", "yoy bass", "yoy", "lead", "lead synth", "pluck", "pad", "keys", "piano", "bell", "bells", "strings", "brass", "arp", "riser", "impact", "reese", "comb bass", "organ", "synth bass", "riddim growl", "sub bass", "talking bass", "screech", "noise sweep", "dubstep bass", "trap 808", "supersaw" };
        lists["feelword"] = { "brighter", "darker", "wider", "punchier", "warmer", "dirtier", "cleaner", "fatter", "thicker", "heavier", "harsher", "softer", "crunchier", "narrower", "bassier", "grittier", "nastier", "more aggressive", "duller", "sharper", "smoother", "deeper", "longer", "shorter", "snappier", "wetter", "drier", "more distorted", "muddier", "thinner", "crisper" };
        lists["noise"] = { "whats the weather like", "tell me a joke", "write an essay about dogs", "who won the game last night", "hello", "hi there", "hey", "yo", "sup", "thanks", "thank you", "nice", "lol", "that sounds sick", "good job", "i love you", "how are you", "what time is it", "order me a pizza", "send an email to mom",
                           "whats the capital of france", "i hate this", "ok", "okay cool", "never mind", "nah", "yes", "no", "this is fire", "you suck", "what do you think of drake", "translate this to spanish", "play some spotify", "book a flight", "asdf", "asdfgh jkl", "hmm", "im tired", "whats 2 plus 2", "who made you", "call my mom",
                           "banana", "do the thing", "i like turtles", "why is the sky blue", "turn on the lights in the kitchen", "whats up", "good morning", "make me a sandwich", "sing me a song", "write me lyrics about money", "find me a girlfriend", "how old are you", "delete system32", "search google for cats", "whats your name",
                           "bro what", "wtf", "that was bad", "cool", "awesome", "perfect", "idk", "wait", "one sec", "the the the", "is it going to rain", "how tall is the eiffel tower", "set an alarm for 7", "remind me to eat", "open youtube", "text my girlfriend", "post this on instagram", "make me rich", "master my career" };
        writeAsks();
        writeQuestions();
    }

    Example make (juce::Random& random) const
    {
        Example e;
        const auto parts = random.nextInt (10) < 7 ? 1 : random.nextInt (4) != 0 ? 2 : 3;
        for (int i = 0; i < parts; ++i)
            add (e, random, i, parts);
        return e;
    }

private:
    struct Ask { int verb; std::string text; };
    std::map<std::string, std::vector<std::string>> lists;
    std::vector<std::vector<Ask>> asks;                         // by verb
    template <typename List> static const auto& pick (const List& l, juce::Random& r)    { return l[(size_t) r.nextInt ((int) l.size())]; }

    static int tagOf (const std::string& list)
    {
        static const std::map<std::string, Tag> tags { { "track", Tag::track }, { "effect", Tag::effect }, { "knob", Tag::knob }, { "feelword", Tag::knob }, { "value", Tag::value }, { "number", Tag::value }, { "size", Tag::size }, { "patch", Tag::sound }, { "adjective", Tag::sound },
                                                       { "kind", Tag::sound }, { "genre", Tag::genre }, { "key", Tag::key }, { "note", Tag::key }, { "mood", Tag::mood }, { "pace", Tag::pace }, { "name", Tag::name }, { "window", Tag::window }, { "tempo", Tag::value }, { "bars", Tag::value }, { "semis", Tag::value }, { "db", Tag::value } };
        const auto at = tags.find (list);
        return at != tags.end() ? (int) at->second : 0;
    }

    void ask (Verb v, std::initializer_list<const char*> texts)
    {
        for (const auto* t : texts)
            asks[(size_t) v].push_back ({ (int) v, t });
    }

    // How each thing can be asked for. {a|b|} is any one of those, or nothing, and [track] is a word from that list.
    void writeAsks()
    {
        asks.resize (numVerbs);
        ask (Verb::play, { "play", "play {it|the song|my song|the track|this|everything|from the start}", "{hit|press|smash} play", "start {playing|playback|the song}", "let me hear {it|this|the song|that}", "run it", "play it back", "resume", "go", "play from the {top|beginning}" });
        ask (Verb::stop, { "stop", "stop {it|the song|playing|playback|the music|everything}", "pause", "pause {it|the song|playback}", "shut up", "halt", "quit playing", "stop that noise", "kill playback", "hit stop" });
        ask (Verb::record, { "record", "record {me|my voice|vocals|a take|something|some vocals|my mic|now|a new take}", "start recording", "{hit|press} record", "arm the mic and record", "lets record {vocals|a take|}", "i {wanna|want to} record {vocals|now|something|my voice}", "take a recording", "rec", "stop recording" });
        ask (Verb::undo, { "undo", "undo {that|it|the last thing|last change|please}", "take that back", "go back", "revert {that|the last thing}", "oops", "i didnt mean that", "put it back how it was", "ctrl z", "nope undo that", "undo what you just did", "get rid of what you just did", "that was wrong undo it" });
        ask (Verb::redo, { "redo", "redo {that|it|the last thing}", "do that again after undoing", "put that change back", "bring that back", "ctrl y", "un undo {that|}", "actually redo it" });
        const auto adding = "{add|give me|make|create|throw in|drop in|load|load up|get me|i need|i want|new|put in|insert|bring in|start} ";
        asks[(size_t) Verb::addSynth].push_back ({ (int) Verb::addSynth, std::string (adding) + "{a|another|one more|} {new|} synth {track|}" });
        for (int i = 0; i < 3; ++i)
            for (const auto* t : { "{a|an|another|one more|some|} {new|} [adjective] [kind]", "{a|an|another|some|} [kind] {track|synth|sound|}", "{a|an|} [adjective] [adjective] [kind]", "{a|} synth with {a|the|} [kind] {sound|patch|preset|}", "{a|} synth {playing|using|with} [patch]", "{a|} [adjective] {synth|sound}" })
                asks[(size_t) Verb::addSynth].push_back ({ (int) Verb::addSynth, adding + std::string (t) });
        for (const auto* t : { "{a|another|a new|} drum machine", "{some|the|new|more|} drums", "{a|another|} drum {track|kit}", "{a|} second drum machine", "another set of drums" })
            asks[(size_t) Verb::addDrums].push_back ({ (int) Verb::addDrums, adding + std::string (t) });
        for (const auto* t : { "{a|an|another|a new|} audio track", "{a|another|} {vocal|vocals|voice|mic|recording} track", "{a|} track for {vocals|my voice|my mic|recording|audio}", "{an|} empty audio {track|channel}", "{a|} place to record {vocals|my voice|}" })
            asks[(size_t) Verb::addAudio].push_back ({ (int) Verb::addAudio, adding + std::string (t) });
        ask (Verb::removeTrack, { "{delete|remove|get rid of|trash|erase|lose|scrap|kill off|throw away|ditch} {the|my|that|} [track]", "{delete|remove|get rid of} {the|} [track] track", "i dont {want|need} the [track] {anymore|any more|track}", "take the [track] out of the song", "bin the [track]" });
        ask (Verb::duplicateTrack, { "{duplicate|copy|clone|double} {the|my|} [track] {track|}", "make {a copy|a duplicate|another copy} of {the|my|} [track]", "make another [track] just like it", "dupe {the|} [track]", "copy {the|} [track] {with its effects|and its effects|to a new track|}", "duplicate {it|this track}" });
        ask (Verb::renameTrack, { "rename {the|my|} [track] {to|as} [name]", "call {the|my|} [track] [name]", "name {the|} [track] [name]", "change the name of {the|} [track] to [name]", "change {the|} [track] name to [name]", "rename {it|this} [name]", "label the [track] [name]", "lets call the [track] [name]" });
        ask (Verb::mute, { "mute {the|my|} [track]", "{silence|shut off|cut} {the|my|} [track]", "turn {the|} [track] off", "turn off {the|} [track]", "i dont wanna hear the [track]", "shut the [track] up", "take the [track] out for now", "can you mute the [track]", "mute it" });
        ask (Verb::unmute, { "unmute {the|my|} [track]", "turn {the|} [track] back on", "bring {the|} [track] back {in|}", "un mute {the|} [track]", "let me hear the [track] again", "turn on {the|} [track]" });
        ask (Verb::solo, { "solo {the|my|} [track]", "{just|only} {play|hear} the [track]", "let me hear {just|only} the [track]", "i {only|just} want to hear {the|} [track]", "isolate {the|} [track]", "play the [track] {alone|by itself|on its own}", "mute everything {but|except} {the|} [track]" });
        ask (Verb::unsolo, { "unsolo {the|my|} [track]", "un solo {the|} [track]", "take {the|} [track] off solo", "stop soloing {the|} [track]", "turn off solo {on the [track]|}", "play everything again", "let me hear everything {again|}" });
        ask (Verb::louder, { "{turn|crank|bring|push} {the|my|} [track] up {[size]|}", "{turn|crank|bring} up {the|my|} [track] {[size]|}", "make {the|my|} [track] {[size]|} louder", "make {the|} [track] louder {by [db]|}", "{the|my} [track] is {too|way too|kinda} quiet", "{raise|boost|increase|up} {the|} [track] {volume|level|} {by [db]|[size]|}", "i cant hear the [track]", "{the|} [track] {should|needs to} be {[size]|} louder", "louder [track]", "more [track]", "{the|} [track] louder", "louder", "turn it up" , "give me more [track] in the mix" });
        ask (Verb::quieter, { "{turn|bring|pull} {the|my|} [track] down {[size]|}", "{turn|bring} down {the|my|} [track] {[size]|}", "make {the|my|} [track] {[size]|} quieter", "make {the|} [track] quieter {by [db]|}", "{the|my} [track] is {too|way too|kinda} loud", "{lower|reduce|drop|decrease|cut} {the|} [track] {volume|level|} {by [db]|[size]|}", "{the|} [track] {should|needs to} be {[size]|} quieter", "less [track]", "quieter {[track]|}", "turn it down", "the [track] is drowning everything", "softer [track] volume" });
        ask (Verb::setVolume, { "set {the|my|} [track] {volume|level|fader|} to [db]", "put {the|} [track] {at|to} [db]", "{the|} [track] volume [db]", "{turn|bring} {the|} [track] {up|down|} to [db]", "make {the|} [track] volume [db]", "change {the|} [track] {volume|level} to [db]", "[track] at [db]" });
        ask (Verb::panLeft, { "pan {the|my|} [track] {[size]|} {to the|} left {[size]|}", "pan {the|} [track] [number] left", "{move|put|push} {the|} [track] {to the|on the} left {side|}", "pan {the|} [track] hard left", "pan left" });
        ask (Verb::panRight, { "pan {the|my|} [track] {[size]|} {to the|} right {[size]|}", "pan {the|} [track] [number] right", "{move|put|push} {the|} [track] {to the|on the} right {side|}", "pan {the|} [track] hard right", "pan right" });
        ask (Verb::panCentre, { "{centre|center} {the|my|} [track]", "pan {the|} [track] {to the|} {centre|center|middle}", "put {the|} [track] {back|} in the {middle|centre|center}", "{move|bring} {the|} [track] to the {middle|center}" });
        for (int i = 0; i < 2; ++i)
            ask (Verb::addEffect, { "{add|put|throw|slap|stick|chuck|drop|place|insert|load|apply} {a|an|some|} [effect] {on|onto|to|over|in} {the|my|} [track]", "{add|put|throw|slap|use|load|insert} {a|an|some|} [effect]", "give {the|my|} [track] {a|an|some|} [effect]", "{the|} [track] needs {a|an|some|} [effect]",
                                    "i want {a|an|some|} [effect] on {the|my|} [track]", "[effect] on {the|} [track]", "{add|put} [effect] {there|on there|on top}", "hit {the|} [track] with {a|an|some|} [effect]", "[effect] {the|my} [track]", "run {the|} [track] through {a|an|} [effect]", "{can you|could you|} {add|put} {a|an|some|} [effect] {to|on} {the|my} [track] {channel|track|in the mixer|}" });
        ask (Verb::removeEffect, { "{remove|delete|take off|get rid of|lose|ditch} {the|that|} [effect] {from|on|off} {the|my|} [track]", "{remove|delete|get rid of|lose} {the|that|} [effect]", "take {the|} [effect] off {the|my|it|} {[track]|}", "no {more|} [effect] on {the|} [track]", "i dont want {the|} [effect] {on the [track]|anymore|}" });
        ask (Verb::effectOff, { "{bypass|disable|switch off|turn off} {the|} [effect] {on the [track]|on [track]|}", "turn {the|} [effect] off {on the [track]|}", "let me hear {it|the [track]} without the [effect]", "mute the [effect] effect" });
        ask (Verb::effectOn, { "{enable|switch on|turn on|unbypass} {the|} [effect] {on the [track]|on [track]|}", "turn {the|} [effect] {back|} on {on the [track]|}", "put the [effect] back on" });
        for (int i = 0; i < 2; ++i)
        {
            ask (Verb::turnUp, { "turn {the|} [knob] up {[size]|} {on the [track]|on [track]|}", "turn up {the|} [knob] {[size]|} {on the [track]|}", "{raise|increase|boost|crank|push|bring up} {the|} [knob] {[size]|} {on the [track]|on [track]|}", "{[size]|} more [knob] {on the [track]|on [track]|please|}", "make {the|my|} [track] {[size]|} [feelword]", "make it {[size]|} [feelword]",
                                 "make {the|} [track] [knob] {[size]|} {more|higher|bigger}", "make {the|} [track] [knob] more", "i want more [knob] {on the [track]|}", "add more [knob]", "{the|} [track] {should be|needs to be|could be} {[size]|} [feelword]", "open {up|} the [knob]", "[feelword]", "give {the|} [track] {[size]|} more [knob]", "{the|} [knob] needs to be higher", "increase the [effect] [knob]", "crank the [effect] {on the [track]|}" });
            ask (Verb::turnDown, { "turn {the|} [knob] down {[size]|} {on the [track]|on [track]|}", "turn down {the|} [knob] {[size]|} {on the [track]|}", "{lower|reduce|decrease|cut|pull back|back off} {the|} [knob] {[size]|} {on the [track]|on [track]|}", "{[size]|} less [knob] {on the [track]|on [track]|please|}", "theres too much [knob] {on the [track]|}", "too much [knob]", "{way|} too much [effect] {on the [track]|}",
                                   "i want less [knob] {on the [track]|}", "{close|roll off|dial back} {the|} [knob] {[size]|} {on the [track]|}", "make {the|} [track] less [adjective]", "less [effect] {on the [track]|}", "{the|} [knob] is too high" });
            ask (Verb::setKnob, { "set {the|} [knob] to [number] {on the [track]|on [track]|}", "set {the|} [track] [knob] to [number]", "{put|turn|change|move|dial} {the|} [knob] {at|to} [number] {on the [track]|}", "[knob] {to|at} [number] {on the [track]|}", "[knob] [number]", "set {the|} [knob] {on the [track]|} to [value]", "turn {the|} [knob] {all the way|} to [value]", "make {the|} [knob] [number]", "set the [effect] [knob] to [number]", "{turn|crank|set} {the|} [knob] to {the|} [value]", "give it [number] [knob]" });
        }
        for (int i = 0; i < 2; ++i)
            ask (Verb::pickSound, { "{change|switch|swap} {the|my|} [track] {to|for|with|into} {a|an|the|} [adjective] [kind]", "{change|switch|swap} {the|} [track] {to|for} {a|an|the|} [kind] {sound|patch|preset|}", "make {the|} [track] {a|an} [adjective] [kind]", "use {the|a|} [patch] {on the [track]|preset|patch|sound|}", "load {the|} [patch] {on the [track]|preset|patch|onto [track]|}", "{find|pick|get} me {a|an} [adjective] [kind] {sound|preset|patch} {for the [track]|}", "{pick|choose|find} {a|an|} [kind] {preset|patch|sound} {for the [track]|}",
                                    "make {the|} [track] sound like {a|an} [adjective] [kind]", "make {the|} [track] sound like {a|an|} [kind]", "i want the [track] to {be|sound like} {a|} [kind]", "set {the|} [track] {sound|patch|preset|} to [patch]", "turn the [track] into {a|an} [adjective] [kind]" });
        ask (Verb::nextSound, { "next {preset|patch|sound}", "{try|give me|show me|pick} {another|a different|the next} {preset|patch|sound|one} {on the [track]|for the [track]|}", "different {preset|patch|sound} {please|}", "change the {preset|patch|sound} {on the [track]|}", "i dont like this {sound|preset|patch}", "something else {for the [track]|}", "skip to the next {sound|preset|patch}", "random {preset|patch|sound}" });
        ask (Verb::writeChords, { "{write|make|generate|give me|create|add|come up with|do} {some|a|me some|me|} {[mood]|} chords {in [key]|for the [track]|on the [track]|}", "{write|make|generate|give me} {a|an|me a|} {[mood]|} chord progression {in [key]|for the [track]|}", "{[mood]|} chords {please|in [key]|}", "chord progression", "{put|add} {some|} [mood] chords on {the|} [track]", "i need {some|} {[mood]|} chords", "new chords", "different chords {please|}", "make the chords [mood]" });
        ask (Verb::writeBass, { "{write|make|generate|give me|create|add|come up with} {a|an|me a|} {[pace]|} bassline {in [key]|for this|under the chords|on the [track]|for the [track]|}", "{write|make|generate} {a|an|} {[pace]|} bass line {in [key]|}", "{[pace]|} bassline {please|}", "i need a {[pace]|} bassline", "write {the|a} bass part", "new bassline", "another bassline", "write a bass line that fits", "make the bassline [pace]" });
        ask (Verb::writeMelody, { "{write|make|generate|give me|create|add|come up with} {a|an|me a|} {[pace]|} melody {in [key]|for this|over the chords|on the [track]|for the [track]|on top|}", "{write|make|generate} {a|an|} {[pace]|} {lead line|tune|top line|hook|riff}", "{[pace]|} melody {please|}", "i need a {[pace]|} melody", "new melody", "another melody", "give me a different melody", "make the melody [pace]", "write a melody that fits" });
        ask (Verb::pickBeat, { "{make|give me|add|put in|write|load|create|i need|i want|start} {a|an|some|} [genre] {beat|drums|drum pattern|groove|pattern|rhythm}", "[genre] {beat|drums|groove} {please|}", "{change|switch} {the|} {drums|beat|pattern} to {a|} [genre] {beat|one|}", "make the {drums|beat} [genre]", "play a [genre] beat", "{next|another|a different} {beat|drum pattern|pattern}", "drums like [genre]", "make it a [genre] beat", "{give me|make|add} {a|some} {beat|drum beat|drum pattern}" });
        ask (Verb::randomBeat, { "{randomize|randomise|shuffle} {the|my|} {beat|drums|drum pattern|pattern}", "random {beat|drums|drum pattern} {please|}", "{give me|make} {a|} random {beat|drum pattern}", "surprise me with {a|some} {beat|drums}", "mix up the {drums|beat}", "roll the dice on the drums", "make up a new beat" });
        ask (Verb::clearNotes, { "{clear|empty|wipe|erase} {the|my|} [track] {notes|pattern|clip|steps|}", "{delete|remove} all {the|} notes {on the [track]|from the [track]|in this clip|}", "{clear|wipe} {the|this} {pattern|notes|clip|beat|steps|drums}", "start the {beat|melody|pattern} over", "get rid of all the notes" });
        ask (Verb::pickKit, { "{use|load|give me|switch to|change to|put in} {a|an|the|some|} [genre] {kit|drum kit|drum sounds|samples|drum samples}", "[genre] {kit|drum sounds|samples}", "change the {kit|drum sounds|drum samples} to [genre]", "{different|new|other} {kit|drum sounds|drum samples|samples}", "swap the {kit|samples|drum sounds} {for [genre] ones|}", "make the drums sound like [genre]", "random kit" });
        ask (Verb::setTempo, { "{set|change|put|make} {the|} {tempo|bpm|speed} {to|} [tempo] {bpm|}", "[tempo] bpm", "{tempo|bpm} [tempo]", "make it [tempo] {bpm|}", "{put|set} it {at|to} [tempo] {bpm|}", "go to [tempo] bpm", "lets do [tempo] bpm", "run it at [tempo]", "change bpm to [tempo]", "tempo to [tempo]" });
        ask (Verb::faster, { "{speed|pick} {it|the song|this|things} up {[size]|}", "make {it|the song|the tempo|this} {[size]|} faster", "faster", "{raise|increase|bump up} the {tempo|bpm} {by [number]|[size]|}", "its too slow", "speed up", "turn the {tempo|bpm} up {[size]|}" });
        ask (Verb::slower, { "slow {it|the song|this|things} down {[size]|}", "make {it|the song|the tempo|this} {[size]|} slower", "slower", "{lower|decrease|drop|bring down} the {tempo|bpm} {by [number]|[size]|}", "its too fast", "slow down", "turn the {tempo|bpm} down {[size]|}" });
        ask (Verb::setKey, { "{change|set|switch|put|move} {the|} {song|project|} key {to|} [key]", "{put|move|transpose} {it|the song|everything|this} {in|into|to} [key]", "make it {in|} [key]", "key of [key]", "lets {go|do} [key]", "i want {it|this|the song} in [key]", "{song|project|} key [key]", "change key to [note]", "set the key to [note]", "switch to [key]" });
        ask (Verb::sidechain, { "sidechain {the|my|} [track] {to the kick|to kick|with the kick|to the drums|}", "{add|put} {some|a|} sidechain {on|to} {the|my|} [track]", "{duck|pump} {the|} [track] {when the kick hits|under the kick|to the kick|with the kick|}", "make {the|} [track] {pump|duck|bounce} {with the kick|to the kick|}", "side chain {the|} [track]", "i want the [track] to {duck|pump} {to the kick|}", "sidechain everything", "sidechain {the|} [track] {[size]|hard|by [number]|to [number]}" });
        ask (Verb::sidechainOff, { "{remove|turn off|kill|take off|stop|no} {the|} sidechain {on|from|off} {the|my|} [track]", "stop {ducking|pumping} the [track]", "{remove|turn off|no more} {the|} sidechain", "un sidechain {the|} [track]", "turn the sidechain off {on the [track]|}" });
        ask (Verb::openWindow, { "{open|show|show me|bring up|pull up|go to|take me to|open up|display|switch to} {the|my|} [window]", "{where is|wheres} {the|my} [window]", "let me see the [window]", "[window]", "i want to see the [window]", "open the [track] [window]", "show me the notes", "open {the|} [track]" });
        ask (Verb::closeWindow, { "{close|hide|shut|dismiss|put away} {the|my|} [window]", "get the [window] out of the way", "close {this|that|it}", "close {this|that} window" });
        ask (Verb::metronome, { "{turn on|turn off|toggle|enable|disable|mute|start|stop} {the|} {metronome|click|click track}", "{metronome|click} {on|off|}", "turn the {metronome|click} {on|off}", "stop that clicking", "i need a {metronome|click}" });
        ask (Verb::songMode, { "{switch to|use|go to|turn on} song mode", "play the {whole|entire|full} song", "song mode", "play the whole thing", "stop looping" });
        ask (Verb::clipMode, { "{switch to|use|go to|turn on} {clip|pattern|loop} mode", "loop {this|the} {clip|part|section|pattern|bit}", "just loop this", "{clip|pattern} mode", "play only this {clip|part}", "keep looping this" });
        ask (Verb::setLength, { "make {the|this|} {pattern|clip|beat|loop|melody|it} [bars] bars {long|}", "set {the|} {length|pattern length|clip length} to [bars] {bars|}", "[bars] bars", "change {the|this} {clip|pattern|beat} to [bars] bars", "make {the|} [track] [bars] bars {long|}", "extend {it|the beat|the pattern} to [bars] bars" });
        ask (Verb::transposeUp, { "transpose {the|my|} [track] up {[semis] {semitones|notes|steps|semis}|an octave|}", "{move|shift|bring} {the|} [track] {notes|} up {[semis] {semitones|notes}|an octave|one octave}", "pitch {the|} [track] up {[semis] semitones|an octave|}", "up an octave", "{the|} [track] an octave higher", "raise the notes {by [semis]|an octave}" });
        ask (Verb::transposeDown, { "transpose {the|my|} [track] down {[semis] {semitones|notes|steps|semis}|an octave|}", "{move|shift|bring} {the|} [track] {notes|} down {[semis] {semitones|notes}|an octave|one octave}", "pitch {the|} [track] down {[semis] semitones|an octave|}", "down an octave", "{the|} [track] an octave lower", "lower the notes {by [semis]|an octave}" });
        ask (Verb::save, { "save", "save {it|this|the project|the song|my project|my work|please|now}", "save the file", "{hit|press} save", "dont lose this", "ctrl s" });
        ask (Verb::exportSong, { "export", "export {it|this|the song|my song|the track|to wav|a wav|as wav}", "{render|bounce} {it|this|the song|the track|to wav|}", "{make|give me} {a|} wav {file|of this|}", "turn this into a {file|wav}", "i want to {export|upload} {this|it|the song}", "bounce it out" });
        ask (Verb::checkLoudness, { "{is|are} {my|the|this} {mix|song|track|master} {too|} {loud|quiet} {enough|}", "how loud is {it|this|my song|my mix|the mix|the song}", "check {the|my|} loudness", "whats the {loudness|lufs|true peak}", "is it loud enough for spotify", "am i clipping", "is {it|the master|this} clipping", "how many lufs {is this|am i at|}", "check the levels", "is this too loud", "is my mix loud enough for streaming" });
        ask (Verb::checkBalance, { "{is there|do i have} {too much|enough} {bass|low end|treble|highs|sub|mids}", "check {the|my|} {tonal balance|balance|mix balance|eq balance}", "is {my|the} mix {balanced|muddy|too bright|too dark|boomy|harsh}", "hows {my|the} {mix|low end|balance}", "does my mix need more {bass|highs|low end}", "is the low end ok", "is it too bassy" });
        ask (Verb::whatCanYouDo, { "help", "help me", "what can {you|u} do", "what can i {ask|say|ask you}", "how do you work", "what do you do", "who are you", "what are you", "commands", "show me what you can do", "give me some examples", "how do i use you", "what are my options", "how does this work", "what kind of stuff can you do" });
        ask (Verb::unknown, { "[noise]", "[noise]", "[noise]", "can you [noise]", "please [noise]", "[noise] bro" });
    }

    // Each question by what it's about: how to do things, then what things are
    void question (Topic t, std::initializer_list<const char*> doing, std::initializer_list<const char*> things)
    {
        auto& all = asks[(size_t) Verb::help + (size_t) t];
        const auto verb = (int) Verb::help + (int) t;
        for (const auto* d : doing)
            for (const auto* how : { "how do i ", "how do i ", "how do {you|u} ", "how to ", "how can i ", "how would i ", "is there a way to ", "whats the best way to ", "show me how to ", "teach me how to ", "where do i go to ", "how the hell do i ", "i dont know how to ", "can you show me how to ", "what do i press to ", "explain how to ", "can i " })
                all.push_back ({ verb, std::string (how) + d + "{?|}" });
        for (const auto* n : things)
            for (const auto* what : { "what is ", "whats ", "what does ", "how does ", "explain ", "what are ", "tell me about ", "where is ", "wheres ", "how do i use ", "how do {you|u} use ", "i dont understand ", "help with ", "where can i find ", "how to use ", "why would i use " })
            {
                const std::string start (what);
                const auto ending = start == "what does " ? " do{?|}" : start == "how does " ? " work{?|}" : "{?|}";
                all.push_back ({ verb, start + "{the |}" + n + ending });
            }
    }

    void writeQuestions()
    {
        using T = Topic;
        question (T::sidechain, { "sidechain", "sidechain {the|my} bass {to the kick|}", "sidechain to the kick", "make {the|my} bass duck", "make {it|the synth} pump", "duck the bass under the kick", "set up sidechain", "get that pumping sound" }, { "sidechain", "sidechaining", "sidechain knob", "sidechain to kick", "side chain" });
        question (T::record, { "record", "record my voice", "record vocals", "record my mic", "record a take", "record audio", "start recording", "record my midi keyboard", "record multiple takes", "record guitar" }, { "record button", "recording", "count in" });
        question (T::monitor, { "hear myself", "hear my mic", "monitor my mic", "monitor my voice", "listen to myself while recording", "hear my voice with effects", "turn on monitoring" }, { "hear myself", "monitoring", "mic monitoring" });
        question (T::latency, { "fix latency", "reduce the latency", "lower the latency", "lower the delay on my mic", "fix the delay when i record", "measure latency", "make it faster when recording", "fix my mic being late", "set up asio" }, { "latency", "latency reading", "buffer size", "asio", "flexasio", "measure it" });
        question (T::addTrack, { "add a track", "add a synth", "add a new synth", "add a drum machine", "add an audio track", "get another synth", "add more tracks", "make a new track", "delete a track", "remove a track" }, { "add button", "tracks" });
        question (T::addEffect, { "add an effect", "add effects", "put reverb on {a track|my vocals|something}", "add effects to a track", "use effects", "put an effect on my vocals", "remove an effect", "get to the effects", "add a plugin" }, { "effects list", "mixer effects", "effect slots", "mixer" });
        question (T::order, { "change the order of effects", "move an effect", "reorder effects", "put one effect before another", "rearrange the effects", "drag effects around" }, { "effect order", "order of the effects" });
        question (T::sends, { "add a send", "make a send", "use sends", "set up a send", "send a track to a reverb", "remove a send", "create a return track", "share one reverb between tracks" }, { "send", "sends", "send track", "send knob", "return track", "bus" });
        question (T::automation, { "automate {something|a knob|the volume|the cutoff|a filter}", "make a knob move by itself", "add automation", "draw automation", "make the volume fade in", "fade out", "do a filter sweep", "make a fade" }, { "automation", "automation clip", "automation curve" });
        question (T::exportSong, { "export", "export my song", "export a wav", "save as wav", "render my song", "bounce my song", "get an mp3", "turn my project into a file", "share my song", "export the stems" }, { "export", "export button", "wav export" });
        question (T::saveChain, { "save my vocal chain", "save a mixer preset", "save an effects chain", "save my effects", "load a vocal chain", "reuse my vocal chain", "copy effects to another track" }, { "mixer presets", "effect chains", "vocal chain presets" });
        question (T::savePatch, { "save a synth preset", "save my patch", "save my synth sound", "save a sound", "make my own preset", "keep this sound for later" }, { "save as new", "saving patches", "my patches" });
        question (T::duplicate, { "duplicate a track", "copy a track", "copy a track with its effects", "double my vocals", "clone a synth", "make a vocal double" }, { "duplicate", "duplicating tracks" });
        question (T::rename, { "rename a track", "rename a synth", "change a tracks name", "name my tracks", "rename a pattern", "change the name of a synth" }, { "track names", "renaming" });
        question (T::loop, { "loop a clip", "make a clip repeat", "loop a section", "loop part of the song", "extend a clip without looping", "make a pattern longer in the playlist", "turn off looping", "switch between loop and normal" }, { "loop mode", "loop button", "clip mode", "song mode", "looping" });
        question (T::copyClip, { "copy a clip", "paste a clip", "copy and paste", "duplicate a clip", "copy a pattern", "drag a copy of a clip", "paste a pattern on the playlist", "select more than one clip" }, { "pattern picker", "shift drag", "copying clips", "patterns list" });
        question (T::resizeClip, { "resize a clip", "trim a clip", "cut the start of a recording", "make a clip shorter", "trim the end of my vocals", "shorten a take", "crop audio" }, { "resizing clips", "trimming" });
        question (T::stretch, { "stretch a clip", "stretch audio", "time stretch", "make audio fit the beat", "make a recording longer without changing pitch", "speed up a sample", "slow down a sample", "unstretch a clip", "revert a clip" }, { "stretch", "stretch mode", "stretching", "time stretching", "revert", "tape switch" });
        question (T::tempoLock, { "lock audio to the tempo", "keep vocals in time when i change the tempo", "make clips follow the tempo", "change the tempo without messing up my vocals", "sync audio to the bpm" }, { "lock to tempo", "tempo lock" });
        question (T::pitchClip, { "change the pitch of {a clip|my vocals|a recording}", "pitch down vocals", "pitch up a sample", "make my vocals deeper", "pitch shift audio", "tune a sample" }, { "clip pitch", "pitch knob on clips" });
        question (T::denoise, { "remove noise", "get rid of background noise", "clean up my recording", "denoise my vocals", "remove hiss", "remove fan noise", "get rid of the hum" }, { "denoiser", "noise removal", "noise knob", "denoise", "noise reduction" });
        question (T::consolidate, { "consolidate", "consolidate clips", "merge clips", "join my takes together", "turn a synth into audio", "bounce a track in place", "glue clips together", "freeze a track", "combine recordings" }, { "consolidate", "consolidating" });
        question (T::split, { "split a clip", "cut a clip in half", "chop a clip", "slice audio", "chop up my vocals", "cut a recording" }, { "splitting", "slice tool", "chopping" });
        question (T::drumSounds, { "change a drum sound", "change the kick", "pick a different snare", "use my own samples", "add my own drums", "load a sample", "change the kit", "find more kicks", "swap a drum", "add a sample folder" }, { "drum sounds", "sound library", "kit button", "samples" });
        question (T::sampler, { "edit a drum", "make the kick shorter", "pitch a drum", "change the decay on a drum", "reverse a drum", "tune the 808", "make a snare longer", "edit a sample" }, { "sampler", "drum editor", "decay knob", "normalize button" });
        question (T::swing, { "add swing", "make the drums swing", "make my beat groove", "make drums less robotic", "get a shuffle feel", "make the hats swing" }, { "swing", "swing knob" });
        question (T::triplets, { "do triplets", "make triplet hats", "use triplets", "get a triplet feel", "make a triplet beat" }, { "triplets", "triplet button", "triplet mode" });
        question (T::rolls, { "do hat rolls", "make a hi hat roll", "make rolls", "do a snare roll", "make fast hats", "make trap hats" }, { "rolls", "hat rolls", "roll" });
        question (T::patterns, { "use drum presets", "load a drum pattern", "find a hip hop beat", "browse drum patterns", "get a ready made beat", "pick a preset beat", "switch drum patterns" }, { "drum patterns", "preset beats", "pattern arrows", "beat presets" });
        question (T::randomize, { "randomize the drums", "get a random beat", "make a random drum pattern" }, { "randomize", "randomize button" });
        question (T::longerBeat, { "make a longer beat", "make my drum pattern 4 bars", "add more bars", "make the pattern longer", "switch between bars", "get to the second bar", "make an 8 bar beat" }, { "bars buttons", "pattern length", "bars" });
        question (T::generators, { "generate chords", "generate a melody", "generate a bassline", "write chords automatically", "make a melody if i dont know theory", "get chord ideas", "make a bassline that fits my chords" }, { "chords button", "melody button", "bassline button", "generators", "chord generator", "melody generator", "bassline generator" });
        question (T::key, { "change the key", "set the key of my song", "change the key of the project", "stay in key", "know what key im in", "put my song in f minor" }, { "key", "key box", "song key", "scale" });
        question (T::tempo, { "change the tempo", "change the bpm", "set the bpm", "speed up my song", "slow down my song", "tap the tempo" }, { "tempo", "bpm", "tempo box" });
        question (T::transpose, { "transpose notes", "move notes up an octave", "shift all my notes", "transpose a melody", "move a melody down" }, { "transposing", "transpose" });
        question (T::matrix, { "use the matrix", "link an lfo to a knob", "make an envelope move the filter", "modulate a knob", "make a macro control something", "change how much an lfo moves a knob", "assign a macro", "add modulation" }, { "matrix", "macros", "macro knobs", "modulation", "link button" });
        question (T::lfo, { "make a wobble", "make a wobble bass", "draw an lfo", "change the lfo speed", "make the lfo restart on each note", "sync an lfo", "change the lfo shape" }, { "lfo", "lfos", "trigger mode", "free mode", "lfo trigger", "wobble" });
        question (T::wavetables, { "add wavetables", "import wavetables", "use my own wavetables", "load a wavetable", "change the wavetable", "make my own wavetable", "use serum wavetables" }, { "wavetables", "wavetable", "position knob", "warp", "fm warp" });
        question (T::graintables, { "use graintables", "make a graintable", "use granular", "turn a sample into a synth", "play a sound in the synth", "freeze a sound", "use the grain mode" }, { "graintable", "graintables", "grain mode", "index knob", "shift knob", "motion knob", "granular mode" });
        question (T::synthEffects, { "add effects to a synth", "add effects inside the synth", "put effects in a patch", "turn off a presets effects", "hear a preset without effects", "save effects with a patch" }, { "synth effects", "effects tab", "effects button on the synth" });
        question (T::combs, { "use comb filters", "make a metallic sound", "use the comb filter", "get that riddim comb sound", "make a comb bass", "tune a comb filter" }, { "comb filter", "comb filters", "comb plus", "comb minus", "string comb", "metal comb", "vowel comb", "flanger comb" });
        question (T::presets, { "find synth presets", "load a preset", "change the synth sound", "browse presets", "pick a patch", "find a bass sound" }, { "presets", "synth presets", "patches", "patch list" });
        question (T::dynamicEq, { "use the dynamic eq", "eq my vocals", "see the frequencies", "remove harshness", "tame harsh vocals", "eq a kick", "cut the mud", "make an eq react to the sound", "solo an eq band" }, { "dynamic eq", "eq", "parametric eq", "equalizer", "difference between the eqs", "dynamics button" });
        question (T::linearPhase, { "turn on linear phase", "make the eq linear phase", "use linear phase" }, { "linear phase", "linear phase button", "linear phase eq" });
        question (T::loudness, { "check my loudness", "see how loud my song is", "measure lufs", "get to minus 14", "make my song loud enough for spotify", "check true peak", "master for streaming" }, { "loudness meter", "lufs", "true peak", "integrated loudness", "loudness range", "short term loudness", "momentary" });
        question (T::balance, { "check my tonal balance", "know if theres too much bass", "compare my mix to other songs", "check my low end", "see if my mix is balanced" }, { "tonal balance", "tonal balance meter", "crest", "low end punch meter", "balance meter" });
        question (T::targets, { "make my own target", "use my own songs as a target", "add a reference track", "make a tonal balance target", "compare to a reference" }, { "targets", "balance target", "reference songs", "target range" });
        question (T::autoTune, { "use autotune", "autotune my vocals", "auto tune my voice", "make the autotune stronger", "get the t pain sound", "tune my vocals", "set the autotune key" }, { "autotune", "auto tune", "auto-tune", "tune knob on autotune", "pitch correction" });
        question (T::vocoder, { "use the vocoder", "make a robot voice", "vocode my voice", "sound like daft punk" }, { "vocoder", "robot voice" });
        question (T::altarBoy, { "use voice shifter", "use altar boy", "change the formant", "make my voice deeper with an effect", "link pitch and formant", "make a chipmunk voice", "make a demon voice" }, { "voice shifter", "altar boy", "alter boy", "formant", "formant knob", "link button on voice shifter" });
        question (T::shaper, { "use shaper cox", "use the shaper", "draw a volume shape", "make a gate pattern", "make a half time effect", "do a tape stop" }, { "shaper", "shaper cox", "shaperbox", "shaper presets", "time shaper" });
        question (T::stream, { "stream to discord", "send my audio to obs", "stream my daw", "let discord hear my song", "stream on twitch", "get my sound into obs" }, { "stream mirror", "mirror", "streaming", "mirror button" });
        question (T::midi, { "use my midi keyboard", "connect a midi keyboard", "play notes with my keyboard", "plug in a midi controller", "play notes on my computer keyboard" }, { "midi", "midi keyboard", "typing keyboard" });
        question (T::looks, { "change the colors", "change the theme", "change the font", "change the look", "make it a different color", "switch to the machine style", "change how it looks" }, { "settings", "styles", "lcd style", "machine style", "accent color", "themes" });
        question (T::undo, { "undo", "undo something", "go back a step", "fix a mistake", "redo" }, { "undo", "redo", "undo history" });
        question (T::shortcuts, { "use shortcuts", "learn the keyboard shortcuts", "work faster" }, { "shortcuts", "keyboard shortcuts", "hotkeys", "keys", "space bar" });
        question (T::midSide, { "eq just the sides", "make the low end mono", "eq the middle", "use mid side" }, { "mid side", "middle and sides", "sides mode" });
        question (T::riddim, { "make riddim", "make a riddim bass", "make dubstep", "make a growl", "make a yoy bass", "make a dubstep drop", "sound design a growl", "make heavy bass" }, { "riddim", "yoy", "growl", "riddim presets", "dubstep" });
        question (T::channel, { "send a clip to another mixer channel", "change a clips mixer track", "send audio to a different channel", "route a clip", "put a vocal on another channel" }, { "mixer channel box", "mixer channel dropdown", "routing", "channels" });
        question (T::metronome, { "turn on the metronome", "turn off the click", "hear a click while recording", "stop the clicking" }, { "metronome", "click", "click track", "metronome button" });
    }

    // Writes one out: picks among the choices, and fills the words from the lists
    void write (const std::string& text, juce::Random& r, std::vector<std::pair<std::string, int>>& out) const
    {
        for (size_t i = 0; i < text.size();)
        {
            if (text[i] == '{')
            {
                std::vector<std::string> choices { "" };
                int depth = 1;
                for (++i; i < text.size() && depth > 0; ++i)
                {
                    depth += text[i] == '{' ? 1 : text[i] == '}' ? -1 : 0;
                    if (depth == 1 && text[i] == '|')
                        choices.emplace_back();
                    else if (depth > 0)
                        choices.back() += text[i];
                }
                write (pick (choices, r), r, out);
                continue;
            }
            if (text[i] == '[')
            {
                const auto end = text.find (']', i);
                const auto list = text.substr (i + 1, end - i - 1);
                add (fill (list, r), tagOf (list), out);
                i = end + 1;
                continue;
            }
            const auto end = std::min (text.find_first_of ("{[", i), text.size());
            add (text.substr (i, end - i), 0, out);
            i = end;
        }
    }

    static void add (const std::string& text, int tag, std::vector<std::pair<std::string, int>>& out)
    {
        for (const auto& w : split (text))
            out.push_back ({ w.text, tag });
    }

    std::string fill (const std::string& list, juce::Random& r) const
    {
        const auto n = [&] (int a, int b) { return std::to_string (a + r.nextInt (b - a + 1)); };
        // Names and things it has never heard of, so it goes by where a word is and not only by which one it is
        const auto madeUp = [&]
        {
            static const std::vector<std::string> begins { "b", "d", "f", "g", "gr", "k", "kl", "l", "m", "n", "p", "r", "s", "sk", "st", "t", "tr", "v", "w", "z", "sh", "ch", "bl" }, middles { "a", "e", "i", "o", "u", "oo", "ee", "ai", "ou" }, ends { "", "", "n", "r", "s", "t", "k", "x", "ng", "sh", "ck", "mp" };
            std::string word;
            for (int i = 1 + r.nextInt (3); --i >= 0;)
                word += pick (begins, r) + pick (middles, r) + (i == 0 ? pick (ends, r) : std::string());
            return word;
        };
        if (list == "track" && r.nextInt (5) == 0)
        {
            const auto first = r.nextInt (3) == 0 ? madeUp() : pick (lists.at (r.nextBool() ? "adjective" : "mood"), r);
            const auto second = r.nextInt (3) == 0 ? madeUp() : pick (lists.at (r.nextBool() ? "name" : "kind"), r);
            return r.nextInt (4) == 0 ? second : first + " " + second;
        }
        if ((list == "genre" && r.nextInt (8) == 0) || (list == "effect" && r.nextInt (14) == 0) || (list == "name" && r.nextInt (5) == 0))
            return madeUp();
        if (list == "number")    return n (0, 100) + pick (std::vector<std::string> { "", "", "%", " percent" }, r);
        if (list == "tempo")     return n (60, 200);
        if (list == "bars")      return pick (std::vector<std::string> { "1", "2", "4", "8", "16", "two", "four", "eight", "3" }, r);
        if (list == "semis")     return pick (std::vector<std::string> { "1", "2", "3", "5", "7", "12", "two", "three", "seven", "4" }, r);
        if (list == "db")        return pick (std::vector<std::string> { "", "-", "-", "minus " }, r) + n (0, 24) + pick (std::vector<std::string> { "", " db", "db", " decibels", "%", " percent" }, r);
        return pick (lists.at (list), r);
    }

    // As people really type
    static void mangle (std::string& w, juce::Random& r)
    {
        if (w.size() < 4 || (w[0] >= '0' && w[0] <= '9'))
            return;
        const auto i = 1 + r.nextInt ((int) w.size() - 2);
        switch (r.nextInt (5))
        {
            case 0: std::swap (w[(size_t) i], w[(size_t) i + 1]); break;
            case 1: w.erase ((size_t) i, 1); break;
            case 2: w.insert ((size_t) i, 1, w[(size_t) i]); break;
            case 3: w[(size_t) i] = (char) ('a' + r.nextInt (26)); break;
            default: w.insert ((size_t) i, 1, (char) ('a' + r.nextInt (26))); break;
        }
    }

    void add (Example& e, juce::Random& r, int part, int parts) const
    {
        // Questions come up by themselves, and there are so many topics that they'd swamp the rest
        const auto isQuestion = parts == 1 && r.nextInt (10) < 4;
        const auto verb = isQuestion ? (size_t) Verb::help + (size_t) r.nextInt (numTopics) : (size_t) r.nextInt (parts == 1 ? (int) Verb::help : (int) Verb::whatCanYouDo);
        const auto& one = pick (asks[verb], r);

        std::vector<std::pair<std::string, int>> words;
        const auto plain = ! isQuestion && verb != (size_t) Verb::unknown;
        if (part > 0)
            add (pick (std::vector<std::string> { "and", "and", "and", "then", "and then", ",", ", and", "also", "and also", "plus", "&", ", then", "after that" }, r), 0, words);
        const auto starts = words.size();
        if (plain && r.nextInt (5) == 0)
            add (pick (std::vector<std::string> { "please", "can you", "can u", "could you", "yo", "hey", "ok", "ok now", "now", "just", "i want you to", "i need you to", "lets", "let's", "go ahead and", "bro", "alright", "so", "um", "pls", "would you", "deadbeat", "hey deadbeat" }, r), 0, words);
        write (one.text, r, words);
        if (plain && r.nextInt (8) == 0)
            add (pick (std::vector<std::string> { "please", "pls", "for me", "real quick", "bro", "thanks", "now", "man", "if you can", "rn", "plz", "lol" }, r), 0, words);
        if (words.size() == starts)
            add ("go", 0, words);

        const auto messy = r.nextInt (3) == 0;
        for (size_t i = 0; i < words.size(); ++i)
        {
            auto w = words[i].first;
            if (words[i].second == 0)
            {
                static const std::map<std::string, std::string> slang { { "you", "u" }, { "please", "pls" }, { "want", "wanna" }, { "to", "2" }, { "the", "da" }, { "make", "mke" }, { "give", "gimme" }, { "with", "w" }, { "some", "sum" }, { "add", "ad" }, { "for", "4" }, { "what", "wut" }, { "how", "hwo" }, { "turn", "trun" } };
                if (const auto s = slang.find (w); messy && s != slang.end() && r.nextInt (8) == 0)
                    w = s->second;
                if (w.empty() || (messy && w == "the" && r.nextInt (3) == 0))
                    continue;
            }
            if (messy && r.nextInt (6) == 0)
                mangle (w, r);
            e.words.push_back (w);
            e.tags.push_back (words[i].second);
            e.starts.push_back (part > 0 && i == 0);
        }
        // A dropped word mustn't take the mark with it
        if (part > 0 && std::count (e.starts.begin(), e.starts.end(), true) < part)
            e.starts.back() = true;
        e.verbs.push_back ((int) verb);
    }
};

//==============================================================================
class Trainer
{
public:
    int run (const juce::File& file, int numExamples)
    {
        juce::Random random (11);
        for (auto* part : model.all())
        {
            slopes.emplace_back (part->size());
            squares.emplace_back (part->size());
        }
        const auto start = [&] (std::vector<float>& w, float size) { for (auto& v : w) v = (random.nextFloat() * 2.0f - 1.0f) * size; };
        start (model.letters, 0.15f);
        start (model.first, 0.11f);
        start (model.second, 0.07f);
        start (model.tags, 0.1f);
        start (model.starts, 0.1f);
        start (model.verbs, 0.08f);

        const auto cores = juce::jlimit (1, 4, juce::SystemStats::getNumCpus());
        constexpr int batch = 128;
        const auto steps = numExamples / batch;
        std::vector<Work> work ((size_t) cores);
        for (auto& w : work)
            for (auto* part : model.all())
                w.change.emplace_back (part->size());
        const auto began = juce::Time::getMillisecondCounterHiRes();
        for (int step = 0; step < steps; ++step)
        {
            std::vector<std::thread> threads;
            for (int c = 0; c < cores; ++c)
                threads.emplace_back ([&, c]
                {
                    auto& w = work[(size_t) c];
                    juce::Random r ((juce::int64) step * 64 + c + 1000);
                    for (int i = 0; i < batch / cores; ++i)
                        learn (phrases.make (r), w);
                });
            for (auto& t : threads)
                t.join();
            const auto progress = (float) step / (float) steps;
            update (work, 0.003f * juce::jmin (1.0f, (float) step / 200.0f) * (0.02f + 0.98f * 0.5f * (1.0f + std::cos (progress * 3.14159265f))), step + 1);
            if (step % (steps / 12) == 0)
            {
                double loss = 0.0, right = 0.0, count = 0.0;
                for (auto& w : work)
                {
                    loss += std::exchange (w.loss, 0.0);
                    right += std::exchange (w.right, 0.0);
                    count += std::exchange (w.count, 0.0);
                }
                std::cout << juce::roundToInt (progress * 100.0f) << "%: loss " << juce::String (loss / count, 3) << ", " << juce::String (100.0 * right / count, 1) << "% right, "
                          << juce::roundToInt ((juce::Time::getMillisecondCounterHiRes() - began) / 1000.0) << " s" << std::endl;
            }
        }
        const auto saved = model.save();
        file.getParentDirectory().createDirectory();
        const auto done = file.replaceWithData (saved.data(), saved.size());
        std::cout << (done ? "Saved " : "Couldn't save ") << file.getFullPathName() << ", " << saved.size() / 1024 << " KB" << std::endl;
        return done ? 0 : 1;
    }

private:
    struct Work
    {
        std::vector<std::vector<float>> change;
        Model::Pass pass;
        std::vector<float> atTwo, atOne, atIn;
        double loss = 0.0, right = 0.0, count = 0.0;
    };
    enum { letters, first, firstBias, second, secondBias, tags, tagBias, starts, startBias, verbs, verbBias };

    void learn (const Example& e, Work& w) const
    {
        const auto several = e.verbs.size() > 1;
        learn (e.words, e.tags, &e.starts, several ? -1 : e.verbs[0], w);
        if (! several)
            return;
        // And each request in it by itself, as it's read
        size_t at = 0;
        for (const auto verb : e.verbs)
        {
            auto end = at + 1;
            while (end < e.words.size() && ! e.starts[end])
                ++end;
            if (at < e.words.size())
                learn ({ e.words.begin() + (std::ptrdiff_t) at, e.words.begin() + (std::ptrdiff_t) end }, { e.tags.begin() + (std::ptrdiff_t) at, e.tags.begin() + (std::ptrdiff_t) end }, nullptr, verb, w);
            at = end;
        }
    }

    void learn (const std::vector<std::string>& words, const std::vector<int>& wanted, const std::vector<bool>* begins, int verb, Work& w) const
    {
        constexpr int H = Model::hidden, W = Model::wide, R = Model::reach, S = Model::span;
        auto& p = w.pass;
        model.run (words, p);
        w.atTwo.assign ((size_t) (p.count * H), 0.0f);

        const auto spread = [] (const float* x, int size, float slope, const float* weights, float* change, float* back)
        {
            for (int i = 0; i < size; ++i)
            {
                change[i] += slope * x[i];
                back[i] += slope * weights[i];
            }
        };
        if (verb >= 0)
        {
            softmax (p.verbScores.data(), numVerbs);
            w.loss -= std::log (p.verbScores[(size_t) verb] + 1.0e-9f);
            w.right += std::max_element (p.verbScores.begin(), p.verbScores.end()) - p.verbScores.begin() == verb ? 1.0 : 0.0;
            w.count += 1.0;
            std::vector<float> back (2 * H);
            for (int v = 0; v < numVerbs; ++v)
            {
                const auto slope = p.verbScores[(size_t) v] - (v == verb ? 0.96f : 0.04f / (float) numVerbs);     // never quite certain
                w.change[verbBias][(size_t) v] += slope;
                spread (p.pool.data(), 2 * H, slope, model.verbs.data() + v * 2 * H, w.change[verbs].data() + v * 2 * H, back.data());
            }
            for (int h = 0; h < H; ++h)
            {
                w.atTwo[(size_t) (p.highest[(size_t) h] * H + h)] += back[(size_t) h];
                for (int t = 0; t < p.count; ++t)
                    w.atTwo[(size_t) (t * H + h)] += back[(size_t) (H + h)] / (float) p.count;
            }
        }
        for (int t = 0; t < p.count; ++t)
        {
            auto* scores = p.tagScores.data() + t * numTags;
            const auto* two = p.two.data() + t * H;
            softmax (scores, numTags);
            for (int k = 0; k < numTags; ++k)
            {
                const auto slope = (scores[k] - (k == wanted[(size_t) t] ? 1.0f : 0.0f)) * 0.4f;
                w.change[tagBias][(size_t) k] += slope;
                spread (two, H, slope, model.tags.data() + k * H, w.change[tags].data() + k * H, w.atTwo.data() + t * H);
            }
            if (begins != nullptr)
            {
                const auto slope = (1.0f / (1.0f + std::exp (-p.startScores[(size_t) t])) - ((*begins)[(size_t) t] ? 1.0f : 0.0f)) * 0.6f;
                w.change[startBias][0] += slope;
                spread (two, H, slope, model.starts.data(), w.change[starts].data(), w.atTwo.data() + t * H);
            }
        }

        w.atOne = w.atTwo;
        const auto unjoin = [&] (const std::vector<float>& in, int size, const std::vector<float>& weights, const std::function<bool (int)>& isLit, const std::vector<float>& at, std::vector<float>& back, int weightPart, int biasPart)
        {
            for (int t = 0; t < p.count; ++t)
                for (int h = 0; h < H; ++h)
                {
                    const auto slope = at[(size_t) (t * H + h)];
                    if (slope == 0.0f || ! isLit (t * H + h))
                        continue;
                    w.change[(size_t) biasPart][(size_t) h] += slope;
                    for (int k = -R; k <= R; ++k)
                        if (t + k >= 0 && t + k < p.count)
                        {
                            const auto place = (h * S + k + R) * size;
                            spread (in.data() + (t + k) * size, size, slope, weights.data() + place, w.change[(size_t) weightPart].data() + place, back.data() + (t + k) * size);
                        }
                }
        };
        unjoin (p.one, H, model.second, [&] (int i) { return p.two[(size_t) i] > p.one[(size_t) i]; }, w.atTwo, w.atOne, second, secondBias);
        w.atIn.assign ((size_t) (p.count * W), 0.0f);
        unjoin (p.in, W, model.first, [&] (int i) { return p.one[(size_t) i] > 0.0f; }, w.atOne, w.atIn, first, firstBias);
        for (int t = 0; t < p.count; ++t)
        {
            const auto& all = p.features[(size_t) t];
            const auto scale = 1.0f / std::sqrt ((float) all.size());
            for (const auto f : all)
                for (int i = 0; i < W; ++i)
                    w.change[letters][(size_t) (f * W + i)] += w.atIn[(size_t) (t * W + i)] * scale;
        }
    }

    void update (std::vector<Work>& work, float rate, int step)
    {
        const auto a = 1.0f - std::pow (0.9f, (float) step), b = 1.0f - std::pow (0.999f, (float) step);
        const auto parts = model.all();
        for (size_t part = 0; part < parts.size(); ++part)
        {
            auto& values = *parts[part];
            for (size_t i = 0; i < values.size(); ++i)
            {
                float change = 0.0f;
                for (auto& w : work)
                    change += std::exchange (w.change[part][i], 0.0f);
                change /= 128.0f;
                auto& s = slopes[part][i];
                auto& q = squares[part][i];
                s = 0.9f * s + 0.1f * change;
                q = 0.999f * q + 0.001f * change * change;
                values[i] -= rate * (s / a / (std::sqrt (q / b) + 1.0e-8f) + 0.002f * values[i]);
            }
        }
    }

    Model model;
    Phrases phrases;
    std::vector<std::vector<float>> slopes, squares;
};

} // namespace deadbeat::assistant

#ifdef _MSC_VER
 #pragma float_control (pop)
#endif
