#pragma once

#include "assistant/Doer.h"
#include "engine/DrumPatterns.h"

namespace deadbeat
{

// What happens to a project when each thing is asked for, from the words to the change
struct DoerTests final : juce::UnitTest
{
    DoerTests() : UnitTest ("Doer") {}

    void runTest() override
    {
        using namespace assistant;
        using Kind = Pattern::Kind;
        juce::MemoryBlock data;
        Reader reader;
        beginTest ("The model loads");
        expect (juce::File (DEADBEAT_ASSETS).getChildFile ("assistant.bin").loadFileAsData (data) && reader.load (data.getData(), data.getSize()));

        juce::Random random (7);
        Doer doer (random);
        Project p = Project::fresh();
        Doer::Setting setting;
        setting.chosen = p.song.tracks.back().id;
        Outcome last;
        const auto say = [&] (const char* typed)
        {
            for (const auto& r : reader.read (typed))
            {
                if (r.sure < 0.6f && r.verb != Verb::unknown)
                {
                    last = {};                       // it would ask
                    last.say = "Did you mean " + Doer::describe (r);
                }
                else
                    last = doer.perform (r, p, setting);
                p.song.tidy();
                if (last.track != 0)
                    setting.chosen = last.track;
                logMessage ("    \"" + juce::String (typed) + "\" -> " + (last.done ? "" : "NO: ") + last.say + " (" + juce::String ((int) r.verb) + ", " + juce::String (r.sure, 2) + ")");
            }
            return last.done;
        };
        const auto track = [&] (std::uint32_t id) -> const Track& { return *p.song.findTrack (id); };
        const auto strip = [&] (std::uint32_t id) -> TrackSettings& { return p.mixer.tracks[(size_t) tracks::getChannel (track (id))]; };
        const auto patchOf = [&] (std::uint32_t id) -> SynthPatch& { return p.synths[(size_t) track (id).slot]; };
        const auto groupOf = [] (const juce::String& patch)
        {
            for (const auto& g : SynthPatch::groups())
                for (const auto& each : g.patches)
                    if (each.name == patch)
                        return g.name;
            return juce::String();
        };

        beginTest ("Tracks, sounds and effects");
        auto count = p.song.tracks.size();
        expect (say ("add a nasty riddim bass and put OTT on it") && p.song.tracks.size() == count + 1);
        const auto bass = setting.chosen;
        expect (groupOf (patchOf (bass).name) == "Riddim" || groupOf (patchOf (bass).name) == "Growls and wobbles", patchOf (bass).name);
        expect (strip (bass).effects.size() == 1 && strip (bass).effects[0].type == EffectType::ott);
        expect (say ("rename it to Big Growl") && track (bass).name == "Big Growl", track (bass).name);
        expect (say ("mute the big growl") && strip (bass).mute);
        expect (say ("unmute it") && ! strip (bass).mute);
        const auto was = strip (bass).gainDb;
        expect (say ("turn the big growl down a little") && strip (bass).gainDb < was && strip (bass).gainDb > was - 3.0);
        expect (say ("set the big growl volume to -9 db") && std::abs (strip (bass).gainDb + 9.0) < 0.01, juce::String (strip (bass).gainDb));
        expect (say ("pan it left") && strip (bass).pan < 0.0);
        expect (say ("put reverb on it") && strip (bass).effects.size() == 2);
        const auto mix = strip (bass).effects[1].values[6];
        expect (say ("more reverb") && strip (bass).effects.size() == 2 && strip (bass).effects[1].values[6] > mix, juce::String ((int) strip (bass).effects.size()));
        expect (say ("take the reverb off") && strip (bass).effects.size() == 1 && strip (bass).effects[0].type == EffectType::ott);
        expect (say ("turn off the ott") && ! strip (bass).effects[0].on);
        for (const auto& [words, type] : std::vector<std::pair<const char*, EffectType>> { { "add smash to the big growl", EffectType::ott }, { "put smash on the big growl", EffectType::ott }, { "slap a smash on the big growl", EffectType::ott },
                                                                                        { "add voice shifter to the big growl", EffectType::altarBoy }, { "put a voice shifter on the big growl", EffectType::altarBoy }, { "add altar boy to the big growl", EffectType::altarBoy } })
        {
            const auto before = p;
            const auto had = strip (bass).effects.size();
            expect (say (words) && strip (bass).effects.size() == had + 1 && strip (bass).effects.back().type == type, words);
            p = before;
        }
        const auto cutoff = patchOf (bass).values[(size_t) param::filter (0, param::cutoff)];
        expect (say ("turn down the cutoff on the big growl") && patchOf (bass).values[(size_t) param::filter (0, param::cutoff)] < cutoff);
        expect (say ("sidechain the big growl to the kick") && strip (bass).duck > 0.3);
        expect (say ("duplicate the big growl") && p.song.tracks.size() == count + 2);
        const auto copy = setting.chosen;
        expect (copy != bass && strip (copy).effects.size() == 1);
        expect (say ("delete it") && p.song.tracks.size() == count + 1 && p.song.findTrack (copy) == nullptr);

        for (const auto& [words, group] : std::vector<std::pair<const char*, const char*>> { { "add an acid bass", "Acid" }, { "add a synth with a bass house sound", "Bass house" }, { "add a synth with a bouncy sound", "Future house and bounce" }, { "add a synth with a deep house sound", "House basses" } })
        {
            const auto before = p;
            const auto had = setting.chosen;
            const auto done = say (words) && track (setting.chosen).kind == Pattern::Kind::notes;
            const auto got = done ? groupOf (patchOf (setting.chosen).name) : juce::String ("nothing");
            expect (got == group, juce::String (words) + ": " + got);
            p = before;
            setting.chosen = had;
        }

        beginTest ("Notes and beats");
        expect (say ("change the key to f minor") && p.song.keyRoot == 5 && p.song.keyMinor);
        expect (say ("set the tempo to 143") && p.bpm == 143.0);
        const auto notesBy = [&] (Note::By by)
        {
            std::vector<Note> all;
            for (const auto& x : p.song.patterns)
                std::copy_if (x.notes.begin(), x.notes.end(), std::back_inserter (all), [=] (const Note& n) { return n.by == by; });
            return all;
        };
        expect (say ("write some sad chords") && ! notesBy (Note::By::chords).empty());
        expect (say ("write a bassline") && ! notesBy (Note::By::bass).empty() && ! notesBy (Note::By::chords).empty());
        expect (say ("write a busy melody") && ! notesBy (Note::By::melody).empty() && ! notesBy (Note::By::bass).empty() && ! notesBy (Note::By::chords).empty());
        for (const auto by : { Note::By::chords, Note::By::bass, Note::By::melody })
            for (const auto& n : notesBy (by))
                expect (p.song.isInKey (n.pitch));
        const auto beat = [&]
        {
            for (const auto& c : p.song.clips)
                if (const auto* t = p.song.findTrack (c.track); t->kind == Kind::drums)
                    return DrumChoice::find (*p.song.find (c.pattern));
            return -1;
        };
        expect (say ("make a trap beat") && beat() >= 0 && juce::String (DrumChoice::all()[(size_t) juce::jmax (0, beat())].genre->name).containsIgnoreCase ("trap"));
        expect (say ("make the drums swing more"));
        expect (std::any_of (p.song.tracks.begin(), p.song.tracks.end(), [] (const Track& t) { return t.kind == Kind::drums && t.swing > 10; }));

        beginTest ("It asks when it has to, and changes nothing until then");
        for (const auto* odd : { "delete the xylophone", "put a sandwich on the bass", "make a polka beat", "give me a bluegrass beat", "order me a pizza", "set the tempo to 9000" })
        {
            const auto before = p.toJson();
            expect (! say (odd) && last.say.isNotEmpty(), odd);
            expect (p.toJson() == before, odd);
        }

        beginTest ("Every question has an answer");
        for (int t = 0; t < numTopics; ++t)
        {
            const juce::String answer (HelpAnswer::get ((Topic) t).say);
            expect (answer.isNotEmpty() && answer != "I don't know that one" && answer.length() < 130, juce::String (t) + ": " + answer);
        }

        beginTest ("Anything at all leaves a project that still works");
        const char* words[] { "add", "bass", "delete", "the", "synth", "reverb", "on", "drums", "louder", "500", "set", "cutoff", "to", "-3", "write", "chords", "f#", "minor", "kick", "swing", "it", "and", "%", "transpose", "up", "12", "bars", "rename", "vocals", "sidechain", "everything", "wider", "duplicate", "master" };
        for (int n = 0; n < 1500; ++n)
        {
            juce::String typed;
            for (int i = 1 + random.nextInt (9); --i >= 0;)
                typed << words[(size_t) random.nextInt ((int) std::size (words))] << " ";
            // Whatever it takes it to mean, sure or not
            for (auto r : reader.read (typed.toStdString()))
            {
                if (random.nextInt (4) == 0)
                    r.verb = (Verb) random.nextInt ((int) Verb::help);
                last = doer.perform (r, p, setting);
                p.song.tidy();
                if (last.track != 0)
                    setting.chosen = last.track;
            }
            if (n % 100 == 0)
            {
                Project back;
                expect (Project::fromJson (p.toJson(), back).wasOk());
                const auto a = juce::StringArray::fromLines (p.toJson()), b = juce::StringArray::fromLines (back.toJson());
                juce::String differs;
                for (int i = 0; i < juce::jmax (a.size(), b.size()) && differs.length() < 160; ++i)
                    if (a[i] != b[i])
                        differs << a[i].trim() << " / " << b[i].trim() << "; ";
                expect (a == b, typed + "-> " + differs);
                p = Project::fresh();
                setting.chosen = p.song.tracks.back().id;
            }
        }
    }
};

static DoerTests doerTests;

} // namespace deadbeat
