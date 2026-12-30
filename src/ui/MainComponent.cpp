#include "MainComponent.h"
#include "engine/DrumPatterns.h"
#include "engine/TableStore.h"

namespace deadbeat
{

namespace
{
    using Kind = Pattern::Kind;
    const juce::String typedLetters { "AWSEDFTGYHUJKOL" };       // laid out like a piano, as in most music programs
    constexpr auto deviceKey = "audioDevice", openingKey = "openingAudioDevice", libraryKey = "sampleFolder", patchesKey = "patchFolder", chainsKey = "mixerPresetFolder", tablesKey = "wavetableFolder", windowKey = "place", edgesKey = "clipEdges", lookKey = "look", gothicKey = "gothicFont", driversKey = "asioDriversUsed";

    // By window: its name, and how small it can be
    struct About { const char* name; juce::Point<int> least; };
    const std::array<About, MainComponent::numPops> about { { { "Playlist", { 780, 240 } }, { "Editor", { 1000, 360 } }, { "Mixer", { 1000, 446 } }, { "Shaper Cox", { 980, 434 } },
                                                                 { "Dynamic EQ", { 940, 400 } }, { "Tonal Balance", { 620, 320 } }, { "Loudness Meter", { 760, 360 } } } };

    // Everything on the playlist and in the list of sounds that can look different, so turning a knob doesn't draw the whole song again
    bool looksSame (const Project& a, const Project& b)
    {
        return a.song == b.song && a.bpm == b.bpm
            && std::equal (a.synths.begin(), a.synths.end(), b.synths.begin(), b.synths.end(), [] (const SynthPatch& x, const SynthPatch& y) { return x.name == y.name; })
            && std::equal (a.mixer.tracks.begin(), a.mixer.tracks.end(), b.mixer.tracks.begin(), b.mixer.tracks.end(), [] (const TrackSettings& x, const TrackSettings& y) { return x.mute == y.mute && x.solo == y.solo; });
    }

    int getBarAfter (int step)                            { return (step + stepsPerBar - 1) / stepsPerBar; }

    juce::String getPlaceText (const Clip& c)
    {
        const auto first = c.start / stepsPerBar + 1, end = getBarAfter (c.getEnd());
        return (end <= first ? "Bar " + juce::String (first) : "Bars " + juce::String (first) + "-" + juce::String (end)) + (c.muted ? " (muted)" : "");
    }

    // The mixer's starts afresh, since it needs more room than it used to
    juce::String getPlaceKey (int pop)                     { return pop == (int) MainComponent::Pop::mixer ? juce::String ("mixerPlace") : windowKey + juce::String (pop); }

