// The parts of the main window that record, automate, mirror, export and update.
#include "MainComponent.h"
#include "engine/Treatment.h"
#include "engine/TableStore.h"

namespace deadbeat
{

namespace
{
    using Kind = Pattern::Kind;
    constexpr auto recordingsKey = "recordingFolder", sideKey = "recordSide", countInKey = "recordCountIn", mirrorKey = "mirrorOutput", keyMovesKey = "keyMovesNotes";
    constexpr auto soundFiles = "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg";

    void warn (const juce::String& title, const juce::String& text)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, text);
    }

    // For work away from the message thread: what's loaded already, and anything else once it's asked for
    struct SoundCache
    {
        std::map<juce::String, SamplePtr> raw, treated;
        std::shared_ptr<juce::StringArray> lost;

        SamplePtr get (const AudioFile& audio, double bpm, const std::function<bool (double)>& onProgress)
        {
            auto& sound = raw[audio.path];
            juce::String error;
            if (sound == nullptr)
                sound = loadSample (audio.path, error, longestClip);
            if (sound == nullptr)
                lost->addIfNotAlreadyThere (juce::File (audio.path).getFileName());
            const Treatment wanted (audio, bpm);
            if (sound == nullptr || ! wanted.isNeeded())
                return sound;
            auto made = sound;
            for (size_t i = 0; i < wanted.steps.size(); ++i)
            {
                auto& kept = treated[wanted.steps[i].key];
                if (kept == nullptr)
                    kept = wanted.apply (i, made, [&] { return ! onProgress (0.0); });
                made = kept;
            }
            return made;
        }
    };

    // The usual device picker, which input to record from, and how late it all is
    struct AudioPanel final : public juce::Component, private juce::Timer
    {
        AudioPanel (juce::AudioDeviceManager& devices, int side, std::function<void (int)> onSide, std::function<LatencyView::State()> latencyNow)
            : getLatency (std::move (latencyNow)), picker (devices, 0, 2, 1, 2, false, false, true, false)
        {
            addAndMakeVisible (latency);
            addAndMakeVisible (picker);
            label.setText ("Record from:", juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (label);
            sides.addItemList ({ "Both inputs, as stereo", "Input 1 only (left)", "Input 2 only (right)" }, 1);
            sides.setSelectedId (side + 1, juce::dontSendNotification);
            sides.setTitle ("Record from");
            sides.onChange = [this, onSide] { onSide (sides.getSelectedId() - 1); };
            addAndMakeVisible (sides);
            setSize (560, 440 + LatencyView::idealHeight);
            startTimerHz (20);
            timerCallback();
        }

        void timerCallback() override    { latency.setState (getLatency()); }

        void resized() override
        {
            auto area = getLocalBounds();
            latency.setBounds (area.removeFromBottom (LatencyView::idealHeight));
            auto row = area.removeFromBottom (44).withSizeKeepingCentre (getWidth(), 28);
            label.setBounds (row.removeFromLeft (getWidth() * 35 / 100));
            sides.setBounds (row.withTrimmedLeft (6).withWidth (260));
            picker.setBounds (area);
        }

        std::function<LatencyView::State()> getLatency;
        juce::AudioDeviceSelectorComponent picker;
        LatencyView latency;
        juce::Label label;
        juce::ComboBox sides;
    };
}

void MainComponent::startStudio (bool openAudio)
{
    engine.inputSide = juce::jlimit (0, 2, settings.getIntValue (sideKey));

    header.onRecord = audio.onRecord = [this] { record(); };
    header.mirrorStamp.onClick = [this] { showMirrorMenu(); };
    audio.onMic = [this] (const juce::String& name) { useMic (name); };
    audio.onSide = [this] (int side) { engine.inputSide = side; settings.setValue (sideKey, side); };
    audio.onHear = [this] (bool on) { engine.hearInput = on; audio.setState (getRecordState()); };
    audio.onCountIn = [this] (bool on) { settings.setValue (countInKey, on); };
    audio.onAudioSettings = [this] { showAudioSettings(); };
    audio.onFaster = [this] { goFaster(); };
    audio.onBringIn = [this] { bringInSounds(); };
    audio.onShowFile = [this] { if (const auto* p = getPattern()) juce::File (p->audio.path).revealToUser(); };
    audio.onFindFile = [this] { if (const auto* p = getPattern()) findSoundFile (p->id); };
    audio.onEdit = [this] (std::function<void (AudioFile&)> change)
    {
        editPattern ([&] (Pattern& p) { change (p.audio); });
    };
    audio.onStretch = [this] (double stretch)
    {
        if (const auto* c = getClip())
            editSong ([&, id = c->id, bpm = document.project.bpm] (Song& s) { s.setStretch (id, stretch, bpm); });
    };
    audio.onReverse = [this]
    {
        if (const auto* c = getClip())
            editSong ([&, id = c->id, bpm = document.project.bpm] (Song& s) { s.turnSound (id, bpm); });
    };
    audio.onRevert = [this]
    {
        if (const auto* c = getClip())
            editSong ([&, id = c->id, bpm = document.project.bpm] (Song& s) { s.revertSound (id, bpm); });
    };
    synthView.onAutomate = mixer.onAutomate = [this] (const Target& t) { automate (t); };
    playlist.onDropFiles = [this] (const juce::StringArray& files, int step, std::uint32_t track) { importAudio (files, step, track); };

    if (! openAudio)
        return;

    midi = std::make_unique<MidiKeys> (engine, devices);
    midi->onKey = [self = SafePointer<MainComponent> (this)] (int pitch, int volume, double beat)
    {
        juce::MessageManager::callAsync ([=] { if (self != nullptr) self->takeKey (pitch, volume, beat); });
    };
    if (const auto output = settings.getValue (mirrorKey); output.isNotEmpty())
        mirror.open (output);
}

