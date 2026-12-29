#pragma once

#include "AssistantTrainer.h"

namespace deadbeat
{

// Requests written by hand, none of them from the phrases it learns from
struct AssistantTests final : juce::UnitTest
{
    AssistantTests() : UnitTest ("Assistant") {}

    static juce::File getModel()    { return juce::File (DEADBEAT_ASSETS).getChildFile ("assistant.bin"); }

    struct Asked { const char* typed; assistant::Verb verb; std::vector<std::pair<assistant::Tag, const char*>> words; };

    static const std::vector<Asked>& getAsked()
    {
        using V = assistant::Verb;
        using T = assistant::Tag;
        static const std::vector<Asked> all {
            { "could you play my song from the beginning", V::play, {} }, { "ok stop the music now", V::stop, {} }, { "i want to record some vocals", V::record, {} }, { "undo that last thing please", V::undo, {} },
            { "add a dark bass", V::addSynth, { { T::sound, "dark bass" } } }, { "gimme a nasty riddim growl", V::addSynth, { { T::sound, "nasty riddim growl" } } }, { "i need a warm pad", V::addSynth, { { T::sound, "warm pad" } } }, { "make a new synth", V::addSynth, {} },
            { "throw in another drum machine", V::addDrums, {} }, { "add some drums", V::addDrums, {} }, { "new audio track for my voice", V::addAudio, {} }, { "i need a track to record vocals on", V::addAudio, {} },
            { "delete the second synth", V::removeTrack, { { T::track, "second synth" } } }, { "get rid of the pad", V::removeTrack, { { T::track, "pad" } } }, { "make a copy of the lead", V::duplicateTrack, { { T::track, "lead" } } }, { "duplicate my vocals", V::duplicateTrack, { { T::track, "vocals" } } },
            { "rename synth 1 to monster bass", V::renameTrack, { { T::track, "synth 1" }, { T::name, "monster bass" } } }, { "call this track hook", V::renameTrack, { { T::name, "hook" } } },
            { "mute the drums", V::mute, { { T::track, "drums" } } }, { "can you mute my vocals for a sec", V::mute, { { T::track, "vocals" } } }, { "unmute the bass please", V::unmute, { { T::track, "bass" } } }, { "solo the kick", V::solo, { { T::track, "kick" } } }, { "i only want to hear the melody", V::solo, { { T::track, "melody" } } },
            { "the bass is too quiet", V::louder, { { T::track, "bass" } } }, { "turn the vocals up a little", V::louder, { { T::track, "vocals" }, { T::size, "a little" } } }, { "make the kick way louder", V::louder, { { T::track, "kick" }, { T::size, "way" } } }, { "bring the hats down a bit", V::quieter, { { T::track, "hats" }, { T::size, "a bit" } } },
            { "the lead is way too loud", V::quieter, { { T::track, "lead" } } }, { "set the bass volume to -6 db", V::setVolume, { { T::track, "bass" }, { T::value, "-6 db" } } }, { "pan the hats to the left", V::panLeft, { { T::track, "hats" } } }, { "pan synth 2 right a little", V::panRight, { { T::track, "synth 2" } } },
            { "put reverb on my vocals", V::addEffect, { { T::effect, "reverb" }, { T::track, "vocals" } } }, { "slap some ott on the bass", V::addEffect, { { T::effect, "ott" }, { T::track, "bass" } } }, { "add delay", V::addEffect, { { T::effect, "delay" } } }, { "give the lead some chorus", V::addEffect, { { T::effect, "chorus" }, { T::track, "lead" } } },
            { "vocals need autotune", V::addEffect, { { T::effect, "autotune" }, { T::track, "vocals" } } }, { "take the reverb off the vocals", V::removeEffect, { { T::effect, "reverb" }, { T::track, "vocals" } } }, { "remove the distortion from synth 1", V::removeEffect, { { T::effect, "distortion" }, { T::track, "synth 1" } } },
            { "turn off the delay on the lead", V::effectOff, { { T::effect, "delay" }, { T::track, "lead" } } }, { "bypass the compressor", V::effectOff, { { T::effect, "compressor" } } },
            { "make the drums swing more", V::turnUp, { { T::track, "drums" }, { T::knob, "swing" } } }, { "turn up the cutoff on the bass", V::turnUp, { { T::knob, "cutoff" }, { T::track, "bass" } } }, { "make the lead brighter", V::turnUp, { { T::knob, "brighter" }, { T::track, "lead" } } }, { "more swing", V::turnUp, { { T::knob, "swing" } } },
            { "a bit less resonance on synth 1", V::turnDown, { { T::knob, "resonance" }, { T::track, "synth 1" } } }, { "too much reverb on the vocals", V::turnDown, {} }, { "set the cutoff to 40 percent", V::setKnob, { { T::knob, "cutoff" }, { T::value, "40 percent" } } }, { "swing to 60", V::setKnob, { { T::knob, "swing" }, { T::value, "60" } } },
            { "change the bass to a filthy growl", V::pickSound, { { T::track, "bass" }, { T::sound, "filthy growl" } } }, { "make synth 2 a soft pluck", V::pickSound, { { T::track, "synth 2" }, { T::sound, "soft pluck" } } }, { "try a different preset", V::nextSound, {} },
            { "write sad chords in f minor", V::writeChords, { { T::mood, "sad" }, { T::key, "f minor" } } }, { "give me a dark chord progression", V::writeChords, { { T::mood, "dark" } } }, { "make a busy bassline", V::writeBass, { { T::pace, "busy" } } }, { "write a melody over the chords", V::writeMelody, {} }, { "generate a simple melody", V::writeMelody, { { T::pace, "simple" } } },
            { "make a trap beat", V::pickBeat, { { T::genre, "trap" } } }, { "give me some house drums", V::pickBeat, { { T::genre, "house" } } }, { "randomize the drums", V::randomBeat, {} }, { "clear the drum pattern", V::clearNotes, {} }, { "use a hip hop kit", V::pickKit, { { T::genre, "hip hop" } } },
            { "set the tempo to 140", V::setTempo, { { T::value, "140" } } }, { "make it 145 bpm", V::setTempo, { { T::value, "145" } } }, { "speed it up a little", V::faster, {} }, { "slow the song down", V::slower, {} }, { "change the key to e minor", V::setKey, { { T::key, "e minor" } } }, { "put it in c sharp minor", V::setKey, { { T::key, "c sharp minor" } } },
            { "sidechain the bass to the kick", V::sidechain, { { T::track, "bass" } } }, { "make the pad pump", V::sidechain, { { T::track, "pad" } } }, { "take the sidechain off the bass", V::sidechainOff, { { T::track, "bass" } } },
            { "open the mixer", V::openWindow, { { T::window, "mixer" } } }, { "show me the piano roll", V::openWindow, { { T::window, "piano roll" } } }, { "close the mixer", V::closeWindow, { { T::window, "mixer" } } }, { "turn off the metronome", V::metronome, {} }, { "loop this part", V::clipMode, {} },
            { "make the beat 4 bars long", V::setLength, { { T::value, "4" } } }, { "move the melody up an octave", V::transposeUp, { { T::track, "melody" } } }, { "transpose the bass down 5 semitones", V::transposeDown, { { T::track, "bass" }, { T::value, "5" } } },
            { "save my project", V::save, {} }, { "export the song as a wav", V::exportSong, {} }, { "is my mix too loud", V::checkLoudness, {} }, { "how loud is my song", V::checkLoudness, {} }, { "is there too much bass in the mix", V::checkBalance, {} }, { "what can you do", V::whatCanYouDo, {} },
            // Slang and typos
            { "yo chuck sum revrb on da vocals", V::addEffect, { { T::effect, "revrb" }, { T::track, "vocals" } } }, { "trun the bass up", V::louder, { { T::track, "bass" } } }, { "mke a trap beet", V::pickBeat, { { T::genre, "trap" } } }, { "ad a drak bass", V::addSynth, {} }, { "side chain teh bass", V::sidechain, { { T::track, "bass" } } }, { "bro turn the drumz down", V::quieter, {} }, { "slow it down sum", V::slower, {} },
            { "crank the distorsion", V::turnUp, {} }, { "cna you solo the snare", V::solo, { { T::track, "snare" } } }, { "temp to 150", V::setTempo, { { T::value, "150" } } },
            // Nothing Deadbeat can do
            { "whats the weather today", V::unknown, {} }, { "tell me something funny", V::unknown, {} }, { "order some tacos", V::unknown, {} }, { "hello there", V::unknown, {} }, { "who won the super bowl", V::unknown, {} }, { "you are really cool", V::unknown, {} }, { "text my brother", V::unknown, {} }, { "my dog is sleeping", V::unknown, {} } };
        return all;
    }