    juce::String getBarsText (int bars)                    { return juce::String (bars) + (bars == 1 ? " bar" : " bars"); }
}

MainComponent::MainComponent (juce::PropertiesFile& s, bool openAudio) : settings (s), document (s),
    shelf (s.getValue (patchesKey).isNotEmpty() ? juce::File (s.getValue (patchesKey)) : PatchShelf::getUsualFolder()),
    chains (s.getValue (chainsKey).isNotEmpty() ? juce::File (s.getValue (chainsKey)) : ChainShelf::getUsualFolder())
{
    if (const auto tables = s.getValue (tablesKey); tables.isNotEmpty())
        TableStore::get().setFolder (tables);
    synthView.refreshTables();

    // Gothic became the font, once, for looks saved before that too
    if (! settings.getBoolValue (gothicKey))
    {
        const auto change = [this] (const juce::String& key)
        {
            if (const auto saved = settings.getValue (key); saved.isNotEmpty())
            {
                auto look = theme::Look::fromString (saved);
                look.font = theme::Look::gothic;
                settings.setValue (key, look.toString());
            }
        };
        change (lookKey);
        for (const auto* style : theme::Look::styles)
            change (lookKey + juce::String (style));
        settings.setValue (gothicKey, true);
    }
    theme::apply (theme::Look::fromString (settings.getValue (lookKey)));
    lookPanel.refresh();
    for (auto* child : std::initializer_list<juce::Component*> { &header, &nav, &desk })
        addAndMakeVisible (child);
    addChildComponent (lookPanel);
    lookPanel.setAlwaysOnTop (true);
    lookPanel.onChange = [this] (const theme::Look& look) { setLook (look); };
    lookPanel.getLast = [this] (int style)
    {
        const auto last = settings.getValue (lookKey + juce::String (theme::Look::styles[(size_t) style]));
        return last.isEmpty() ? theme::Look::usual (style) : theme::Look::fromString (last);
    };
    lookPanel.onClose = [this] { showSettings (false); };
    nav.onSettings = [this] { showSettings (! lookPanel.isVisible()); };
    nav.onTip = [this] { onWebPage (juce::URL ("https://streamelements.com/spaghettisauce123_/tip")); };
    startAssistant();
    desk.addMouseListener (this, true);

    // Along the top
    nav.onWindow = [this] (int window) { toggle ((Pop) window); };
    nav.onUndo = [this] (bool redo) { undo (redo); };
    nav.onMetronome = [this] (bool on) { editProject ([on] (Project& p) { p.metronome = on; }); };
    nav.onAdd = [this] { showAddMenu (nav.addButton); };
    header.onFile = [this] { showFileMenu(); };
    header.onPlay = [this] { togglePlay(); };
    header.onStop = [this] { endTake(); engine.transport.stop(); engine.silence(); songStart = clipStart = 0.0; };
    header.onMode = [this] (bool song) { setSongMode (song); };
    header.onAudioSettings = [this] { showAudioSettings(); };
    header.onKey = [this] { showKeyMenu(); };
    header.onTempo = [this] (double bpm)
    {
        editProject ([bpm] (Project& p) { p.bpm = juce::jlimit (Project::minBpm, Project::maxBpm, std::round (bpm * 100.0) / 100.0); });
    };

    synthView.onAddTables = [this] { addTables(); };
    synthView.onShowTables = [] { TableStore::get().getFolder().revealToUser(); };

    // The windows
    const std::array<juce::Component*, numPops> contents { &playlist, &editor, &mixer, &mixer.shaper, &mixer.eq, &mixer.tonalBalance, &mixer.loudness };
    for (size_t i = 0; i < pops.size(); ++i)
    {
        pops[i] = std::make_unique<PopWindow> (about[i].name, *contents[i], about[i].least);
        desk.addChildComponent (*pops[i]);
        pops[i]->onClose = [this, i] { close ((Pop) i); };
        pops[i]->onMoved = [this, i] { settings.setValue (getPlaceKey ((int) i), pops[i]->getState()); };
    }

    const auto turn = [this] (bool wantsSound)
    {
        if (const auto* t = getTrack(); t == nullptr || t->kind != Kind::audio)
            return openSide (wantsSound);
        sound = wantsSound;                                 // a recording, or the mic
        showEditor();
    };
    theme::setKind ({ &notesTab, &soundTab, &eachDrum }, theme::Key::toggle);
    theme::setKind ({ &clipButton, &lengthButton }, theme::Key::screen);
    setUpButton (desk, notesTab, "What it plays (F7)", [turn] { turn (false); });
    setUpButton (desk, soundTab, "How it sounds: a synth's knobs, or the sound of each drum (F8)", [turn] { turn (true); });
    setUpButton (desk, clipBefore, "This sound's clip before this one", [this] { stepClip (-1); });
    setUpButton (desk, clipButton, "The clip you're working on, by where it is in the song. Click for its others, or to name, copy, mute or delete it", [this] { showClipMenu(); });
    setUpButton (desk, clipAfter, "This sound's clip after this one", [this] { stepClip (1); });
    setUpButton (desk, clipNew, "Start a new, empty clip after this one", [this] { addClip(); });
    setUpButton (desk, lengthButton, "How long this is before it repeats", [this] { showLengthMenu(); });
    notesTab.setTitle ("What it plays");
    soundTab.setTitle ("How it sounds");
    clipBefore.setTitle ("Previous clip");
    clipButton.setTitle ("Choose clip");
    clipAfter.setTitle ("Next clip");
    clipNew.setTitle ("New clip");
    lengthButton.setTitle ("Pattern length");
    editor.onChoose = [this] (std::uint32_t track) { choose (track); };
    editor.onMenu = [this] (std::uint32_t track, juce::Component& near) { showTrackMenu (track, near); };
    editor.onRename = [this] (std::uint32_t track, juce::Component& near) { renameTrack (track, near); };
    editor.onAdd = [this] { showAddMenu (editor.addButton); };
    editor.onStart = [this] { startClip(); };
    setUpButton (mixerTools, eachDrum, "Give each drum its own strip, with its own volume and effects", [this]
    {
        eachDrum.setToggleState (! eachDrum.getToggleState(), juce::dontSendNotification);
        shown.reset();
        applyProject();
    });
    setUpButton (mixerTools, newSend, "Creates a send: one reverb, delay or anything else that every track can share. Tracks then get a knob for how much goes to it", [this] { showSendMenu(); });
    newSend.setBounds (0, 0, getButtonWidth (newSend.getButtonText()), 28);
    eachDrum.setBounds (newSend.getRight() + 6, 0, getButtonWidth (eachDrum.getButtonText()), 28);
    mixerTools.setSize (eachDrum.getRight(), 28);
    at (Pop::mixer).setExtra (mixerTools, mixerTools.getWidth());

    playlist.onEdit = [this] (std::function<void (Project&)> change) { editProject (std::move (change)); };
    playlist.onChooseClip = [this] (std::uint32_t clip) { chooseClip (clip); };
    playlist.onOpenClip = [this] (std::uint32_t clip) { chooseClip (clip); openFromPlaylist (false); };
    playlist.setEdges (settings.getIntValue (edgesKey) == PlaylistView::repeat ? PlaylistView::repeat : PlaylistView::extend);     // never opens ready to stretch things
    playlist.onEdges = [this] (int how) { settings.setValue (edgesKey, how); };
    playlist.onConsolidate = [this] (const std::set<std::uint32_t>& clips) { consolidate (clips); };
    playlist.onOpenTrack = [this] (std::uint32_t track)
    {
        choose (track);
        openFromPlaylist (getTrack()->kind != Kind::drums);      // a drum machine shows its beat and its drums together
    };
    playlist.onTrackMenu = [this] (std::uint32_t track, juce::Component& near) { showTrackMenu (track, near); };
    playlist.onRenameTrack = [this] (std::uint32_t track, juce::Component& near) { renameTrack (track, near); };
    mixer.onRename = [this] (int channel, juce::Component& near)
    {
        for (const auto& t : document.project.song.tracks)
            if (tracks::getChannel (t) == channel)
                return renameTrack (t.id, near);
    };
    mixer.onPresets = [this] (int channel, juce::Component& near) { showChainMenu (channel, near); };
    mixer.onSavePreset = [this] (int channel, juce::Component& near) { saveChain (channel, near); };
    playlist.onAddTrack = [this] (juce::Component& near) { showAddMenu (near); };
    playlist.onSeek = [this] (double step) { seekSong (step / 4.0); };

    drums.onChooseSound = [this] (int pad)
    {
        // The same drum again puts its sounds away
        if (isEditing (Kind::drums, true) && drumShown == pad)
            return browser.onClose();
        browseFor (pad);
        browser.editor.onAudition();
    };
    drums.onHit = [this] (int pad, int step, int times) { editPattern ([=] (Pattern& p) { p.setHit (pad, step, times); }); };
    drums.onGrid = [this] (int pad, int steps) { editPattern ([=] (Pattern& p) { p.rows[(size_t) pad].setSteps (steps); }); };
    drums.clearButton.onClick = [this] { editPattern ([] (Pattern& p) { for (auto& row : p.rows) row.hits.clear(); }); };
    drums.onSwing = [this] (int percent) { editSong ([=, id = chosen] (Song& s) { if (auto* t = s.findTrack (id)) t->swing = percent; }); };
    drums.onCopyBar = [this] (int from, int to)
    {
        editPattern ([=] (Pattern& p)
        {
            for (auto& row : p.rows)
                for (int i = 0; i < row.steps; ++i)
                    row.set (to * row.steps + i, from < 0 ? 0 : row.get (from * row.steps + i));
        });
    };
    drums.kitButton.onClick = [this] { showKitMenu(); };
    drums.beatsButton.onClick = [this] { showBeatsMenu(); };
    drums.onStepBeat = [this] (int by)
    {
        // From the one it plays, or the last one if that has been changed since
        const auto count = (int) DrumChoice::all().size();
        useBeat (lastBeat < 0 ? (by > 0 ? 0 : count - 1) : (lastBeat + by + count) % count);
    };
    drums.onRandomize = [this] { editPattern ([this] (Pattern& p) { randomize (p, random); }); };

    browser.onClose = [this] { sound = false; showEditor(); };
    browser.onChooseFolder = [this] { chooseLibraryFolder(); };
    browser.onAudition = [this] (const juce::String& path) { auditionSample (path); };
    browser.onUse = [this] (const juce::String& path) { useSample (path); };
    browser.editor.onAudition = [this]
    {
        if (const auto* c = getLast (Kind::drums))
            auditionHit (samples[(size_t) c->slot][(size_t) drumShown], document.project.kits[(size_t) c->slot][(size_t) drumShown]);
    };
    browser.editor.onEdit = [this] (std::function<void (PadSettings&)> change)
    {
        if (const auto* c = getLast (Kind::drums))
            editProject ([&, slot = (size_t) c->slot] (Project& p) { change (p.kits[slot][(size_t) drumShown]); });
    };

    roll.onEdit = curve.onEdit = [this] (std::function<void (Song&)> change) { editSong (std::move (change)); };
    roll.onWrite = [this] (std::function<void (Song&)> change, bool isChords)
    {
        editProject ([&] (Project& p)
        {
            change (p.song);
            if (isChords && synthShown >= 0)      // one that plays a note at a time would only play one of each chord
                p.synths[(size_t) synthShown].mono = false;
        });
    };
    roll.onAudition = [this] (const std::vector<int>& pitches, int volume) { if (synthShown >= 0) engine.auditionNotes (synthShown, pitches, volume); };
    roll.onSeek = [this] (double step)
    {
        const auto* clip = getClip();
        if (clip == nullptr)
            return;
        setSongMode (false);
        clipStart = juce::jlimit (0.0, placeBars * 4.0, (clip->start - clip->offset + step) / 4.0 - placeBar * 4.0);
        engine.transport.seek (clipStart);
    };

    synthView.onEdit = [this] (std::function<void (SynthPatch&)> change) { editSynth (std::move (change)); };
    synthView.onKey = [this] (int pitch, int volume)
    {
        const auto beat = engine.transport.getBeat();
        if (screenKey >= 0)
            takeKey (screenKey, 0, beat);
        screenKey = pitch;
        engine.holdKey (synthShown, pitch, volume);
        takeKey (pitch, volume, beat);
    };
    synthView.getSound = [this] (std::uint32_t effect) { return engine.getSound (effect); };
    synthView.onKeysUp = [this]
    {
        engine.releaseKeys();
        takeKey (std::exchange (screenKey, -1), 0, engine.transport.getBeat());
    };
    synthView.onPatchMenu = [this] (juce::Component& near) { showPatchMenu (near); };
    synthView.onSavePatch = [this] (const juce::String& name) { savePatch (name); };
    synthView.onStepPatch = [this] (int by)
    {
        shelf.refresh();
        const auto count = (int) shelf.getPatches().size(), now = shelf.find (document.project.synths[(size_t) synthShown].name);
        loadPatch (now < 0 ? 0 : (now + by + count) % count);
    };
    mixer.onWindow = [this] (int window, bool show)
    {
        const auto pop = (Pop) ((int) Pop::effects + window);
        at (pop).setHeading (mixer.getTitle (window));
        show ? open (pop) : close (pop);
    };
    mixer.onRemoveSend = [this] (int channel) { editProject ([channel] (Project& p) { p.removeSend (channel); }); };
    mixer.onEdit = [this] (std::function<void (MixerSettings&)> change) { editProject ([&] (Project& p) { change (p.mixer); }); };

    document.onLoaded = [this]
    {
        endTake();
        engine.transport.stop();
        sounds.clear();
        askedFor.clear();
        missing.clear();
        wantsStarterKit = false;
        history.clear();
        playlist.forgetPick();
        chosen = current = 0;
        last = {};
        lastSlot = {};
        placeBar = 0;
        placeBars = 4;
        sound = false;
        songStart = clipStart = 0.0;
        shown.reset();
        applyProject();
        loadPads();
        for (int i = numPops; --i >= 0;)
            close ((Pop) i);
        open (Pop::playlist);

        // A blank one opens where there's something to click straight away
        const auto& patterns = document.project.song.patterns;
        const auto isBlank = std::all_of (patterns.begin(), patterns.end(), [] (const Pattern& p) { return (p.kind == Kind::drums || p.kind == Kind::notes) && p.isEmpty(); });
        setSongMode (! isBlank);
        if (isBlank)
            open (Pop::editor);
    };
    document.addChangeListener (this);
    devices.addChangeListener (this);

    startStudio (openAudio);
    applyProject();
    if (openAudio)
        startAudio();
    loadPads();
    wantsStarterKit = true;

    // A folder that's gone, such as the last version's, makes way for the drums that came with this one
    const juce::File savedFolder (settings.getValue (libraryKey)), bundled = SampleLibrary::findBundledFolder();
    scanLibrary (savedFolder == juce::File() ? SampleLibrary::findDefaultFolder() : savedFolder.isDirectory() || ! bundled.isDirectory() ? savedFolder : bundled);
    setWantsKeyboardFocus (true);
    setSize (1440, 900);
    open (Pop::playlist);
    open (Pop::editor);                           // so there's something to click straight away
    startTimerHz (60);
}

MainComponent::~MainComponent()
{
    closing = true;
    workers.removeAllJobs (true, 10000);
    if (take != nullptr)
    {
        engine.stopRecording();
        take->finish();
    }
    mirror.close();
    midi = nullptr;
    delete audioWindow.getComponent();
    devices.removeChangeListener (this);
    document.removeChangeListener (this);
    devices.removeAudioCallback (&engine);
    devices.closeAudioDevice();
}

void MainComponent::startAudio()
{
    // If the last run died while opening a driver, don't let the same driver kill this one too
    const auto lastOpenFailed = settings.getBoolValue (openingKey);
    const auto saved = lastOpenFailed ? nullptr : settings.getXmlValue (deviceKey);

    // There used to be a second fast kind, which kept the mic from other programs
    if (saved != nullptr && saved->getStringAttribute ("deviceType").startsWith (FastAudioType::name))
        saved->setAttribute ("deviceType", FastAudioType::name);

    settings.setValue (openingKey, true);
    settings.saveIfNeeded();
    juce::String error;
    const auto isOpen = [this] { auto* device = devices.getCurrentAudioDevice(); return device != nullptr && device->isOpen(); };
    if (saved == nullptr && ! lastOpenFailed)
    {
        // The usual Windows audio is slow enough to put a singer off, so it's only for when the fast kind won't open
        devices.getAvailableDeviceTypes();
        devices.setCurrentAudioDeviceType (FastAudioType::name, false);
        juce::AudioDeviceManager::AudioDeviceSetup quick;
        quick.bufferSize = FastAudioType::steadyBuffer;
        error = devices.initialise (2, 2, nullptr, true, {}, &quick);
        if (error.isNotEmpty() || ! isOpen())
            devices.setCurrentAudioDeviceType ("Windows Audio", false);
    }
    if (! isOpen())
        error = devices.initialise (2, 2, saved.get(), true);
    settings.setValue (openingKey, false);
    if (isOpen() && devices.getCurrentAudioDeviceType() == "ASIO" && ! settings.containsKey (driversKey))
        settings.setValue (driversKey, devices.getCurrentAudioDevice()->getName());          // picked before, so its buffer is already up to you
    settings.saveIfNeeded();

    devices.addAudioCallback (&engine);
    updateDevice();

    if (lastOpenFailed || error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Audio device",
            lastOpenFailed ? "Deadbeat closed unexpectedly while opening your audio driver last time, so it's using the Windows default. "
                             "Click the audio device box to choose again."
                           : error);
}

void MainComponent::applyProject()
{
    const auto& p = document.project;
    const auto first = ! shown.has_value();

    engine.transport.setTempo (p.bpm);
    engine.metronomeOn = p.metronome || takingKeys;
    header.setTempo (p.bpm);
    header.setKey (p.song.getKeyName());
    nav.setMetronome (p.metronome);

    const auto sameEffects = [] (const SynthPatch& a, const SynthPatch& b) { return a.effects == b.effects && a.effectsOn == b.effectsOn; };
    if (first || p.mixer != shown->mixer || ! std::equal (p.synths.begin(), p.synths.end(), shown->synths.begin(), shown->synths.end(), sameEffects))
        engine.setMixer (p.getPlayedMixer());
    if (first || p.mixer != shown->mixer || p.bpm != shown->bpm || p.song.tracks != shown->song.tracks || p.song.getKeyName() != shown->song.getKeyName())
    {
        std::vector<juce::String> names;
        for (int t = 0; t < tracks::count; ++t)
            names.push_back (p.getTrackName (t));
        newSend.setEnabled (std::find (p.mixer.sends.begin(), p.mixer.sends.end(), false) != p.mixer.sends.end());
        auto notes = 0;
        for (int note = 0; note < 12; ++note)
            notes |= p.song.isInKey (note) ? 1 << note : 0;
        synthView.setSong (p.bpm, notes);
        mixer.setMixer (p.mixer, getChannelsShown(), std::move (names), p.song.getKeyName(), notes, p.bpm);
        for (int w = 0; w < MixerView::numWindows; ++w)
            at ((Pop) ((int) Pop::effects + w)).setHeading (mixer.getTitle (w));
    }

    for (int i = 0; i < maxDrums; ++i)
        if (first || p.kits[(size_t) i] != shown->kits[(size_t) i])
            publishKit (i);
    for (size_t i = 0; i < p.synths.size(); ++i)
        if (first || i >= shown->synths.size() || p.synths[i] != shown->synths[i])
            engine.setSynth ((int) i, p.synths[i]);

    if (first || ! looksSame (p, *shown))
        showSong();
    else if (p.kits != shown->kits || p.synths != shown->synths)
        showEditor();
    loadSounds();
    shown = p;
}

//==============================================================================
void MainComponent::open (Pop p)
{
    // From a sound, straight to its place on the mixer
    if (p == Pop::mixer && front == Pop::editor && isOpen (front))
        if (const auto* t = getTrack(); t != nullptr && tracks::getChannel (*t) >= 0)
            mixer.showTrack (tracks::getChannel (*t));

    // Whatever is being written is what Space should play
    if (const auto* t = getTrack(); p == Pop::editor && ! isOpen (p) && ! engine.transport.isPlaying() && t != nullptr && (t->kind == Kind::drums || t->kind == Kind::notes))
        setSongMode (false);

    at (p).setVisible (true);
    at (p).toFront (false);
    activate (p);
    showEditor();
}

void MainComponent::close (Pop p)
{
    const auto wasOpen = isOpen (p);
    if (p >= Pop::effects)
        mixer.leave ((int) p - (int) Pop::effects);
    at (p).setVisible (false);
    at (p).toBack();                              // so it isn't still on top when the next one asks
    if (p == Pop::editor && wasOpen && ! engine.transport.isPlaying())
        setSongMode (true);

    // On to the next one down
    for (int i = desk.getNumChildComponents(); --i >= 0;)
        for (int other = 0; other < numPops; ++other)
            if (desk.getChildComponent (i) == pops[(size_t) other].get() && isOpen ((Pop) other))
                return activate ((Pop) other);
    activate (p);
}

void MainComponent::toggle (Pop p)
{
    if (isOpen (p) && desk.getChildComponent (desk.getNumChildComponents() - 1) == &at (p))
        close (p);
    else
        open (p);
}

void MainComponent::activate (Pop p)
{
    front = p;
    for (int i = 0; i < numPops; ++i)
        pops[(size_t) i]->setFront ((Pop) i == p);
    for (int i = 0; i < NavBar::numWindows; ++i)
        nav.setOpen (i, isOpen ((Pop) i));
}

juce::Rectangle<int> MainComponent::getUsualPlace (Pop p) const
{
    const auto room = desk.getLocalBounds();
    const auto width = room.getWidth(), height = room.getHeight();
    const auto low = [&] (int w, int h) { return room.withSizeKeepingCentre (juce::jmin (w, width - 16), juce::jmin (h, height - 16)).withBottomY (height - 8); };
    switch ((int) p - (int) Pop::effects)
    {
        case MixerView::shaperWindow:    return low (1100, 480).withY (8);                // high up, so the faders are still in reach
        case MixerView::eqWindow:        return low (1080, 480).withY (8);
        case MixerView::tonalWindow:     return low (720, 420).withY (8);
        case MixerView::loudnessWindow:  return low (900, 420).withY (8);
    }
    switch (p)
    {
        case Pop::playlist:
        case Pop::effects:   break;
        case Pop::editor:    return low (1400, juce::jmax (540, height * 72 / 100));      // the top of the song stays in sight
        case Pop::mixer:     return low (1520, 600);
    }
    return room.reduced (60, 30);
}

//==============================================================================
const Track* MainComponent::getTrack() const
{
    const auto& song = document.project.song;
    if (const auto* t = song.findTrack (chosen))
        return t;
    // Undoing a take can remove the line it was on. The one it shared its effects with is next to it.
    if (chosen != 0)
        if (const auto* t = song.findSlot (chosenKind, lastSlot[(size_t) chosenKind]))
            return t;
    return song.tracks.empty() ? nullptr : &song.tracks.front();
}

const Track* MainComponent::getLast (Kind kind) const
{
    const auto& song = document.project.song;
    if (const auto* t = getTrack(); t != nullptr && t->kind == kind)
        return t;
    if (const auto* t = song.findTrack (last[(size_t) kind]))
        return t;
    if (const auto* t = song.findSlot (kind, lastSlot[(size_t) kind]))
        return t;
    const auto found = std::find_if (song.tracks.begin(), song.tracks.end(), [=] (const Track& t) { return t.kind == kind; });
    return found != song.tracks.end() ? &*found : nullptr;
}

const Clip* MainComponent::getClip() const
{
    const auto* t = getTrack();
    if (t == nullptr)
        return nullptr;
    const auto& song = document.project.song;
    if (const auto* c = song.findClip (current); c != nullptr && c->track == t->id)
        return c;
    return song.findClipNear (t->id, placeBar * stepsPerBar, placeBars * stepsPerBar);
}

const Pattern* MainComponent::getPattern() const
{
    const auto* c = getClip();
    return c != nullptr ? document.project.song.find (c->pattern) : nullptr;
}

// Its clip that plays where the last one did, if it has one there
void MainComponent::choose (std::uint32_t id)
{
    const auto* t = document.project.song.findTrack (id);
    if (t == nullptr)
        return;
    if (takingKeys && id != takeTrack)
        endTake();
    if (chosen != id)
        current = 0;
    chosen = last[(size_t) t->kind] = id;
    chosenKind = t->kind;
    lastSlot[(size_t) t->kind] = t->slot;
    if (t->kind == Kind::audio && take == nullptr)
        engine.inputTrack = tracks::getChannel (*t);
    showSong();
}

// The editor shows it if it's open, but doesn't open for it
void MainComponent::chooseClip (std::uint32_t id)
{
    const auto* clip = document.project.song.findClip (id);
    if (clip == nullptr)
        return;
    if (takingKeys && clip->pattern != takePattern)
        endTake();
    if (! isOpen (Pop::editor) && ! engine.transport.isPlaying())
        setSongMode (true);
    chosen = clip->track;
    current = id;
    choose (chosen);
}

void MainComponent::openFromPlaylist (bool wantsSound)
{
    if (! isOpen (Pop::editor) || desk.getChildComponent (desk.getNumChildComponents() - 1) != &at (Pop::editor))
        at (Pop::editor).ignoreDoubleClick();
    sound = wantsSound;
    open (Pop::editor);
}

void MainComponent::openTrack (std::uint32_t id)
{
    choose (id);
    open (Pop::editor);
}

void MainComponent::openSide (bool wantsSound)
{
    if (const auto* t = getTrack(); t == nullptr || t->kind == Kind::audio || t->kind == Kind::automation)
    {
        if (const auto* synth = getLast (Kind::notes))
            choose (synth->id);
        else
            return addTrack (Kind::notes);
    }
    sound = wantsSound;
    if (sound && getTrack()->kind == Kind::drums)
        browseFor (drumShown);
    open (Pop::editor);
}

void MainComponent::stepClip (int by)
{
    const auto* now = getClip();
    if (now == nullptr)
        return;
    std::vector<const Clip*> all;
    for (const auto& c : document.project.song.clips)
        if (c.track == now->track)
            all.push_back (&c);
    std::sort (all.begin(), all.end(), [] (const Clip* a, const Clip* b) { return std::pair (a->start, a->id) < std::pair (b->start, b->id); });
    const auto count = (std::ptrdiff_t) all.size(), at = std::find (all.begin(), all.end(), now) - all.begin();
    chooseClip (all[(size_t) ((at + by + count) % count)]->id);
}

void MainComponent::startClip()
{
    std::uint32_t made = 0;
    editSong ([&] (Song& s) { if (const auto* c = s.addClip (chosen, placeBar * stepsPerBar, juce::jmax (4, placeBars) * stepsPerBar)) made = c->id; });
    chooseClip (made);
}

void MainComponent::addClip()
{
    const auto* now = getClip();
    if (now == nullptr)
        return startClip();
    std::uint32_t made = 0;
    editSong ([&, track = now->track, after = getBarAfter (now->getEnd()) * stepsPerBar, length = juce::jmax ((int) stepsPerBar, now->length)] (Song& s)
    {
        if (const auto start = s.findRoom (track, after, length); start >= 0)
            if (const auto* c = s.addClip (track, start, length))
                made = c->id;
    });
    chooseClip (made);
}

void MainComponent::editPattern (std::function<void (Pattern&)> change)
{
    if (const auto* p = getPattern())
        editSong ([&, id = p->id] (Song& s) { if (auto* found = s.find (id)) change (*found); });
}

double MainComponent::getStepIn (double songStep) const
{
    const auto* clip = getClip();
    const auto* pattern = getPattern();
    if (clip == nullptr || pattern == nullptr)
        return 0.0;
    const auto steps = (double) pattern->getSteps(), into = std::fmod (songStep - clip->start + clip->offset, steps);
    return into < 0.0 ? into + steps : into;
}

// Also for a new choice of track, clip or mode, which aren't part of the project
void MainComponent::showSong()
{
    const auto& p = document.project;
    const auto* synth = getLast (Kind::notes);
    synthShown = synth != nullptr ? synth->slot : -1;
    if (midi != nullptr)
        midi->synth = synthShown;
    if (const auto* t = getTrack())
    {
        chosen = t->id;
        chosenKind = t->kind;
        lastSlot[(size_t) t->kind] = t->slot;
    }

    // The bars that loop are the ones this clip is in. If they change while they play, the beat carries on.
    const auto beat = engine.transport.getBeat(), songBeat = getSongBeat();
    const auto* clip = getClip();
    current = clip != nullptr ? clip->id : 0;
    auto moved = false;
    if (clip != nullptr)
    {
        const auto bar = clip->start / stepsPerBar, bars = juce::jmax (1, getBarAfter (clip->getEnd()) - bar);
        moved = std::exchange (placeBar, bar) != bar;
        moved = std::exchange (placeBars, bars) != bars || moved;
    }

    const auto look = getLook();
    const SoundFinder find = [this] (const AudioFile& a) { return findTreated (a); };
    treatAt = juce::Time::getMillisecondCounter() + 250;    // a moment later, as the tempo may still be moving
    engine.setSong (songMode ? SongPlan::forSong (p.song, find) : SongPlan::forPlace (p.song, placeBar, placeBars, find));
    if (moved)
        clipStart = 0.0;
    if (moved && ! songMode)
    {
        const auto length = placeBars * 4.0, there = songBeat - placeBar * 4.0;
        engine.transport.seek (! engine.transport.isPlaying() ? 0.0 : there >= 0.0 && there < length ? there : std::fmod (beat, length));
    }
    header.setMode (songMode);
    playlist.setLook (look);
    playlist.setProject (p, chosen, current);
    playlist.setLoop (placeBar * stepsPerBar, songMode ? 0 : placeBars * stepsPerBar);
    showEditor();
}

bool MainComponent::isEditing (Kind kind, bool wantsSound) const
{
    const auto* t = getTrack();
    return isOpen (Pop::editor) && t != nullptr && t->kind == kind && sound == wantsSound;
}

void MainComponent::showEditor()
{
    if (! isOpen (Pop::editor))
        return;

    const auto& p = document.project;
    const auto* track = getTrack();
    const auto* clip = getClip();
    const auto* pattern = getPattern();
    patternShown = pattern != nullptr ? pattern->id : 0;

    const auto from = placeBar * stepsPerBar, to = from + placeBars * stepsPerBar;
    std::vector<EditorView::Sound> list;
    for (const auto& t : p.song.tracks)
    {
        constexpr std::array<const char*, 4> kinds { "", "", "", "" };
        const auto channel = tracks::getChannel (t);
        const auto plays = ! t.off && (channel < 0 || ! p.mixer.tracks[(size_t) channel].mute) && std::any_of (p.song.clips.begin(), p.song.clips.end(), [&] (const Clip& c)
        {
            if (c.track != t.id || c.muted || c.start >= to || c.getEnd() <= from)
                return false;
            const auto* what = p.song.find (c.pattern);
            return what != nullptr && (what->kind == Kind::audio || what->kind == Kind::automation || ! what->isEmpty());
        });
        list.push_back ({ t.id, t.name, t.kind == Kind::notes ? p.synths[(size_t) t.slot].name : juce::String (kinds[(size_t) t.kind]), plays, track == &t });
    }
    editor.setSounds (list);

    auto& window = at (Pop::editor);
    if (track == nullptr)
    {
        window.setHeading ("Editor");
        window.setExtra (editorTitle, editorTitle.set ({}));
        return editor.showNothing ("No sounds yet", {});
    }
    window.setHeading (track->name);

    // What goes along the top depends on what's below
    TitleRow::Parts top;
    const auto isDrums = track->kind == Kind::drums, isNotes = track->kind == Kind::notes, isAudio = track->kind == Kind::audio;
    const auto showsClip = clip != nullptr && ! ((isNotes || isAudio) && sound);
    if (isDrums || isNotes || (isAudio && clip != nullptr))
    {
        top = { { &notesTab, 70 }, { &soundTab, 70 } };
        notesTab.setButtonText (isDrums ? "Beat" : isAudio ? "Clip" : "Notes");
        soundTab.setButtonText (isAudio ? "Mic" : "Sound");
        notesTab.setToggleState (! sound, juce::dontSendNotification);
        soundTab.setToggleState (sound, juce::dontSendNotification);
    }
    if (showsClip)
    {
        clipButton.setButtonText (getPlaceText (*clip));
        const auto several = std::count_if (p.song.clips.begin(), p.song.clips.end(), [&] (const Clip& c) { return c.track == track->id; }) > 1;
        clipBefore.setEnabled (several);
        clipAfter.setEnabled (several);
        top.insert (top.end(), { { &clipBefore, 28 }, { &clipButton, 130 }, { &clipAfter, 28 } });
        if (track->kind != Kind::audio)
            top.push_back ({ &clipNew, 30 });
    }
    if (showsClip && isDrums)
        top.insert (top.end(), { { &drums.kitButton, 48 }, { &drums.clearButton, 62 } });
    if (showsClip && (isNotes || isDrums) && pattern != nullptr)
    {
        lengthButton.setButtonText (getBarsText (pattern->bars));
        top.push_back ({ &lengthButton, 80 });
    }
    if (isNotes && sound)
        top.push_back ({ &synthView.getPatchBar(), synthView.getPatchBar().getWidth() });
    window.setExtra (editorTitle, editorTitle.set (top));

    constexpr int listed = 520;                           // the room the list of sounds needs
    const auto least = isDrums ? juce::Point<int> (sound ? 640 + listed : 640, sound ? 620 : 330) : isNotes ? (sound ? juce::Point<int> (1240, 482) : juce::Point<int> (1080, 380)) : juce::Point<int> (980, 460);
    window.setLeast ({ least.x + EditorView::listWidth + 2 * PopWindow::border, least.y + PopWindow::titleHeight + 2 * PopWindow::border });

    if (track->kind == Kind::audio)
    {
        editor.show (&audio);
        audio.showMic (sound || clip == nullptr);          // with nothing on it yet, there's only the mic to see
        audio.setState (getRecordState());
        AudioEditor::Channels channels;                    // every other track it could go through
        for (const auto& t : p.song.tracks)
            if (const auto channel = tracks::getChannel (t); tracks::canTakeAudio (channel) && channel != tracks::getChannel (*track)
                && std::none_of (channels.begin(), channels.end(), [&] (const auto& each) { return each.first == channel; }))
                channels.push_back ({ channel, t.name });
        audio.setSound (pattern, getLook(), channels);
    }
    else if (isNotes && sound)
    {
        editor.show (&synthView);
        synthView.setSynth (p.synths[(size_t) track->slot], track->slot);
        synthView.setTypedKeys (typedLetters, typedLowest);
    }
    else if (pattern == nullptr)
        editor.showNothing (track->name + " has no clips in the song", "Start one at bar " + juce::String (placeBar + 1), isDrums && sound ? &browser : nullptr, listed);
    else if (isDrums)
    {
        editor.show (&drums, sound ? &browser : nullptr, listed);
        drums.setPattern (*pattern, track->swing);
        const auto beat = DrumChoice::find (*pattern);
        drums.setBeatName (beat < 0 ? juce::String() : DrumChoice::all()[(size_t) beat].getName());
        if (beat >= 0)
            lastBeat = beat;
    }
    else if (isNotes)
    {
        editor.show (&roll);
        roll.setSong (p.song, pattern->id);
    }
    else
    {
        editor.show (&curve);
        curve.show (*pattern, p);
    }
    if (isDrums)
        showDrums();
}

void MainComponent::editProject (std::function<void (Project&)> edit)
{
    auto before = document.project;
    edit (document.project);
    document.project.song.tidy();
    if (document.project == before)
        return;

    const auto held = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();
    const auto click = juce::Desktop::getInstance().getMouseButtonClickCounter();
    history.record (std::move (before), joinEdit || (held && click == lastEditClick));
    lastEditClick = held ? click : -1;

    applyProject();
    document.changed();
}

void MainComponent::editSong (std::function<void (Song&)> edit)
{
    editProject ([&] (Project& p) { edit (p.song); });
}

void MainComponent::editSynth (std::function<void (SynthPatch&)> edit)
{
    if (synthShown < 0)
        return;

    auto& patch = document.project.synths[(size_t) synthShown];
    auto next = patch;
    edit (next);
    if (next == patch)
        return;
    if (! isEditing (Kind::notes, true) || ! shown || next.name != patch.name || next.macros != patch.macros)
        return editProject ([&] (Project& p) { p.synths[(size_t) synthShown] = std::move (next); });      // other screens show those names

    // A knob being turned does this over and over, so nothing else is copied, compared or drawn again
    const auto held = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();
    const auto click = juce::Desktop::getInstance().getMouseButtonClickCounter();
    if (! (joinEdit || (held && click == lastEditClick)) || ! history.canUndo())
        history.record (document.project, false);
    lastEditClick = held ? click : -1;

    shown->synths[(size_t) synthShown] = next;
    const auto newEffects = patch.effects != next.effects || patch.effectsOn != next.effectsOn;
    patch = std::move (next);
    if (newEffects)
        engine.setMixer (document.project.getPlayedMixer());
    engine.setSynth (synthShown, patch);
    synthView.setSynth (patch, synthShown);
    document.changed();
}

void MainComponent::undo (bool redo)
{
    if (! (redo ? history.redo (document.project) : history.undo (document.project)))
        return;

    lastEditClick = -1;
    applyProject();
    loadPads();
    document.changed();
}

void MainComponent::setSongMode (bool on)
{
    if (songMode == on)
        return;
    endTake();

    songMode = on;
    showSong();
    engine.transport.seek (on ? songStart : clipStart);
}

void MainComponent::seekSong (double beat)
{
    setSongMode (true);
    endTake();
    songStart = beat;
    engine.transport.seek (beat);
    if (isEditing (Kind::audio, sound))
        audio.setState (getRecordState());
}

//==============================================================================
void MainComponent::addTrack (Kind kind, const SynthPatch& patch)
{
    std::uint32_t id = 0;
    editProject ([&] (Project& p)
    {
        const auto* made = p.addTrack (kind, {}, patch, placeBar * stepsPerBar, juce::jmax (4, placeBars) * stepsPerBar);
        if (made == nullptr)
            return;
        id = made->id;
        if (kind == Kind::drums)
            fillStarterKit (p, made->slot);
    });
    if (id == 0)
        return;
    loadPads();
    openTrack (id);
    playlist.reveal (id);
}

void MainComponent::showAddMenu (juce::Component& near)
{
    const auto& song = document.project.song;
    juce::PopupMenu menu, synths;
    addPatches (synths, -1, [this] (int index) { if (index < (int) shelf.getPatches().size()) addTrack (Kind::notes, shelf.getPatches()[(size_t) index]); });
    menu.addItem ("Drum machine", song.getFreeSlot (Kind::drums) >= 0, false, [this] { addTrack (Kind::drums); });
    menu.addSubMenu ("Synth", synths, song.getFreeSlot (Kind::notes) >= 0);
    menu.addItem ("Audio track", song.getFreeSlot (Kind::audio) >= 0, false, [this] { addTrack (Kind::audio); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near));
}

void MainComponent::askForName (juce::Component& near, const juce::String& now, std::function<void (const juce::String&)> done)
{
    const auto area = getLocalArea (&near, near.getLocalBounds());
    askForText (*this, area.withSizeKeepingCentre (240, 32).constrainedWithin (getLocalBounds().reduced (16)), now, std::move (done));
}

void MainComponent::renameTrack (std::uint32_t id, juce::Component& near)
{
    if (const auto* t = document.project.song.findTrack (id))
        askForName (near, t->name, [this, id] (const juce::String& name) { editSong ([&] (Song& s) { if (auto* named = s.findTrack (id)) named->name = name; }); });
}

void MainComponent::showChainMenu (int channel, juce::Component& near)
{
    juce::PopupMenu menu;
    const auto names = chains.getNames();
    if (names.isEmpty())
        menu.addItem ("None saved yet", false, false, {});
    for (const auto& name : names)
        menu.addItem (name, [this, channel, name]
        {
            const auto effects = chains.load (name);
            if (! effects)
                return juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Mixer preset", "Couldn't read " + name);
            editProject ([&] (Project& p) { p.mixer.tracks[(size_t) channel].effects = *effects; });
            mixer.showTrack (channel);
        });
    if (! names.isEmpty())
    {
        menu.addSeparator();
        menu.addItem ("Show in Explorer", [this] { chains.show(); });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near));
}