void MainComponent::showAudioSettings()
{
    if (audioWindow != nullptr)
        return audioWindow->toFront (true);

    juce::DialogWindow::LaunchOptions options;
    auto* panel = new AudioPanel (devices, engine.inputSide, [this] (int side)
    {
        engine.inputSide = side;
        settings.setValue (sideKey, side);
    }, [this] { return getLatencyState(); });
    panel->latency.onMeasure = [this] { measureLatency(); };
    panel->latency.onFaster = [this] { goFaster(); };
    panel->latency.onForget = [this] { forgetLatency(); };
    options.content.setOwned (panel);
    options.dialogTitle = "Audio device";
    options.dialogBackgroundColour = theme::back;
    options.componentToCentreAround = this;
    options.useNativeTitleBar = false;
    options.resizable = false;
    audioWindow = options.launchAsync();
    theme::drawSteadily (*audioWindow);
}

//==============================================================================
// FlexASIO looks like an ASIO driver, but it plays through ordinary Windows audio and is as slow
static bool isFlexAsio (juce::AudioDeviceManager& devices)
{
    return devices.getCurrentAudioDeviceType() == "ASIO" && devices.getAudioDeviceSetup().outputDeviceName.containsIgnoreCase ("FlexASIO");
}

// The delay changes with any of these, so each setup keeps its own measurement
juce::String getLatencyKey (juce::AudioDeviceManager& devices)
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr || ! device->isOpen())
        return {};
    const auto setup = devices.getAudioDeviceSetup();
    return "latency " + juce::StringArray { devices.getCurrentAudioDeviceType(), setup.inputDeviceName, setup.outputDeviceName,
                                            juce::String (device->getCurrentSampleRate(), 0), juce::String (device->getCurrentBufferSizeSamples()),
                                            // Fast audio times itself, so what it says moves a little and only the difference is kept
                                            FastAudioType::isFast (devices.getCurrentAudioDeviceType()) ? "over"
                                                : juce::String (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) }.joinIntoString ("|");
}

Latency MainComponent::getLatency()
{
    Latency l;
    if (auto* device = devices.getCurrentAudioDevice(); device != nullptr && device->isOpen())
    {
        const auto type = devices.getCurrentAudioDeviceType();
        l = { device->getCurrentSampleRate(), ! device->getActiveInputChannels().isZero(), device->getInputLatencyInSamples(),
              device->getOutputLatencyInSamples(), engine.getLatency(), engine.getLiveLatency(), measuredLatency,
              // Windows lines the mic up with the output differently every time they start. True ASIO drivers don't.
              measuredLatency.has_value() && (type != "ASIO" || isFlexAsio (devices)) && ! FastAudioType::isFast (type) && latencyMeasuredAt != engine.getTimesOpened() };
        if (FastAudioType::isFast (type) && l.measured)
            l.measured = juce::jmax (0, l.input + l.output + *l.measured);
    }
    return l;
}

LatencyView::State MainComponent::getLatencyState()
{
    const auto type = devices.getCurrentAudioDeviceType();
    auto* device = devices.getCurrentAudioDevice();
    return { latencyResult, getLatency(), latencyTest != nullptr ? latencyTest->getProgress() : 0.0, take == nullptr && ! takingKeys,
             canGoFaster(), device != nullptr ? device->getXRunCount() : 0 };
}

// The Windows devices in use, even if it's FlexASIO that's using them. Empty for a true ASIO driver.
std::pair<juce::String, juce::String> MainComponent::getWindowsDevices()
{
    const auto setup = devices.getAudioDeviceSetup();
    if (isFlexAsio (devices))
    {
        const auto file = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("FlexASIO.toml").loadFileAsString();
        auto speakers = findFlexAsioDevice (file, false), mic = findFlexAsioDevice (file, true);
        for (auto* type : devices.getAvailableDeviceTypes())
            if (FastAudioType::isFast (type->getTypeName()))
            {
                if (speakers.isEmpty())
                    speakers = type->getDeviceNames (false)[type->getDefaultDeviceIndex (false)];
                if (mic.isEmpty())
                    mic = type->getDeviceNames (true)[type->getDefaultDeviceIndex (true)];
            }
        return { speakers, mic };
    }
    if (devices.getCurrentAudioDeviceType() == "ASIO")
        return {};
    return { setup.outputDeviceName, setup.inputDeviceName };
}

juce::String MainComponent::findInterface()
{
    const auto [speakers, mic] = getWindowsDevices();
    if (speakers.isNotEmpty() || mic.isNotEmpty())
        for (auto* type : devices.getAvailableDeviceTypes())
            if (type->getTypeName() == "ASIO")
                return findInterfaceDriver (type->getDeviceNames(), { mic, speakers });
    return {};
}

bool MainComponent::canGoFaster()
{
    const auto type = devices.getCurrentAudioDeviceType();
    return type.startsWith ("Windows Audio") || type == "DirectSound" || isFlexAsio (devices) || interfaceDriver.isNotEmpty() || isBufferLarge();
}

// Only for true ASIO drivers and the fast kind. The others have quicker kinds to switch to.
bool MainComponent::isBufferLarge()
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr || ! device->isOpen() || isFlexAsio (devices)
        || (devices.getCurrentAudioDeviceType() != "ASIO" && ! FastAudioType::isFast (devices.getCurrentAudioDeviceType())))
        return false;
    const auto quick = findQuickBuffer (device->getAvailableBufferSizes());
    return quick > 0 && quick < device->getCurrentBufferSizeSamples();
}

void MainComponent::useQuickBuffer()
{
    const auto old = devices.getAudioDeviceSetup();
    auto setup = old;
    setup.bufferSize = findQuickBuffer (devices.getCurrentAudioDevice()->getAvailableBufferSizes());
    if (devices.setAudioDeviceSetup (setup, true).isNotEmpty() || devices.getCurrentAudioDevice() == nullptr || ! devices.getCurrentAudioDevice()->isOpen())
        devices.setAudioDeviceSetup (old, true);
}