    struct Question { const char* typed; assistant::Topic topic; };
    static const std::vector<Question>& getQuestions()
    {
        using T = assistant::Topic;
        static const std::vector<Question> all {
            { "how do i sidechain?", T::sidechain }, { "how do i make my bass duck when the kick plays", T::sidechain }, { "how can i record my voice", T::record }, { "how do i hear my own voice while recording", T::monitor }, { "why is my mic delayed when i record, how do i fix latency", T::latency }, { "how do i add another synth", T::addTrack },
            { "how do i put effects on my vocals", T::addEffect }, { "how do i change the order of my effects", T::order }, { "how do i make a send track", T::sends }, { "how do i automate the filter", T::automation }, { "how do i export my song", T::exportSong }, { "how do i save my vocal chain", T::saveChain }, { "how do i save a synth sound", T::savePatch },
            { "how do i loop a section", T::loop }, { "how do i paste a pattern", T::copyClip }, { "how do i trim a recording", T::resizeClip }, { "how do i stretch audio", T::stretch }, { "how do i keep my vocals in time if i change the bpm", T::tempoLock }, { "how do i pitch my vocals down", T::pitchClip }, { "how do i get rid of background noise", T::denoise },
            { "how do i merge my clips", T::consolidate }, { "how do i chop a vocal", T::split }, { "how do i use my own drum samples", T::drumSounds }, { "how do i make the kick shorter", T::sampler }, { "whats the swing knob", T::swing }, { "how do i do triplets", T::triplets }, { "how do i make hi hat rolls", T::rolls }, { "how do i make my beat 8 bars", T::longerBeat },
            { "how do i change the key of the song", T::key }, { "how do i change the bpm", T::tempo }, { "what is the matrix", T::matrix }, { "how do i make a wobble bass", T::lfo }, { "how do i import wavetables", T::wavetables }, { "what is a graintable", T::graintables }, { "what does the comb filter do", T::combs }, { "how do i turn off effects in a preset", T::synthEffects },
            { "how does the dynamic eq work", T::dynamicEq }, { "what is linear phase", T::linearPhase }, { "what is lufs", T::loudness }, { "how do i check my tonal balance", T::balance }, { "how do i use autotune", T::autoTune }, { "how do i make a robot voice", T::vocoder }, { "how do i stream to discord", T::stream }, { "how do i connect my midi keyboard", T::midi },
            { "how do i change the colors", T::looks }, { "what are the keyboard shortcuts", T::shortcuts }, { "how do i make a riddim bass", T::riddim }, { "how do i turn on the click track", T::metronome } };
        return all;
    }