void MainComponent::saveChain (int channel, juce::Component& near)
{
    askForName (near, document.project.getTrackName (channel), [this, channel] (juce::String name)
    {
        if (const auto result = chains.save (name, document.project.mixer.tracks[(size_t) channel].effects); result.failed())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Mixer preset", result.getErrorMessage());
    });
}

void MainComponent::showTrackMenu (std::uint32_t id, juce::Component& near)
{
    const auto& song = document.project.song;
    const auto* track = song.findTrack (id);
    if (track == nullptr)
        return;

    const auto row = track - song.tracks.data();
    juce::PopupMenu menu;
    menu.addSectionHeader (track->name);
    menu.addItem ("Rename", [this, id, button = SafePointer<juce::Component> (&near)] { if (button != nullptr) renameTrack (id, *button); });
    if (track->kind != Kind::automation)
    {
        const auto room = song.getFreeSlot (track->kind) >= 0;
        menu.addItem ("Duplicate", room, false, [this, id] { duplicateTrack (id, true); });
        menu.addItem ("Duplicate without its clips", room, false, [this, id] { duplicateTrack (id, false); });
    }
    menu.addItem ("Move up", row > 0, false, [this, id] { editSong ([id] (Song& s) { s.moveTrack (id, -1); }); });
    menu.addItem ("Move down", row + 1 < (std::ptrdiff_t) song.tracks.size(), false, [this, id] { editSong ([id] (Song& s) { s.moveTrack (id, 1); }); });
    if (track->kind != Kind::automation)
        menu.addItem ("Show in the mixer", [this, channel = tracks::getChannel (*track)] { open (Pop::mixer); mixer.showTrack (channel); });
    if (track->kind != Kind::automation)
        menu.addItem ("Consolidate", std::any_of (song.clips.begin(), song.clips.end(), [=] (const Clip& c) { return c.track == id && ! c.muted; }), false, [this, id]
        {
            std::set<std::uint32_t> all;
            for (const auto& c : document.project.song.clips)
                if (c.track == id)
                    all.insert (c.id);
            consolidate (std::move (all));
        });
    menu.addSeparator();
    menu.addItem ("Remove " + track->name, [this, id] { endTake(); editProject ([id] (Project& p) { p.removeTrack (id); }); loadPads(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near));
}

// The copy is chosen, so R records onto it and its sound is what the editor shows
void MainComponent::duplicateTrack (std::uint32_t id, bool withClips)
{
    endTake();
    std::uint32_t made = 0;
    editProject ([&] (Project& p) { if (const auto* copy = p.duplicateTrack (id, withClips)) made = copy->id; });
    if (made == 0)
        return;
    loadPads();
    choose (made);
    playlist.reveal (made);
}

void MainComponent::showClipMenu()
{
    const auto* now = getClip();
    if (now == nullptr)
        return;

    const auto& song = document.project.song;
    std::vector<Clip> all;
    std::copy_if (song.clips.begin(), song.clips.end(), std::back_inserter (all), [=] (const Clip& c) { return c.track == now->track; });
    std::sort (all.begin(), all.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
    juce::PopupMenu menu;
    for (const auto& c : all)
    {
        const auto* pattern = song.find (c.pattern);
        const auto name = pattern != nullptr && pattern->name.isNotEmpty() ? "  " + pattern->name : juce::String();
        menu.addItem (getPlaceText (c) + name, true, c.id == now->id, [this, id = c.id] { chooseClip (id); });
    }
    menu.addSeparator();
    const auto id = now->id;
    menu.addItem ("Rename", [this, id = now->pattern]
    {
        if (const auto* p = document.project.song.find (id))
            askForName (clipButton, p->name, [this, id] (const juce::String& name) { editSong ([&] (Song& s) { if (auto* named = s.find (id)) named->name = name; }); });
    });
    menu.addItem ("Duplicate", [this, id]
    {
        std::uint32_t made = 0;
        editSong ([&] (Song& s) { if (const auto* c = s.duplicateClip (id)) made = c->id; });
        chooseClip (made);
    });
    menu.addItem (now->muted ? "Unmute it" : "Mute it", [this, id] { editSong ([id] (Song& s) { if (auto* c = s.findClip (id)) c->muted = ! c->muted; }); });
    menu.addItem ("Delete", [this, id] { editSong ([id] (Song& s) { std::erase_if (s.clips, [id] (const Clip& c) { return c.id == id; }); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (clipButton));
}

void MainComponent::showLengthMenu()
{
    const auto* pattern = getPattern();
    if (pattern == nullptr)
        return;
    juce::PopupMenu menu;
    for (const auto bars : { 1, 2, 4, 8, 16, 32, 64 })
        menu.addItem (getBarsText (bars), true, pattern->bars == bars, [this, id = pattern->id, bars] { editSong ([=] (Song& s) { s.setPatternBars (id, bars); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (lengthButton));
}

//==============================================================================
void MainComponent::addPatches (juce::PopupMenu& menu, int now, std::function<void (int)> choose)
{
    shelf.refresh();
    const auto& patches = shelf.getPatches();
    const auto add = [&] (juce::PopupMenu& to, int i) { to.addItem (patches[(size_t) i].name, true, i == now, [choose, i] { choose (i); }); };
    add (menu, 0);                                        // Blank
    auto next = 1;
    for (const auto& group : SynthPatch::groups())
    {
        juce::PopupMenu inside;
        const auto end = next + (int) group.patches.size();
        const auto here = now >= next && now < end;
        while (next < end)
            add (inside, next++);
        menu.addSubMenu (group.name, inside, true, nullptr, here);
    }
    if (next < (int) patches.size())
        menu.addSectionHeader ("Yours");
    while (next < (int) patches.size())
        add (menu, next++);
}

void MainComponent::showPatchMenu (juce::Component& near)
{
    juce::PopupMenu menu;
    addPatches (menu, shelf.find (document.project.synths[(size_t) synthShown].name), [this] (int patch) { loadPatch (patch); });
    if ((int) shelf.getPatches().size() > shelf.getNumBuiltIn())
    {
        menu.addSeparator();
        menu.addItem ("Show your patches in Explorer", [this] { shelf.show(); });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near));
}

void MainComponent::loadPatch (int index)
{
    if (index >= (int) shelf.getPatches().size())
        return;
    const auto patch = shelf.getPatches()[(size_t) index];
    editSynth ([&] (SynthPatch& p) { p = patch; p.label.clear(); p.renewEffects(); });
}

void MainComponent::savePatch (const juce::String& name)
{
    auto patch = document.project.synths[(size_t) synthShown];
    patch.name = name;
    if (const auto result = shelf.save (patch); result.failed())
        return juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save patch", result.getErrorMessage());

    editSynth ([&] (SynthPatch& p) { p.name = patch.name; });
}

void MainComponent::togglePlay()
{
    if (take != nullptr || takingKeys)
        return endTake();

    // Always from the same place, as in FL Studio, and never from where it was paused
    const auto wasPlaying = engine.transport.isPlaying();
    engine.transport.pause();
    engine.transport.seek (songMode ? songStart : clipStart);
    if (! wasPlaying)
        engine.transport.play();
}

// Letters play the synth, on its own page and beside its melodies. Returns whether the key was for this.
bool MainComponent::typeNote (const juce::KeyPress& key)
{
    if (! canType() || key.getModifiers().isAnyModifierKeyDown() || key.getKeyCode() > 127)      // F-keys and arrows have big codes
        return false;

    const auto letter = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());
    if (letter == 'Z' || letter == 'X')
    {
        typedLowest = juce::jlimit (36, 60, typedLowest + (letter == 'Z' ? -12 : 12));
        showEditor();
        return true;
    }

    const auto index = typedLetters.indexOfChar (letter);
    if (index < 0)
        return false;

    // Holding a letter down sends it again and again
    if (auto& t = typed[(size_t) index]; t.pitch < 0)
    {
        t = { synthShown, typedLowest + index };
        engine.press ({ KeyEvent::Type::down, t.synth, t.pitch, 90.0f });
        takeKey (t.pitch, 90, engine.transport.getBeat());
    }
    return true;
}

void MainComponent::releaseTyped()
{
    for (int i = 0; i < typedLetters.length(); ++i)
        if (auto& t = typed[(size_t) i]; t.pitch >= 0 && (! canType() || ! juce::KeyPress::isKeyCurrentlyDown ((int) juce::CharacterFunctions::toLowerCase (typedLetters[i]))))
        {
            engine.press ({ KeyEvent::Type::up, t.synth, t.pitch });
            takeKey (t.pitch, 0, engine.transport.getBeat());
            t.pitch = -1;
        }
}

void MainComponent::timerCallback()
{
    releaseTyped();
    nav.setHistory (history.canUndo(), history.canRedo());
    const auto running = engine.transport.isPlaying();
    const auto beat = getSongBeat(), step = beat * 4.0;

    if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        lastEditClick = -1;

    header.setPlaying (running);
    const auto counting = take != nullptr ? engine.getCountIn() : 0;
    header.setRecording (take != nullptr || takingKeys, counting, recordsKeys() ? "Record what you play on this synth" : "Record your mic onto the playlist");
    header.setPosition (beat);
    addPlayedNotes (false);
    watchMirror();
    watchLatencyTest();
    watchTreatments();
    shownProgress = exportProgress;
    header.heartbeat.update (engine.scope);
    playlist.setTake (take != nullptr && counting == 0 ? takeStep : -1, takeTrack);
    playlist.setPlayhead (step, running);

    const auto stepIn = patternShown != 0 ? document.project.song.findStep (patternShown, step) : -1.0;
    if (isEditing (Kind::drums, sound))
        drums.setPlayhead (running ? stepIn : -1.0);
    if (isEditing (Kind::notes, false))
        roll.setPlayhead (stepIn, running);
    if (isEditing (Kind::automation, sound))
        curve.setPlayhead (stepIn);
    synthFrame = ! synthFrame;                    // it has the most to draw, so it's at half the rate unless it's being used
    if (isEditing (Kind::notes, true) && (synthFrame || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()))
        synthView.update (engine.getSynthScope (synthShown));
    engine.collectGarbage();
    const auto heard = juce::jmax (engine.inputMeters[0].take(), engine.inputMeters[1].take());
    if (isEditing (Kind::audio, sound))
    {
        audio.setLevel (heard);
        const auto latency = getLatency();                 // an effect can change it
        audio.setDelay (latency.toMs (latency.getRoundTrip()));
    }
    mixer.updateMeters (engine);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &document)
        return updateTitle();

    if (const auto state = devices.createStateXml())
        settings.setValue (deviceKey, state.get());

    // The first time a driver is picked it gets a small buffer. After that its buffer is up to you.
    if (auto* device = devices.getCurrentAudioDevice(); audioWindow != nullptr && take == nullptr && device != nullptr && device->isOpen() && devices.getCurrentAudioDeviceType() == "ASIO")
        if (auto used = juce::StringArray::fromLines (settings.getValue (driversKey)); ! used.contains (device->getName()))
        {
            used.add (device->getName());
            settings.setValue (driversKey, used.joinIntoString ("\n"));
            if (isBufferLarge())
                useQuickBuffer();
        }

    updateDevice();
    if (isEditing (Kind::audio, sound))
        audio.setState (getRecordState());
}

void MainComponent::updateTitle()
{
    onTitleChange (document.getDocumentTitle() + (document.hasChangedSinceSaved() ? " *" : "") + " - Deadbeat");
}

void MainComponent::updateDevice()
{
    if (take != nullptr && (devices.getCurrentAudioDevice() == nullptr || ! devices.getCurrentAudioDevice()->isOpen()))
        endTake();
    interfaceDriver = findInterface();
    const auto key = getLatencyKey (devices);
    measuredLatency.reset();
    if (key.isNotEmpty() && settings.containsKey (key))
        measuredLatency = settings.getIntValue (key);
    if (latencyTest == nullptr)
        latencyResult = {};
    if (auto* device = devices.getCurrentAudioDevice())
    {
        const auto type = devices.getCurrentAudioDeviceType() == "ASIO" ? "ASIO " : "Windows ";
        header.setDevice (type + juce::String (device->getCurrentSampleRate() / 1000.0, 1).replace (".0", "")
                          + "k/" + juce::String (device->getCurrentBufferSizeSamples()));
    }
    else
        header.setDevice ("None, click");
}

void MainComponent::showFileMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("New                    Ctrl+N", [this] { newProject(); });
    menu.addItem ("Open...               Ctrl+O", [this] { openProject(); });
    menu.addSeparator();
    menu.addItem ("Save                   Ctrl+S", [this] { document.saveAsync (true, true, {}); });
    menu.addItem ("Save as...           Ctrl+Shift+S", [this] { document.saveAsInteractiveAsync (true, {}); });
    menu.addSeparator();
    menu.addItem ("Export to WAV...  Ctrl+E", [this] { askWhereToExport(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (header.fileButton));
}

void MainComponent::ifSafeToClose (std::function<void()> then)
{
    document.saveIfNeededAndUserAgreesAsync ([then = std::move (then)] (juce::FileBasedDocument::SaveResult result)
    {
        if (result == juce::FileBasedDocument::savedOk)
            then();
    });
}

void MainComponent::newProject()     { ifSafeToClose ([this] { document.reset(); updateTitle(); wantsStarterKit = true; scanLibrary (library != nullptr ? library->folder : juce::File()); }); }

void MainComponent::openProject()
{
    ifSafeToClose ([this] { document.loadFromUserSpecifiedFileAsync (true, [this] (juce::Result) { updateTitle(); }); });
}

void MainComponent::openFile (const juce::File& file)
{
    ifSafeToClose ([this, file] { document.loadFromAsync (file, true, [this] (juce::Result) { updateTitle(); }); });
}

// Clicking a window brings it to the front, but one that fills the desk stays behind the rest rather than hiding them
void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < numPops; ++i)
        if (auto& pop = *pops[(size_t) i]; pop.isVisible() && (e.eventComponent == &pop || pop.isParentOf (e.eventComponent)))
        {
            if (! pop.isFilled())
                pop.toFront (false);
            if (front != (Pop) i)
                activate ((Pop) i);
        }
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    using juce::KeyPress, juce::ModifierKeys;
    constexpr auto ctrl = ModifierKeys::commandModifier, shift = ModifierKeys::shiftModifier;

    // Delete and the like are for the window that was used last
    if (front == Pop::effects && mixer.shaper.handleKey (key))                               return true;
    if (front == Pop::playlist && playlist.handleKey (key))                         return true;
    if (front == Pop::editor && isEditing (Kind::notes, false) && patternShown != 0 && roll.handleKey (key))    return true;
    if (front == Pop::editor && isEditing (Kind::notes, true) && synthView.handleKey (key))                     return true;
    if (typeNote (key))                                                             return true;

    if (key == KeyPress (KeyPress::spaceKey))             togglePlay();
    else if (key == KeyPress (KeyPress::homeKey))         { endTake(); songStart = clipStart = 0.0; engine.transport.seek (0.0); }
    else if (key == KeyPress ('r'))                       record();
    else if (key == KeyPress ('e', ctrl, 0))              askWhereToExport();
    else if (key == KeyPress ('n', ctrl, 0))              newProject();
    else if (key == KeyPress ('o', ctrl, 0))              openProject();
    else if (key == KeyPress ('s', ctrl, 0))              document.saveAsync (true, true, {});
    else if (key == KeyPress ('s', ctrl | shift, 0))      document.saveAsInteractiveAsync (true, {});
    else if (key == KeyPress ('z', ctrl, 0))              undo (false);
    else if (key == KeyPress ('y', ctrl, 0) || key == KeyPress ('z', ctrl | shift, 0))    undo (true);
    else if (key == KeyPress (KeyPress::F5Key))           toggle (Pop::playlist);
    else if (key == KeyPress (KeyPress::F6Key))           toggle (Pop::editor);
    else if (key == KeyPress (KeyPress::F7Key))           openSide (false);
    else if (key == KeyPress (KeyPress::F8Key))           openSide (true);
    else if (key == KeyPress (KeyPress::F9Key))           toggle (Pop::mixer);
    else if (key == KeyPress (KeyPress::spaceKey, ctrl, 0))    nav.ask.focus();
    else if (key == KeyPress (KeyPress::escapeKey) && reply.isVisible())        reply.hide();
    else if (key == KeyPress (KeyPress::escapeKey) && lookPanel.isVisible())    showSettings (false);
    else if (key == KeyPress (KeyPress::escapeKey) && front != Pop::playlist && isOpen (front))    close (front);
    else return false;

    return true;
}

//==============================================================================
void MainComponent::loadInBackground (const juce::String& path, Loaded done, double longestSeconds)
{
    workers.addJob ([this, path, longestSeconds, done = std::move (done), self = SafePointer<MainComponent> (this)]
    {
        if (closing)
            return;

        juce::String error;
        auto sample = loadSample (path, error, longestSeconds);
        juce::MessageManager::callAsync ([self, sample, error, done]
        {
            if (self != nullptr)
                done (sample, error);
        });
    });
}

void MainComponent::loadPads()
{
    for (int machine = 0; machine < maxDrums; ++machine)
    {
        for (int pad = 0; pad < numPads; ++pad)
        {
            const auto m = (size_t) machine, i = (size_t) pad;
            const auto path = document.project.kits[m][i].path;
            if (samples[m][i] != nullptr && samples[m][i]->path == path)
                continue;

            samples[m][i] = nullptr;
            sampleNotes[m][i] = path.isEmpty() ? "Pick a sound" : "Loading...";
            if (path.isEmpty())
                continue;

            loadInBackground (path, [this, machine, m, i, path] (SamplePtr sample, const juce::String& error)
            {
                if (document.project.kits[m][i].path != path)
                    return;   // changed again while this was loading

                samples[m][i] = sample;
                sampleNotes[m][i] = sample == nullptr ? "Missing: " + path.fromLastOccurrenceOf ("\\", false, false) + ". " + error : juce::String();
                publishKit (machine);
                showDrums();
            });
        }
        publishKit (machine);
    }
    showDrums();
}

void MainComponent::publishKit (int machine)
{
    const auto m = (size_t) machine;
    auto made = std::make_shared<Kit>();
    for (size_t i = 0; i < numPads; ++i)
    {
        const auto& pad = document.project.kits[m][i];
        const auto& raw = samples[m][i];
        made->pads[i] = { pad, raw };
        auto& kept = shaped[m][i];
        if (! pad.isShaped() || raw == nullptr)
        {
            kept = {};
            continue;
        }
        if (kept.raw == raw && kept.sound != nullptr)      // the last one made plays until the next is ready
            made->pads[i] = { pad.getRest(), kept.sound };
        if (! (kept.raw == raw && kept.of.sameHit (pad)) && ! std::exchange (shaping[m][i], true))
            workers.addJob ([this, machine, m, i, pad, raw, self = SafePointer<MainComponent> (this)]
                {
                    const auto made = shapeHit (*raw, pad.getHit(), [this] { return closing.load(); });
                    juce::MessageManager::callAsync ([self, machine, m, i, pad, raw, made]
                    {
                        if (self == nullptr)
                            return;
                        self->shaping[m][i] = false;
                        if (self->samples[m][i] == raw && made != nullptr)
                            self->shaped[m][i] = { pad, raw, made };
                        self->publishKit (machine);        // and on to the next if it's changed since
                        self->showDrums();
                    });
                });
    }

    kits[m] = std::move (made);
    engine.setKit (machine, kits[m]);
}

SamplePtr MainComponent::findShaped (const PadSettings& pad, const SamplePtr& raw) const
{
    for (const auto& machine : shaped)
        for (const auto& each : machine)
            if (each.sound != nullptr && each.raw == raw && each.of.sameHit (pad))
                return each.sound;
    return nullptr;
}

void MainComponent::finishShapes()
{
    for (int machine = 0; machine < maxDrums; ++machine)
    {
        const auto m = (size_t) machine;
        auto changed = false;
        for (size_t i = 0; i < numPads; ++i)
            if (const auto& pad = document.project.kits[m][i]; pad.isShaped() && samples[m][i] != nullptr && ! (shaped[m][i].raw == samples[m][i] && shaped[m][i].of.sameHit (pad)))
            {
                shaped[m][i] = { pad, samples[m][i], shapeHit (*samples[m][i], pad.getHit()) };
                changed = true;
            }
        if (changed)
            publishKit (machine);
    }
}

void MainComponent::auditionHit (SamplePtr sample, const PadSettings& pad)
{
    const auto turn = ++auditions;
    if (sample == nullptr || ! pad.isShaped())
        return engine.audition (sample, pad);
    if (const auto ready = findShaped (pad, sample))
        return engine.audition (ready, pad.getRest());
    workers.addJob ([this, sample, pad, turn, self = SafePointer<MainComponent> (this)]
    {
        const auto made = shapeHit (*sample, pad.getHit(), [this] { return closing.load(); });
        juce::MessageManager::callAsync ([self, made, pad, turn]
        {
            if (self != nullptr && made != nullptr && self->auditions == turn)
                self->engine.audition (made, pad.getRest());
        });
    });
}

void MainComponent::showDrums()
{
    const auto* channel = getLast (Kind::drums);
    if (channel == nullptr)
        return;

    const auto m = (size_t) channel->slot;
    const auto& pads = document.project.kits[m];
    std::array<juce::String, numPads> names;
    for (size_t i = 0; i < numPads; ++i)
    {
        const auto* known = library != nullptr ? library->findPath (pads[i].path) : nullptr;
        names[i] = samples[m][i] == nullptr ? sampleNotes[m][i] : known != nullptr ? known->title : samples[m][i]->name;
    }
    drums.setSamples (names);

    const auto choosing = isEditing (Kind::drums, true);
    drums.select (choosing ? drumShown : -1);
    if (! choosing)
        return;
    const auto pad = (size_t) drumShown;
    browser.editor.show (pads[pad], samples[m][pad], pads[pad].isShaped() ? shaped[m][pad].sound : nullptr, sampleNotes[m][pad]);
    if (std::exchange (soundBrowsed, pads[pad].path) != pads[pad].path)       // a new kit, an undo or another drum machine
        browser.open (SampleLibrary::typeForPad (drumShown), soundBrowsed);
}

// The list of sounds goes beside the drums, so the beat stays in sight
void MainComponent::browseFor (int pad)
{
    const auto* channel = getLast (Kind::drums);
    if (channel == nullptr)
        return;
    drumShown = pad;
    soundBrowsed = document.project.kits[(size_t) channel->slot][(size_t) pad].path;
    browser.open (SampleLibrary::typeForPad (pad), soundBrowsed);
    sound = true;
    showEditor();
}

void MainComponent::useSample (const juce::String& path)
{
    const auto* channel = getLast (Kind::drums);
    if (channel == nullptr)
        return;
    soundBrowsed = path;                          // so the lists stay where they are
    browser.setCurrent (path);
    editProject ([&, slot = (size_t) channel->slot] (Project& p)
    {
        p.kits[slot][(size_t) drumShown].path = path;
        p.kits[slot][(size_t) drumShown].resetTrim();
    });
    loadPads();
}

void MainComponent::auditionSample (const juce::String& path)
{
    auditionPath = path;
    loadInBackground (path, [this, path] (SamplePtr sample, const juce::String& error)
    {
        if (path != auditionPath)
            return;

        // At the drum's own pitch and volume, so it sounds the way it will in the beat
        PadSettings pad;
        if (const auto* channel = getLast (Kind::drums))
            pad = document.project.kits[(size_t) channel->slot][(size_t) drumShown];
        pad.resetTrim();
        auditionHit (sample, pad);
        if (sample == nullptr)
            browser.showProblem (error);
    });
}

void MainComponent::showKitMenu()
{
    const auto* channel = getLast (Kind::drums);
    juce::PopupMenu menu;

    if (library == nullptr)
        menu.addItem ("Still reading your samples", false, false, {});
    else
        for (size_t i = 0; i < library->genres.size(); ++i)
            if (library->genres[i].hasDrums)
                menu.addItem (library->genres[i].name + (library->genres[i].isKit() ? "" : " kit"), [this, i, machine = channel->slot] { fillKit (machine, (int) i); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (drums.kitButton));
}

void MainComponent::useBeat (int index)
{
    const auto* pattern = getPattern();
    if (pattern == nullptr)
        return;
    editSong ([id = pattern->id, &beat = *DrumChoice::all()[(size_t) index].pattern] (Song& s)
    {
        if (const auto* p = s.find (id); p != nullptr && p->bars < beat.bars)
            s.setPatternBars (id, beat.bars);
        if (auto* p = s.find (id))
            beat.putInto (*p);
    });
}

void MainComponent::showBeatsMenu()
{
    const auto* pattern = getPattern();
    if (pattern == nullptr)
        return;
    const auto now = DrumChoice::find (*pattern);
    auto index = 0;
    juce::PopupMenu menu;
    for (const auto& genre : DrumGenre::all())
    {
        juce::PopupMenu beats;
        for (const auto& beat : genre.patterns)
        {
            beats.addItem (beat.name, true, index == now, [this, index] { useBeat (index); });
            ++index;
        }
        menu.addSubMenu (genre.name, beats);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (drums.beatsButton));
}

void MainComponent::fillKit (int machine, int genre)
{
    editProject ([&] (Project& p)
    {
        for (int pad = 0; pad < numPads; ++pad)
            if (const auto* sound = library->pickFor (pad, genre, random))
            {
                p.kits[(size_t) machine][(size_t) pad].path = sound->path;
                p.kits[(size_t) machine][(size_t) pad].resetTrim();
            }
    });
    loadPads();
}

void MainComponent::fillStarterKit (Project& p, int machine)
{
    constexpr std::array<const char*, numPads> usual { "House kick 54", "Hip hop snare 224", "Hip hop clap 48", "Hip hop hat 85", "Hip hop open hat 25", "Hip hop perc 55" };
    const auto genre = getStarterGenre();
    if (genre < 0)
        return;
    for (size_t pad = 0; pad < usual.size(); ++pad)
    {
        const auto& all = library->sounds;
        const auto found = std::find_if (all.begin(), all.end(), [&] (const SampleLibrary::Sound& s) { return s.title.equalsIgnoreCase (usual[pad]); });
        if (const auto* pick = found != all.end() ? &*found : library->pickFor ((int) pad, genre, random))
        {
            p.kits[(size_t) machine][pad].path = pick->path;
            p.kits[(size_t) machine][pad].resetTrim();
        }
    }
}

int MainComponent::getStarterGenre() const
{
    if (library == nullptr)
        return -1;
    auto first = -1;
    for (int i = (int) library->genres.size(); --i >= 0;)
        if (const auto& g = library->genres[(size_t) i]; g.hasDrums)
        {
            if (g.name == "Hip hop")
                return i;
            first = i;
        }
    return first;
}

void MainComponent::scanLibrary (const juce::File& folder)
{
    if (folder == juce::File())
        return browser.setLibrary (nullptr, "Choose the folder your samples are in.");

    if (library == nullptr || library->folder != folder)
        browser.setLibrary (nullptr, "Reading your samples...");

    workers.addJob ([this, folder, self = SafePointer<MainComponent> (this)]
    {
        auto found = SampleLibrary::scan (folder, closing);
        if (found == nullptr)
            return;

        juce::MessageManager::callAsync ([self, found]
        {
            if (self == nullptr)
                return;

            self->library = found->sounds.empty() ? nullptr : found;
            self->browser.setLibrary (self->library, "No sounds in " + found->folder.getFullPathName());

            // A new project starts with the usual drums, and isn't "changed" by them
            const auto untouched = ! self->document.hasChangedSinceSaved() && self->document.getFile() == juce::File();
            if (std::exchange (self->wantsStarterKit, false) && untouched && self->getStarterGenre() >= 0)
            {
                self->editProject ([&] (Project& p) { self->fillStarterKit (p, 0); });
                self->loadPads();
                self->document.setChangedFlag (false);
                self->history.clear();
                self->updateTitle();
            }
            self->showDrums();
        });
    });
}

void MainComponent::chooseLibraryFolder()
{
    folderChooser = std::make_unique<juce::FileChooser> ("Choose your samples folder", library != nullptr ? library->folder : juce::File());
    folderChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& chooser)
    {
        const auto folder = chooser.getResult();
        if (! folder.isDirectory())
            return;

        settings.setValue (libraryKey, folder.getFullPathName());
        scanLibrary (folder);
    });
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::back);
    if (theme::isMachine())
        theme::drawPanel (g, header.getBounds().getUnion (nav.getBounds()).expanded (6, 4).toFloat());
}

void MainComponent::showSettings (bool on)
{
    lookPanel.setVisible (on);
    nav.settingsButton.setToggleState (on, juce::dontSendNotification);
}

void MainComponent::setLook (const theme::Look& look)
{
    if (const auto& old = theme::getLook(); old.style != look.style)      // so its colours are there to come back to
        settings.setValue (lookKey + juce::String (theme::Look::styles[(size_t) old.style]), old.toString());
    const auto isRelaid = look.font != theme::getLook().font || look.style != theme::getLook().style;
    theme::apply (look);
    settings.setValue (lookKey, look.toString());
    if (getPeer() == nullptr)
        sendLookAndFeelChange();                              // windows on the screen have been told already
    if (! isRelaid)
        return takeNewLook (*this, false);

    // Other letters take up more or less room
    newSend.setSize (getButtonWidth (newSend.getButtonText()), newSend.getHeight());
    eachDrum.setBounds (newSend.getRight() + 6, 0, getButtonWidth (eachDrum.getButtonText()), eachDrum.getHeight());
    mixerTools.setSize (eachDrum.getRight(), mixerTools.getHeight());
    at (Pop::mixer).setExtra (mixerTools, mixerTools.getWidth());
    showEditor();
    takeNewLook (*this, true);
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (10, 6);
    header.setBounds (area.removeFromTop (58));
    area.removeFromTop (6);
    nav.setBounds (area.removeFromTop (34));
    area.removeFromTop (8);
    desk.setBounds (area);
    lookPanel.setBounds (nav.getRight() - SettingsPanel::width, nav.getBottom() + 6, SettingsPanel::width, SettingsPanel::height);

    for (int i = 0; i < numPops; ++i)
    {
        pops[(size_t) i]->setPlace (getUsualPlace ((Pop) i), (Pop) i == Pop::playlist);
        pops[(size_t) i]->restore (settings.getValue (getPlaceKey (i)));       // if it's been moved
    }
}

} // namespace deadbeat