// The interface's own driver if it has one. If not, the quickest Windows can go while other programs can still use the mic.
void MainComponent::goFaster()
{
    if (take != nullptr || takingKeys || latencyTest != nullptr)
        return;

    const auto oldType = devices.getCurrentAudioDeviceType();
    const auto old = devices.getAudioDeviceSetup();
    const auto [speakers, mic] = getWindowsDevices();
    const auto driver = findInterface();
    engine.transport.pause();
    const auto finish = [this]
    {
        updateDevice();
        if (isEditing (Pattern::Kind::audio, sound))
            audio.setState (getRecordState());
    };
    const auto isOpen = [this] { auto* device = devices.getCurrentAudioDevice(); return device != nullptr && device->isOpen(); };
    if (driver.isEmpty() && isBufferLarge())
    {
        useQuickBuffer();
        if (auto* device = devices.getCurrentAudioDevice(); isBufferLarge() && device->hasControlPanel() && device->showControlPanel())
        {
            devices.closeAudioDevice();                         // some only change it in their own window
            devices.restartLastAudioDevice();
        }
        return finish();
    }
    if (driver.isNotEmpty())
    {
        devices.setCurrentAudioDeviceType ("ASIO", true);
        auto setup = devices.getAudioDeviceSetup();
        setup.outputDeviceName = setup.inputDeviceName = driver;
        setup.bufferSize = FastAudioType::quickBuffer;
        setup.sampleRate = 0.0;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
        if (devices.setAudioDeviceSetup (setup, true).isEmpty() && isOpen())
        {
            if (isBufferLarge())
                useQuickBuffer();
            return finish();
        }
        if (FastAudioType::isFast (oldType))                    // already as fast as Windows goes
        {
            devices.setCurrentAudioDeviceType (oldType, true);
            devices.setAudioDeviceSetup (old, true);
            warn ("Make it faster", driver + " wouldn't open. Your audio is back the way it was.");
            return finish();
        }
    }
    devices.setCurrentAudioDeviceType (FastAudioType::name, true);

    auto setup = devices.getAudioDeviceSetup();
    if (auto* type = devices.getCurrentDeviceTypeObject())
    {
        const auto keep = [&] (const juce::String& name, bool input)
        {
            const auto names = type->getDeviceNames (input);
            return names.contains (name) ? name : names[type->getDefaultDeviceIndex (input)];
        };
        setup.outputDeviceName = keep (speakers, false);
        setup.inputDeviceName = keep (mic, true);
    }
    setup.bufferSize = FastAudioType::quickBuffer;
    setup.sampleRate = 0.0;
    setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
    auto error = devices.setAudioDeviceSetup (setup, true);
    if (error.isEmpty() && ! isOpen())
        error = "The audio device wouldn't open.";
    if (error.isEmpty() && isBufferLarge())
        useQuickBuffer();
    if (error.isNotEmpty())
    {
        devices.setCurrentAudioDeviceType (oldType, true);
        devices.setAudioDeviceSetup (old, true);
        warn ("Make it faster", error + "\n\nYour audio is back the way it was.");
    }
    finish();
}

void MainComponent::measureLatency()
{
    const auto latency = getLatency();
    if (latencyTest != nullptr || ! latency.hasInput || take != nullptr || takingKeys)
        return;

    engine.transport.pause();
    latencyTest = std::make_shared<LatencyTest> (latency.rate);
    latencyTestKey = getLatencyKey (devices);
    latencyTestOpening = engine.getTimesOpened();
    latencyTestEnd = juce::Time::getMillisecondCounter() + 8000;
    latencyResult = LatencyView::State::Test::listening;
    engine.setLatencyTest (latencyTest);
}

void MainComponent::forgetLatency()
{
    settings.removeValue (getLatencyKey (devices));
    measuredLatency.reset();
}

void MainComponent::watchLatencyTest()
{
    if (latencyTest == nullptr)
        return;

    using Test = LatencyView::State::Test;
    const auto changed = getLatencyKey (devices) != latencyTestKey || engine.getTimesOpened() != latencyTestOpening || juce::Time::getMillisecondCounter() > latencyTestEnd;
    const auto unwanted = audioWindow == nullptr || engine.transport.isPlaying();        // closed, or Play was pressed
    if (! latencyTest->isDone() && ! changed && ! unwanted)
        return;

    const auto finished = std::exchange (latencyTest, nullptr);
    engine.setLatencyTest (nullptr);
    if (changed || unwanted)
    {
        latencyResult = changed ? Test::deviceStopped : Test::none;
        return;
    }

    const auto delay = finished->findDelay();
    latencyResult = delay ? Test::none : Test::notHeard;
    if (delay)
    {
        const auto now = getLatency();
        measuredLatency = FastAudioType::isFast (devices.getCurrentAudioDeviceType()) ? *delay - now.input - now.output : *delay;
        settings.setValue (latencyTestKey, *measuredLatency);
        latencyMeasuredAt = latencyTestOpening;
    }
}

//==============================================================================
// The window in front decides: a synth or its notes record what you play, and anything else the mic
bool MainComponent::recordsKeys() const    { return canType(); }

void MainComponent::record()
{
    if (take != nullptr || takingKeys)
        return endTake();
    if (recordsKeys())
        return recordKeys();
    if (isEditing (Pattern::Kind::audio, sound))
        return recordMic();

    // The first press shows the mic and its meter, so a take isn't lost to the wrong one
    if (const auto* track = getLast (Pattern::Kind::audio))
        openTrack (track->id);
    else
        addTrack (Pattern::Kind::audio);
}

AudioEditor::State MainComponent::getRecordState()
{
    AudioEditor::State s;
    if (auto* device = devices.getCurrentAudioDevice())
    {
        s.hasInput = ! device->getActiveInputChannels().isZero();
    }
    const auto latency = getLatency();
    s.delayMs = latency.toMs (latency.getRoundTrip());
    s.canGoFaster = canGoFaster();
    auto* type = devices.getCurrentDeviceTypeObject();
    if (type != nullptr && type->hasSeparateInputsAndOutputs())
        s.mics = type->getDeviceNames (true);
    s.mic = devices.getAudioDeviceSetup().inputDeviceName;
    s.side = engine.inputSide;
    s.hear = engine.hearInput;
    s.countIn = settings.getBoolValue (countInKey, true);
    s.recording = take != nullptr;
    s.bar = 1 + (int) (songStart / Transport::beatsPerBar);
    return s;
}

void MainComponent::useMic (const juce::String& name)
{
    auto setup = devices.getAudioDeviceSetup();
    if (setup.inputDeviceName == name)
        return;

    setup.inputDeviceName = name;
    setup.useDefaultInputChannels = true;
    if (const auto error = devices.setAudioDeviceSetup (setup, true); error.isNotEmpty())
        warn ("Microphone", error);
    audio.setState (getRecordState());
}