    void runTest() override
    {
        using namespace assistant;
        juce::MemoryBlock data;
        Reader reader;
        beginTest ("It loads, and won't load anything damaged");
        expect (getModel().loadFileAsData (data) && reader.load (data.getData(), data.getSize()));
        expect (data.getSize() < 1024 * 1024, "small");
        expect (! Reader().load (data.getData(), data.getSize() - 1) && ! Reader().load ("rubbish", 7));

        beginTest ("Requests it has never seen");
        int right = 0, exact = 0, details = 0, wrongButSure = 0;
        for (const auto& a : getAsked())
        {
            const auto all = reader.read (a.typed);
            const auto r = all.empty() ? Request {} : all.front();
            const auto isRight = all.size() == 1 && r.verb == a.verb;
            right += isRight;
            wrongButSure += ! isRight && r.sure > 0.6f && r.verb != Verb::unknown;
            juce::String missed;
            for (const auto& [tag, words] : a.words)
            {
                ++details;
                if (r[tag] == words)
                    ++exact;
                else
                    missed << " [" << (int) tag << ": \"" << r[tag] << "\" for \"" << words << "\"]";
            }
            if (! isRight || missed.isNotEmpty())
                logMessage ("    " + juce::String (isRight ? "ok   " : "WRONG ") + a.typed + " -> " + juce::String ((int) r.verb) + " for " + juce::String ((int) a.verb) + ", " + juce::String (r.sure, 2) + ", " + juce::String ((int) all.size()) + missed);
        }
        const auto share = [] (int a, int b) { return 100.0 * a / b; };
        const auto asked = (int) getAsked().size();
        logMessage ("    " + juce::String (right) + " of " + juce::String (asked) + " requests right, " + juce::String (exact) + " of " + juce::String (details) + " details right, " + juce::String (wrongButSure) + " wrong but sure");
        expect (share (right, asked) >= 92.0);
        expect (share (exact, details) >= 88.0);
        expect (share (wrongButSure, asked) <= 5.0);

        beginTest ("Questions it has never seen");
        right = 0;
        for (const auto& q : getQuestions())
        {
            const auto all = reader.read (q.typed);
            const auto isRight = all.size() == 1 && all[0].topic == q.topic;
            right += isRight;
            if (! isRight)
                logMessage ("    WRONG " + juce::String (q.typed) + " -> topic " + (all.empty() ? juce::String ("none") : juce::String ((int) all[0].topic) + ", verb " + juce::String ((int) all[0].verb) + ", " + juce::String (all[0].sure, 2) + ", " + juce::String ((int) all.size())));
        }
        logMessage ("    " + juce::String (right) + " of " + juce::String ((int) getQuestions().size()) + " questions right");
        expect (share (right, (int) getQuestions().size()) >= 92.0);

        beginTest ("Several requests at once, and how long it takes");
        const auto check = [&] (const char* typed, std::vector<Verb> verbs)
        {
            const auto all = reader.read (typed);
            auto same = all.size() == verbs.size();
            juce::String got;
            for (size_t i = 0; i < all.size(); ++i)
            {
                same = same && all[i].verb == verbs[i];
                got << (int) all[i].verb << " \"" << all[i].typed << "\" ";
            }
            expect (same, juce::String (typed) + " -> " + got);
        };
        check ("add a dark bass and put OTT on it", { Verb::addSynth, Verb::addEffect });
        check ("set the tempo to 145, change the key to f minor and make a riddim beat", { Verb::setTempo, Verb::setKey, Verb::pickBeat });
        check ("mute the drums then solo the bass", { Verb::mute, Verb::solo });
        check ("write sad chords and a melody", { Verb::writeChords, Verb::writeMelody });
        check ("turn the vocals up and add some reverb", { Verb::louder, Verb::addEffect });
        check ("add a synth and write a bassline", { Verb::addSynth, Verb::writeBass });
        const auto began = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 100; ++i)
            reader.read ("set the tempo to 145, change the key to f minor and make a riddim beat");
        const auto each = (juce::Time::getMillisecondCounterHiRes() - began) / 100.0;
        logMessage ("    " + juce::String (each, 2) + " ms a request, " + juce::String ((int) data.getSize() / 1024) + " KB");
        expect (each < 20.0);
        for (const auto* odd : { "", " ", "?????", "%%%%", "a", "\xf0\x9f\x98\x80", "123456789012345678901234567890" })
            reader.read (odd);
        reader.read (std::string (5000, 'x') + std::string (5000, ' ') + "bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass bass");
    }
};

static AssistantTests assistantTests;

} // namespace deadbeat
