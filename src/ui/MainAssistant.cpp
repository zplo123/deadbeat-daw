// The parts of the main window that do what's typed into the box on the toolbar.
#include "MainComponent.h"
#include "engine/Loudness.h"
#include "BinaryData.h"

namespace deadbeat
{

using namespace assistant;

void MainComponent::startAssistant()
{
    addChildComponent (reply);
    addChildComponent (pointer);
    reply.setAlwaysOnTop (true);
    pointer.setAlwaysOnTop (true);
    const auto isReady = reader.load (BinaryData::assistant_bin, (size_t) BinaryData::assistant_binSize);
    jassert (isReady);
    nav.ask.setEnabled (isReady);
    nav.ask.onLeave = [this] { grabKeyboardFocus(); };
    nav.ask.onAsk = [this] (const juce::String& typed) { waiting.clear(); ask (typed); };
    reply.onChoice = [this] (int i)
    {
        // Whatever else was asked for comes after it
        const auto choice = choices[(size_t) i];
        auto all = choice.meant ? std::vector { *choice.meant } : reader.read (choice.request.toStdString());
        for (auto& r : all)
            if (choice.meant.has_value() || all.size() == 1)
                r.sure = 1.0f;
        all.insert (all.end(), waiting.begin(), waiting.end());
        carryOut (std::move (all));
    };
}

void MainComponent::ask (const juce::String& what)    { carryOut (reader.read (what.toStdString())); }

bool MainComponent::useKit (Project& p, int machine, const juce::String& genre)
{
    if (genre == "starter")
    {
        fillStarterKit (p, machine);
        return true;
    }
    if (library == nullptr)
        return false;
    std::vector<int> found;
    auto least = 0.72;
    for (int i = 0; i < (int) library->genres.size(); ++i)
        if (const auto& g = library->genres[(size_t) i]; g.hasDrums)
        {
            const auto like = genre.isEmpty() ? 1.0 : Doer::alike (genre, g.name);
            if (like > least && genre.isNotEmpty())
                found.clear();
            if (like >= least)
            {
                least = like;
                found.push_back (i);
            }
        }
    if (found.empty())
        return false;
    const auto pick = found[(size_t) random.nextInt ((int) found.size())];
    for (int pad = 0; pad < numPads; ++pad)
        if (const auto* s = library->pickFor (pad, pick, random))
        {
            p.kits[(size_t) machine][(size_t) pad].path = s->path;
            p.kits[(size_t) machine][(size_t) pad].resetTrim();
        }
    return true;
}

void MainComponent::carryOut (std::vector<Request> requests)
{
    constexpr auto sureEnough = 0.6f;
    choices.clear();
    waiting.clear();
    reply.hide();
    pointer.setVisible (false);

    // A take that's running is finished first, as it is when anything else is pressed
    const auto wasTaking = take != nullptr || takingKeys;
    if (wasTaking)
        endTake();
    if (wasTaking && requests.size() == 1 && (requests[0].verb == Verb::stop || requests[0].verb == Verb::record))
        return;

    shelf.refresh();
    Doer doer { random };
    auto next = document.project;
    auto working = getTrack() != nullptr ? getTrack()->id : 0u;
    const auto keep = [&]
    {
        if (next == document.project)
            return;
        editProject ([&] (Project& p) { p = next; });
        loadPads();
        next = document.project;
    };

    juce::StringArray said, words;
    std::vector<Outcome> after;
    for (size_t i = 0; i < requests.size(); ++i)
    {
        const auto& r = requests[i];
        const auto stopHere = [&] { waiting.assign (requests.begin() + (std::ptrdiff_t) i + 1, requests.end()); };
        if (r.sure < sureEnough && r.verb != Verb::unknown)
        {
            said.add ("Did you mean this?");
            for (const auto verb : { r.verb, r.other })
                if (auto meant = r; verb != Verb::help || r.verb == Verb::help)
                {
                    meant.verb = verb;
                    meant.sure = 1.0f;
                    if (const auto name = Doer::describe (meant); name.isNotEmpty())
                        choices.push_back ({ name, {}, meant });
                }
            stopHere();
            break;
        }

        const Doer::Setting setting { working, placeBar, placeBars, &shelf.getPatches(), [this] (Project& p, int machine, const juce::String& genre) { return useKit (p, machine, genre); } };
        auto o = doer.perform (r, next, setting);
        if (r.verb == Verb::checkLoudness)
            if (const auto heard = engine.getLoudness (o.effect); heard != nullptr && heard->get().integrated > -70.0f)
                    o.say = juce::String (heard->get().integrated, 1) + " LUFS so far. Spotify plays songs at -14";
        said.add (o.say);
        if (! o.done && ! o.choices.empty())
        {
            choices = o.choices;
            stopHere();
            break;
        }
        if (! o.done)
            continue;
        if (o.track != 0)
            working = o.track;
        if (o.act == Act::undo || o.act == Act::redo)
        {
            keep();
            undo (o.act == Act::redo);
            next = document.project;
        }
        else
            after.push_back (o);
    }
    keep();
    for (const auto& o : after)
        follow (o);

    for (const auto& c : choices)
        words.add (c.words);
    const auto at = getLocalArea (&nav, nav.ask.getBounds());
    reply.show (said, words, { at.getX(), at.getBottom() + 6 }, juce::jmax (320, at.getWidth()));
}

void MainComponent::follow (const Outcome& o)
{
    if (document.project.song.findTrack (o.track) != nullptr)
        choose (o.track);
    const auto openEditor = [this] (bool wantsSound)
    {
        sound = wantsSound;
        if (const auto* t = getTrack(); sound && t != nullptr && t->kind == Pattern::Kind::drums)
            browseFor (drumShown);
        open (Pop::editor);
    };

    switch (o.act)
    {
        case Act::play:          if (! engine.transport.isPlaying()) togglePlay(); break;
        case Act::stop:          engine.transport.stop(); break;
        case Act::record:        record(); break;
        case Act::playSong:      setSongMode (true); break;
        case Act::playClip:      setSongMode (false); break;
        case Act::save:          document.saveAsync (true, true, {}); break;
        case Act::exportSong:    askWhereToExport(); break;
        case Act::showPlaylist:  open (Pop::playlist); break;
        case Act::showMixer:     open (Pop::mixer); break;
        case Act::showNotes:     openEditor (false); break;
        case Act::showSound:     openEditor (true); break;
        case Act::showSettings:  showSettings (true); break;
        case Act::showAudio:     showAudioSettings(); break;
        case Act::loadKit:       openEditor (false); break;
        case Act::closeWindow:
            if (o.find.contains ("mix"))                                            close (Pop::mixer);
            else if (o.find.contains ("setting"))                                   showSettings (false);
            else if (o.find.contains ("play"))                                      close (Pop::playlist);
            else if (o.find.isNotEmpty() && isOpen (Pop::editor))                   close (Pop::editor);
            else if (front != Pop::playlist && isOpen (front))                      close (front);
            return;
        case Act::showEffect:
            open (Pop::mixer);
            // A drum by itself may not have its strip out
            for (int t = 0; t < tracks::firstDrums; ++t)
                for (const auto& e : document.project.mixer.tracks[(size_t) t].effects)
                    if (e.id == o.effect && ! eachDrum.getToggleState())
                        eachDrum.onClick();
            mixer.showEffect (o.effect);
            break;
        case Act::undo: case Act::redo: case Act::metronome: case Act::none: break;
    }
    if (o.find.isNotEmpty())
        if (auto* found = Pointer::find (*this, o.find))
            pointer.pointAt (*found);
}

} // namespace deadbeat