void MainComponent::recordKeys()
{
    setSongMode (false);
    if (getPattern() == nullptr)
        startClip();
    if (getPattern() == nullptr)
        return;
    takePattern = getPattern()->id;
    takeTrack = chosen;
    takingKeys = true;
    firstOfTake = true;
    engine.metronomeOn = true;
    if (! engine.transport.isPlaying())
    {
        engine.transport.seek (0.0);
        engine.transport.play();
    }
}

juce::File MainComponent::getNewTake (const juce::String& name) const
{
    const auto usual = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Deadbeat").getChildFile ("Recordings");
    const auto folder = settings.getValue (recordingsKey).isNotEmpty() ? juce::File (settings.getValue (recordingsKey)) : usual;
    return folder.getNonexistentChildFile (juce::File::createLegalFileName (name) + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".wav");
}

void MainComponent::recordMic()
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr || device->getActiveInputChannels().isZero())
    {
        const auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon, "Record",
            "Your audio device has no input switched on. Choose your mic or interface as the input first.", "Audio device", "Cancel", this);
        juce::AlertWindow::showAsync (options, [self = SafePointer<MainComponent> (this)] (int button) { if (button == 1 && self != nullptr) self->showAudioSettings(); });
        return;
    }

    setSongMode (true);
    const auto file = getNewTake ("Take");

    juce::String error;
    auto made = Recording::create (file, device->getCurrentSampleRate(), 2, error);
    if (made == nullptr)
        return warn ("Record", error);

    take = std::move (made);
    takeTrack = getLast (Pattern::Kind::audio)->id;
    const auto beat = engine.transport.isPlaying() ? engine.transport.getBeat() : songStart;
    takeStep = juce::jlimit (0, Song::maxBars * stepsPerBar - 1, (int) std::floor (beat * 4.0 + 1.0e-6));
    const auto latency = getLatency();
    takeDelay = latency.toMs (latency.getTakeDelay()) / 1000.0;
    engine.startRecording (take, takeStep / 4.0, settings.getBoolValue (countInKey, true));
    audio.setState (getRecordState());
}

void MainComponent::endTake()
{
    if (std::exchange (takingKeys, false))
    {
        const auto beat = engine.transport.getBeat();
        for (int pitch = 0; pitch < (int) keysDown.size(); ++pitch)
            if (keysDown[(size_t) pitch].volume > 0)
                finishKey (pitch, beat);
        addPlayedNotes (true);
        engine.transport.pause();
        engine.metronomeOn = document.project.metronome;
    }

    if (take == nullptr)
        return;

    const auto made = std::exchange (take, nullptr);
    engine.stopRecording();
    made->finish();
    playlist.setTake (-1, 0);
    if (isEditing (Pattern::Kind::audio, sound))
        audio.setState (getRecordState());
    songStart = takeStep / 4.0;                                                 // so Play lets you hear it
    engine.transport.seek (songStart);

    // Stopped during the count-in, or before anything could have come in
    if (made->getSeconds() < takeDelay + 0.05)
    {
        made->file.deleteFile();
        return;
    }

    std::uint32_t clip = 0;
    editProject ([&] (Project& p)
    {
        Pattern pattern;
        pattern.name = p.song.freeName ("Take");
        pattern.audio.path = made->file.getFullPathName();
        pattern.audio.seconds = made->getSeconds();
        pattern.audio.skip = takeDelay;
        pattern.audio.side = made->getOnlySide();
        clip = placeSound (p, pattern, takeStep, takeTrack);
    });
    chooseClip (clip);

    if (made->hasLostSound())
        warn ("Record", "Your disk couldn't keep up, so there are gaps in this take. Try closing other programs and recording again.");
}

// Keys played while recording a melody
void MainComponent::takeKey (int pitch, int volume, double beat)
{
    if (! takingKeys || pitch < 0 || pitch > 127)
        return;

    if (keysDown[(size_t) pitch].volume > 0)
        finishKey (pitch, beat);
    if (volume > 0)
        keysDown[(size_t) pitch] = { beat, volume };
}

void MainComponent::finishKey (int pitch, double beat)
{
    const auto down = std::exchange (keysDown[(size_t) pitch], {});
    const auto* pattern = document.project.song.find (takePattern);
    if (pattern == nullptr)
        return;

    // You play along with what you hear, which is a little behind the song
    auto late = 0.0;
    if (auto* device = devices.getCurrentAudioDevice())
        late = (device->getOutputLatencyInSamples() + engine.getLatency()) / device->getCurrentSampleRate() * document.project.bpm / 60.0;

    const auto steps = pattern->getSteps();
    auto held = (beat - down.beat) * 4.0;
    if (held < 0.0)
        held += placeBars * stepsPerBar;                                       // held over the loop
    const auto start = juce::roundToInt (getStepIn ((down.beat - late + placeBar * 4.0) * 4.0)) % steps;
    Note n;
    n.pitch = pitch;
    n.start = start;
    n.length = juce::jlimit (1, steps - start, juce::roundToInt (held));
    n.volume = down.volume;
    played.push_back (n);
}

// A note that was rounded up to the next step waits until that has gone by, so it isn't heard twice
void MainComponent::addPlayedNotes (bool all)
{
    if (played.empty())
        return;

    const auto step = getStepIn (getSongBeat() * 4.0);
    std::vector<Note> ready;
    std::erase_if (played, [&] (const Note& n)
    {
        const auto wait = ! all && n.start > step && n.start < step + 1.0;
        if (! wait)
            ready.push_back (n);
        return ! wait;
    });
    if (ready.empty())
        return;

    // The whole take is undone together
    joinEdit = ! std::exchange (firstOfTake, false);
    editSong ([&] (Song& s)
    {
        auto* p = s.find (takePattern);
        if (p == nullptr)
            return;
        auto& notes = p->notes;
        for (const auto& n : ready)
        {
            std::erase_if (notes, [&] (const Note& old) { return old.pitch == n.pitch && old.start == n.start; });
            notes.push_back (n);
        }
    });
    joinEdit = false;
}

//==============================================================================
SamplePtr MainComponent::findSound (const juce::String& path) const
{
    const auto found = sounds.find (path);
    return found != sounds.end() ? found->second : nullptr;
}

void MainComponent::loadSounds()
{
    for (const auto& p : document.project.song.patterns)
    {
        const auto& path = p.audio.path;
        if (p.kind != Pattern::Kind::audio || path.isEmpty() || sounds.contains (path) || ! askedFor.insert (path).second)
            continue;

        loadInBackground (path, [this, path] (SamplePtr sample, const juce::String&)
        {
            if (sample == nullptr)
                missing.insert (path);
            else
                sounds[path] = sample;
            showSong();
        }, longestClip);
    }
}

ClipLook MainComponent::getLook()
{
    return { document.project.bpm, [this] (const AudioFile& file) { return findTreated (file); }, [this] (const juce::String& path) { return missing.contains (path); } };
}

// On this track if there's room for it there, or else on a line under it that shares its place on the mixer. Nothing already
// recorded is covered up, and every take goes through the same effects.
std::uint32_t MainComponent::placeSound (Project& p, Pattern pattern, int step, std::uint32_t wanted)
{
    pattern.kind = Pattern::Kind::audio;
    pattern.audio.tempo = p.bpm;
    pattern.audio.firstSkip = pattern.audio.skip;
    const auto start = juce::jlimit (0, Song::maxBars * stepsPerBar - 1, step);
    const auto length = juce::jmin (pattern.getLength (p.bpm), Song::maxBars * stepsPerBar - start);

    const auto* track = p.song.findTrack (wanted);
    if (track == nullptr || track->kind != Pattern::Kind::audio)
        track = p.addTrack (Pattern::Kind::audio, p.song.freeTrackName (pattern.name));
    if (track == nullptr)
        track = p.song.findSlot (Pattern::Kind::audio, 0);
    if (track != nullptr)
        track = p.song.getLine (track->id, start, length);
    if (track == nullptr)
        return 0;

    p.song.patterns.push_back (pattern);
    return p.song.place (pattern.id, track->id, start, length).id;
}

void MainComponent::importAudio (const juce::StringArray& files, int step, std::uint32_t track)
{
    for (const auto& file : files)
        loadInBackground (file, [this, path = file, step, track] (SamplePtr sample, const juce::String& error)
        {
            if (sample == nullptr)
                return warn ("Bring in a sound", juce::File (path).getFileName() + " couldn't be opened. " + error);

            sounds[path] = sample;
            missing.erase (path);
            std::uint32_t clip = 0;
            editProject ([&] (Project& p)
            {
                Pattern pattern;
                const auto* sound = library != nullptr ? library->findPath (path) : nullptr;
                pattern.name = sound != nullptr ? sound->title : juce::File (path).getFileNameWithoutExtension();
                pattern.audio.path = path;
                pattern.audio.seconds = sample->getSeconds();
                clip = placeSound (p, pattern, step, track);
            });
            chooseClip (clip);
        }, longestClip);
}

void MainComponent::bringInSounds()
{
    chooser = std::make_unique<juce::FileChooser> ("Bring in sound files", juce::File(), soundFiles);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& c)
    {
        juce::StringArray files;
        for (const auto& f : c.getResults())
            files.add (f.getFullPathName());
        importAudio (files, juce::roundToInt (songStart * 4.0), chosen);
    });
}

void MainComponent::addTables()
{
    chooser = std::make_unique<juce::FileChooser> ("Add wavetables: WAV files, or zips full of them", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"), "*.wav;*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& c)
    {
        if (c.getResults().isEmpty())
            return;
        const auto added = TableStore::get().add (c.getResults());
        synthView.refreshTables();

        auto text = added.names.isEmpty() ? juce::String ("Nothing new was added.") : juce::String (added.names.size()) + (added.names.size() == 1 ? " wavetable was" : " wavetables were") + " added. Pick them from an oscillator's wave menu.";
        if (added.alreadyHere > 0)
            text << "\n" << added.alreadyHere << (added.alreadyHere == 1 ? " was" : " were") << " here already.";
        for (int i = 0; i < juce::jmin (6, added.problems.size()); ++i)
            text << "\n" << added.problems[i];
        if (added.problems.size() > 6)
            text << "\nand " << (added.problems.size() - 6) << " more";
        juce::AlertWindow::showMessageBoxAsync (added.problems.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, "Wavetables", text);
    });
}

void MainComponent::findSoundFile (std::uint32_t id)
{
    chooser = std::make_unique<juce::FileChooser> ("Find the sound file", juce::File(), soundFiles);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, id] (const juce::FileChooser& c)
    {
        const auto path = c.getResult().getFullPathName();
        if (path.isEmpty())
            return;
        loadInBackground (path, [this, id, path] (SamplePtr sample, const juce::String& error)
        {
            if (sample == nullptr)
                return warn ("Find the file", error);
            sounds[path] = sample;
            missing.erase (path);
            editSong ([&] (Song& s) { if (auto* p = s.find (id)) { p->audio.path = path; p->audio.seconds = sample->getSeconds(); } });
        }, longestClip);
    });
}

//==============================================================================
// Every knob gets a track of its own. Asking for the same one again goes back to it.
void MainComponent::automate (const Target& target)
{
    const auto& now = document.project.song;
    for (const auto& c : now.clips)
        if (const auto* p = now.find (c.pattern); p != nullptr && p->kind == Pattern::Kind::automation && p->target == target)
            return openTrack (c.track);

    const auto beat = engine.transport.isPlaying() || ! songMode ? getSongBeat() : songStart;
    std::uint32_t id = 0;
    editProject ([&] (Project& p)
    {
        const auto position = getKnobPosition (target, p);
        const auto name = describe (target, p);
        const auto* made = p.addTrack (Pattern::Kind::automation, name);
        if (made == nullptr)
            return;
        id = made->id;
        auto& pattern = p.song.add (Track (*made));
        pattern.target = target;
        pattern.curve.points = { { 0.0f, position }, { 1.0f, position } };
        pattern.curve.smooth = false;
        p.song.place (pattern.id, id, juce::jlimit (0, Song::maxBars - pattern.bars, (int) (beat / 4.0)) * stepsPerBar, pattern.getSteps());
    });
    if (id == 0)
        return warn ("Automation", "There are as many automation tracks as there can be. Remove one first.");
    openTrack (id);
    playlist.reveal (id);
}

// A strip for each track, in the same order as the playlist
std::vector<int> MainComponent::getChannelsShown() const
{
    std::vector<int> all;
    for (const auto& t : document.project.song.tracks)
    {
        if (const auto channel = tracks::getChannel (t); channel >= 0 && std::find (all.begin(), all.end(), channel) == all.end())
            all.push_back (channel);
        if (t.kind == Pattern::Kind::drums && eachDrum.getToggleState())
            for (int pad = 0; pad < numPads; ++pad)
                all.push_back (tracks::getPad (t.slot, pad));
    }
    for (int i = 0; i < tracks::numSends; ++i)
        if (document.project.mixer.sends[(size_t) i])
            all.push_back (tracks::firstSend + i);
    all.push_back (tracks::master);
    return all;
}

void MainComponent::showSendMenu()
{
    const auto add = [this] (std::optional<EffectType> type)
    {
        auto channel = -1;
        editProject ([&] (Project& p) { channel = p.addSend (type); });
        if (channel >= 0)
            mixer.showTrack (channel);
    };
    juce::PopupMenu menu;
    menu.addSectionHeader ("A send many tracks can share");
    menu.addItem ("Reverb", [add] { add (EffectType::reverb); });
    menu.addItem ("Delay", [add] { add (EffectType::delay); });
    menu.addItem ("Empty", [add] { add ({}); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (newSend));
}

void MainComponent::showKeyMenu()
{
    const auto& song = document.project.song;
    juce::PopupMenu menu;
    for (const auto minor : { true, false })
    {
        if (! minor)
            menu.addColumnBreak();
        menu.addSectionHeader (minor ? "Minor" : "Major");
        for (int root = 0; root < 12; ++root)
        {
            Song named;
            named.keyRoot = root;
            named.keyMinor = minor;
            menu.addItem (named.getKeyName(), true, song.keyRoot == root && song.keyMinor == minor, [this, root, minor] { changeKey (root, minor); });
        }
    }
    menu.addSeparator();
    const auto moves = settings.getBoolValue (keyMovesKey, true);
    menu.addItem ("Move my notes too", true, moves, [this, moves] { settings.setValue (keyMovesKey, ! moves); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (header.key));
}

void MainComponent::changeKey (int root, bool minor)
{
    editSong ([&] (Song& s) { s.changeKey (root, minor, settings.getBoolValue (keyMovesKey, true)); });
}

//==============================================================================
void MainComponent::showMirrorMenu()
{
    const auto playing = devices.getCurrentAudioDeviceType() == "ASIO" ? juce::String() : devices.getAudioDeviceSetup().outputDeviceName;
    const auto outputs = mirror.getOutputs();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Also send the song to");
    for (const auto& output : outputs)
        menu.addItem (output + (output == playing ? " (you're listening here)" : output.startsWith ("CABLE Input") ? "  - for Discord" : ""), output != playing, output == mirror.getOutput(), [this, output]
        {
            const auto result = mirror.open (output);
            if (result.failed())
            {
                mirror.close();
                warn ("Stream mirror", result.getErrorMessage());
            }
            settings.setValue (mirrorKey, mirror.getOutput());
        });
    menu.addSeparator();
    menu.addItem ("Off", true, mirror.getOutput().isEmpty(), [this] { mirror.close(); settings.setValue (mirrorKey, ""); });
    menu.addItem ("How do I set this up?", []
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Stream mirror",
            "The stream mirror plays a second copy of your song on another Windows output. It leaves out the metronome and any sounds you're only trying out.\n\n"
            "OBS and Twitch: pick an output here, then in OBS add an Audio Output Capture source and choose the same one.\n\n"
            "Discord: pick CABLE Input here, then in Discord's voice settings choose CABLE Output as your input device. "
            "Turn off noise suppression there too, or Discord will treat your music as noise.");
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (header.mirrorStamp));
}

void MainComponent::watchMirror()
{
    const auto wanted = mirror.getOutput().isNotEmpty(), running = mirror.isRunning();
    header.mirrorStamp.setState (! wanted ? Stamp::State::off : running ? Stamp::State::on : Stamp::State::lost);

    // Unplugged, or not there yet when Deadbeat opened: keep looking
    if (wanted && ! running && juce::Time::getMillisecondCounter() - lastMirrorTry > 5000)
    {
        lastMirrorTry = juce::Time::getMillisecondCounter();
        const auto output = mirror.getOutput();
        mirror.open (output);
    }
}

//==============================================================================
void MainComponent::askWhereToExport()
{
    const auto name = document.getFile() == juce::File() ? juce::String ("Untitled") : document.getFile().getFileNameWithoutExtension();
    const auto folder = document.getFile() == juce::File() ? juce::File::getSpecialLocation (juce::File::userMusicDirectory) : document.getFile().getParentDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Export to WAV", folder.getChildFile (name + ".wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& c)
    {
        if (c.getResult() != juce::File())
            exportTo (c.getResult().withFileExtension ("wav"));
    });
}

void MainComponent::exportTo (const juce::File& file)
{
    if (exportWindow != nullptr)
        return;

    finishShapes();
    ExportJob job;
    job.project = document.project;
    job.kits = kits;
    if (auto* device = devices.getCurrentAudioDevice())
        job.sampleRate = device->getCurrentSampleRate();

    const auto lost = std::make_shared<juce::StringArray>();
    exportWith ("Export to WAV", "Writing " + file.getFileName(), [file, lost, find = SoundCache { sounds, treated, lost }, job = std::move (job)] (const std::function<bool (double)>& onProgress) mutable
    {
        job.plan = SongPlan::forSong (job.project.song, [&] (const AudioFile& a) { return find.get (a, job.project.bpm, onProgress); });
        return onProgress (0.0) ? exportSong (job, file, onProgress) : juce::Result::fail ({});
    },
    [this, file, lost] (juce::Result result)
    {
        if (result.failed())
            return warn ("Export to WAV", result.getErrorMessage());
        auto text = "Saved " + file.getFullPathName();
        if (! lost->isEmpty())
            text << "\n\nThese sounds are missing, so they're not in it: " << lost->joinIntoString (", ");
        if (isShowing())
            juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, "Export to WAV", text, "Show in Explorer", "Close", this),
                                          [file] (int button) { if (button == 1) file.revealToUser(); });
    });
}

// Slow work with a progress window over the app, so nothing changes meanwhile
void MainComponent::exportWith (const juce::String& title, const juce::String& text, std::function<juce::Result (const std::function<bool (double)>&)> work, std::function<void (juce::Result)> done)
{
    exportProgress = shownProgress = 0.0;
    exportCancelled = false;
    exportWindow = std::make_unique<juce::AlertWindow> (title, text, juce::MessageBoxIconType::NoIcon, this);
    exportWindow->addProgressBarComponent (shownProgress);
    exportWindow->addButton ("Cancel", 1, juce::KeyPress (juce::KeyPress::escapeKey));
    theme::drawSteadily (*exportWindow);
    exportWindow->enterModalState (true, juce::ModalCallbackFunction::create ([self = SafePointer<MainComponent> (this)] (int) { if (self != nullptr) self->exportCancelled = true; }));

    workers.addJob ([this, work = std::move (work), done = std::move (done), self = SafePointer<MainComponent> (this)]
    {
        const auto result = work ([this] (double progress) { exportProgress = progress; return ! exportCancelled && ! closing; });
        juce::MessageManager::callAsync ([self, result, done]
        {
            if (self == nullptr)
                return;
            const auto cancelled = self->exportCancelled && result.failed();       // before the window goes, which counts as cancelling too
            self->exportWindow = nullptr;
            self->grabKeyboardFocus();
            if (! cancelled)
                done (result);
        });
    });
}

//==============================================================================
void MainComponent::checkForUpdate()
{
    lookPanel.setUpdate ("Checking...", "Check for updates", false);
    workers.addJob ([find = findUpdate, self = SafePointer<MainComponent> (this)]
    {
        updates::Release release;
        const auto result = find (release);
        juce::MessageManager::callAsync ([self, release, result]
        {
            if (self == nullptr)
                return;
            const auto isNew = result.wasOk() && updates::isNewer (release.version, DEADBEAT_VERSION);
            self->lookPanel.setUpdate (isNew ? "Version " + release.version + " is out" : result.wasOk() ? juce::String (DEADBEAT_VERSION " is the newest version") : juce::String ("Version " DEADBEAT_VERSION),
                                       isNew ? "Update" : "Check for updates");
            if (result.failed())
                warn ("Check for updates", result.getErrorMessage());
            else if (isNew)
                self->offerUpdate (release);
        });
    });
}

void MainComponent::offerUpdate (const updates::Release& release)
{
    const auto text = "Deadbeat " + release.version + " is out. You have " DEADBEAT_VERSION ".\n\nIt's a " + juce::File::descriptionOfSizeInBytes (release.size)
                      + " download. Deadbeat closes and opens again to finish, and asks about saving your song first.";
    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::InfoIcon, "Update Deadbeat", text, "Update now", "What's new", "Not now", this),
                                  [release, self = SafePointer<MainComponent> (this)] (int button)
    {
        if (self == nullptr)
            return;
        if (button == 1)
            self->getUpdate (release);
        else if (button == 2)
            self->onWebPage (juce::URL (release.page));
    });
}

void MainComponent::getUpdate (const updates::Release& release)
{
    if (exportWindow != nullptr)
        return;
    if (take != nullptr || takingKeys)
        return warn ("Update Deadbeat", "You're recording. Stop first, then update.");

    exportWith ("Update Deadbeat", "Downloading version " + release.version, [release, to = app] (const std::function<bool (double)>& onProgress) { return updates::fetch (release, to, onProgress); },
                [this, release] (juce::Result result)
    {
        if (result.failed())
            return warn ("Update Deadbeat", result.getErrorMessage());
        updateReady = true;
        lookPanel.setUpdate ("Version " + release.version + " is ready", "Restart to update");
        finishUpdate();
    });
}

void MainComponent::finishUpdate()
{
    if (take != nullptr || takingKeys)
        return warn ("Update Deadbeat", "You're recording. Stop first, then update.");

    ifSafeToClose ([this]
    {
        if (const auto result = updates::install (app); result.failed())
        {
            updateReady = false;
            lookPanel.setUpdate ("Version " DEADBEAT_VERSION, "Check for updates");
            return warn ("Update Deadbeat", result.getErrorMessage());
        }
        onRestart (document.getFile());
    });
}

//==============================================================================
// Recordings are joined where they were, on their own channel. Drums and melodies are kept, muted, and a recording of them goes on a track of
// its own that plays through their channel. Either way the effects still come after, so the song sounds the same and stays easy to mix.
void MainComponent::consolidate (std::set<std::uint32_t> clips)
{
    if (exportWindow != nullptr || take != nullptr || takingKeys)
        return;

    struct Group
    {
        int channel = 0;
        Kind kind = Kind::audio;
        std::uint32_t track = 0;
        std::set<std::uint32_t> clips;
        juce::String name;
        juce::File file;
        double seconds = 0.0;
        int from = 0;
    };
    const auto groups = std::make_shared<std::vector<Group>>();
    const auto& song = document.project.song;
    for (const auto& c : song.clips)
    {
        const auto* p = song.find (c.pattern);
        const auto* t = song.findTrack (c.track);
        if (! clips.contains (c.id) || c.muted || p == nullptr || t == nullptr || p->kind == Kind::automation)
            continue;
        const auto channel = p->audio.channel >= 0 ? p->audio.channel : tracks::getChannel (*t);
        auto group = std::find_if (groups->begin(), groups->end(), [&] (const Group& g) { return g.channel == channel && g.kind == p->kind; });
        if (group == groups->end())
        {
            group = groups->insert (group, Group());
            group->channel = channel;
            group->kind = p->kind;
            group->track = t->id;
            group->name = t->name + (p->kind == Kind::audio ? " joined" : " audio");
            group->from = c.start;
        }
        if (c.start < group->from)
            group->track = t->id;
        group->from = juce::jmin (group->from, c.start);
        group->clips.insert (c.id);
    }
    if (groups->empty())
        return warn ("Consolidate", "Pick some clips that aren't muted first. Ctrl+drag over them picks several.");

    finishShapes();
    const auto rate = devices.getCurrentAudioDevice() != nullptr ? devices.getCurrentAudioDevice()->getCurrentSampleRate() : 48000.0;
    const auto lost = std::make_shared<juce::StringArray>();
    for (auto& g : *groups)
    {
        g.file = getNewTake (g.name);
        if (const auto made = g.file.getParentDirectory().createDirectory(); made.failed())
            return warn ("Consolidate", made.getErrorMessage());
    }
    exportWith ("Consolidate", groups->size() == 1 ? "Making " + groups->front().name : "Making " + juce::String (groups->size()) + " recordings",
                [groups, lost, rate, kitsNow = kits, project = document.project, find = SoundCache { sounds, treated, lost }] (const std::function<bool (double)>& onProgress) mutable
    {
        for (size_t i = 0; i < groups->size(); ++i)
        {
            auto& g = (*groups)[i];
            auto job = makePart (project, g.clips, g.channel);
            job.kits = kitsNow;
            job.sampleRate = rate;
            job.plan = SongPlan::forSong (job.project.song, [&] (const AudioFile& a) { return find.get (a, project.bpm, onProgress); });
            const auto result = exportSong (job, g.file, [&] (double p) { return onProgress (((double) i + p) / (double) groups->size()); }, &g.seconds);
            if (result.failed())
            {
                for (size_t n = 0; n < i; ++n)
                    (*groups)[n].file.deleteFile();
                return result;
            }
        }
        return juce::Result::ok();
    },
    [this, groups, lost] (juce::Result result)
    {
        if (result.failed())
            return warn ("Consolidate", result.getErrorMessage());

        std::uint32_t made = 0;
        auto full = false;
        editProject ([&] (Project& p)
        {
            for (const auto& g : *groups)
            {
                const auto* from = p.song.findTrack (g.track);
                if (from == nullptr)
                    continue;
                auto on = g.track;
                Pattern pattern;
                pattern.name = p.song.freeName (g.name);
                pattern.audio.path = g.file.getFullPathName();
                pattern.audio.seconds = g.seconds;
                if (g.kind == Kind::audio)
                {
                    if (tracks::getChannel (*from) != g.channel)
                        pattern.audio.channel = g.channel;
                    std::erase_if (p.song.clips, [&] (const Clip& c) { return g.clips.contains (c.id); });
                }
                else
                {
                    // The same track again if there is one from last time, or a new one just under the original
                    pattern.audio.channel = g.channel;
                    const auto wanted = from->name + " audio";
                    const auto row = (int) (from - p.song.tracks.data());
                    const auto& all = p.song.tracks;
                    const auto old = std::find_if (all.begin(), all.end(), [&] (const Track& t) { return t.kind == Kind::audio && t.name == wanted; });
                    const auto* onto = old != all.end() ? &*old : p.addTrack (Kind::audio, wanted);
                    if (onto == nullptr)
                    {
                        full = true;
                        continue;
                    }
                    on = onto->id;
                    if (const auto now = (int) (onto - p.song.tracks.data()); now == (int) p.song.tracks.size() - 1 && now > row + 1)
                        p.song.moveTrack (on, row + 1 - now);
                    for (auto& c : p.song.clips)
                        if (g.clips.contains (c.id))
                            c.muted = true;
                }
                made = placeSound (p, pattern, g.from, on);
            }
        });
        chooseClip (made);
        if (full)
            warn ("Consolidate", "There are as many audio tracks as there can be. Remove one first.");
        else if (! lost->isEmpty())
            warn ("Consolidate", "These sounds are missing, so they're not in it: " + lost->joinIntoString (", "));
    });
}

//==============================================================================
SamplePtr MainComponent::findTreated (const AudioFile& file) const
{
    const Treatment wanted (file, document.project.bpm);
    for (auto i = wanted.steps.size(); i-- > 0;)
        if (const auto found = treated.find (wanted.steps[i].key); found != treated.end())
            return found->second;
    return findSound (file.path);
}

// Cleans and stretches whatever needs it in the background, once things have been still for a moment. Until then the sound plays as it was.
void MainComponent::watchTreatments()
{
    if (isEditing (Kind::audio, sound))
        if (const auto* p = getPattern())
            audio.setBusy (treating.contains (Treatment (p->audio, document.project.bpm).getKey()));
    if (treatAt == 0 || (juce::int32) (juce::Time::getMillisecondCounter() - treatAt) < 0)
        return;
    treatAt = 0;

    std::set<juce::String> wanted;
    for (const auto& p : document.project.song.patterns)
    {
        const Treatment t (p.audio, document.project.bpm);
        if (p.kind != Kind::audio || ! t.isNeeded())
            continue;
        const auto key = t.getKey();
        for (const auto& step : t.steps)
            wanted.insert (step.key);
        const auto raw = findSound (p.audio.path);
        if (raw == nullptr || treated.contains (key) || treating.contains (key))
            continue;

        // From the last step that's been done already
        auto from = raw;
        size_t first = 0;
        for (size_t i = 0; i < t.steps.size(); ++i)
            if (const auto found = treated.find (t.steps[i].key); found != treated.end())
            {
                from = found->second;
                first = i + 1;
            }

        const auto stop = treating[key] = std::make_shared<std::atomic<bool>> (false);
        workers.addJob ([this, t, key, from, first, stop, self = SafePointer<MainComponent> (this)]
        {
            const auto isCancelled = [&] { return stop->load() || closing.load(); };
            std::vector<std::pair<juce::String, SamplePtr>> made;
            for (auto i = first; i < t.steps.size(); ++i)
                if (const auto next = t.apply (i, made.empty() ? from : made.back().second, isCancelled); next != nullptr)
                    made.emplace_back (t.steps[i].key, next);
                else
                    break;
            juce::MessageManager::callAsync ([self, key, made, stop]
            {
                if (self == nullptr)
                    return;
                if (const auto mine = self->treating.find (key); mine != self->treating.end() && mine->second == stop)
                    self->treating.erase (mine);
                for (const auto& [step, sound] : made)
                    self->treated[step] = sound;
                self->showSong();
            });
        });
    }

    for (auto it = treating.begin(); it != treating.end();)
        if (wanted.contains (it->first))
            ++it;
        else
        {
            *it->second = true;
            it = treating.erase (it);
        }
    std::erase_if (treated, [&] (const auto& each) { return ! wanted.contains (each.first); });
}

} // namespace deadbeat
