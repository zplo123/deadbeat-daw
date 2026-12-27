#pragma once

#include "AudioEditor.h"
#include "Automate.h"
#include "DrumSheet.h"
#include "EditorView.h"
#include "HeaderBar.h"
#include "LatencyView.h"
#include "History.h"
#include "MidiKeys.h"
#include "MixerView.h"
#include "NavBar.h"
#include "PatchShelf.h"
#include "PianoRoll.h"
#include "PlaylistView.h"
#include "PopWindow.h"
#include "ProjectDocument.h"
#include "SampleBrowser.h"
#include "SynthView.h"
#include "engine/Export.h"
#include "engine/FastAudio.h"
#include "engine/StreamMirror.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace deadbeat
{

juce::String getLatencyKey (juce::AudioDeviceManager&);      // for the device as it's set now, or empty if there's none

// The whole window: the transport and toolbar along the top, and a desk below them where the playlist, editor and mixer are pop-up windows.
class MainComponent final : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    enum class Pop { playlist, editor, mixer };     // as on the toolbar
    static constexpr int numPops = 3;

    explicit MainComponent (juce::PropertiesFile& settings, bool openAudio = true);
    ~MainComponent() override;

    std::function<void (const juce::String&)> onTitleChange;

    void openFile (const juce::File&);
    void exportTo (const juce::File&);
    void importAudio (const juce::StringArray& files, int step, std::uint32_t track);      // onto a new track if that one can't take it
    void addTrack (Pattern::Kind, const SynthPatch& = SynthPatch::factory ("Blank"));
    Engine& getEngine()    { return engine; }
    void ifSafeToClose (std::function<void()> then);   // offers to save first if there are unsaved changes

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;  // anywhere in the window

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void startAudio();
    void applyProject();                          // shows and plays whatever has changed
    void editProject (std::function<void (Project&)> edit);
    void editSong (std::function<void (Song&)> edit);
    void editSynth (std::function<void (SynthPatch&)> edit);
    void undo (bool redo);
    void togglePlay();
    void setSongMode (bool);
    void seekSong (double beat);

    // Windows
    PopWindow& at (Pop p) const                   { return *pops[(size_t) p]; }
    bool isOpen (Pop p) const                     { return at (p).isVisible(); }
    void open (Pop);
    void close (Pop);
    void toggle (Pop);                            // from the toolbar: whatever isn't in front comes to the front
    void activate (Pop);                          // it was used last, so keys are for it
    juce::Rectangle<int> getUsualPlace (Pop) const;

    // What's being worked on: one track, and one of its clips. Clip mode loops the bars that clip is in, with everything else that plays there.
    const Track* getTrack() const;                // null if there are none
    const Track* getLast (Pattern::Kind) const;   // the one chosen most recently, or null if there are none
    const Clip* getClip() const;                  // null if the track has none
    const Pattern* getPattern() const;            // that clip's
    void choose (std::uint32_t track);
    void chooseClip (std::uint32_t clip);
    void openTrack (std::uint32_t track);
    void openFromPlaylist (bool sound);           // whichever is chosen: what it plays, or how it sounds
    void openSide (bool sound);                   // of the track being worked on, or of a synth if it only has one side
    void stepClip (int by);
    void startClip();                             // where the work is, for a track with none
    void addClip();                               // after this one
    void editPattern (std::function<void (Pattern&)>);
    double getSongBeat() const                    { return engine.transport.getBeat() + (songMode ? 0.0 : placeBar * 4.0); }
    double getStepIn (double songStep) const;     // to the pattern, wrapped round
    bool isEditing (Pattern::Kind, bool sound) const;     // in the editor
    void showSong();                              // and everything else that depends on what's being worked on
    void showEditor();
    juce::String getEditorTip() const;

    void showAddMenu (juce::Component& near);
    void showTrackMenu (std::uint32_t track, juce::Component& near);
    void showClipMenu();
    void showLengthMenu();
    void askForName (juce::Component& near, const juce::String& now, std::function<void (const juce::String&)>);

    void addPatches (juce::PopupMenu&, int now, std::function<void (int index)>);
    void showPatchMenu (juce::Component& near);
    void loadPatch (int index);
    void savePatch (const juce::String& name);
    void addTables();                                    // asks which files to bring in
    bool typeNote (const juce::KeyPress&);
    bool canType() const                          { return synthShown >= 0 && front == Pop::editor && isOpen (front) && getTrack()->kind == Pattern::Kind::notes; }
    void releaseTyped();                          // lets go of letters that are no longer held down

    void showFileMenu();
    void showAudioSettings();
    Latency getLatency();
    LatencyView::State getLatencyState();
    void measureLatency();
    void forgetLatency();
    void goFaster();
    void watchLatencyTest();
    void newProject();
    void openProject();
    void updateTitle();
    void updateDevice();

    using Loaded = std::function<void (SamplePtr, const juce::String& error)>;
    void loadInBackground (const juce::String& path, Loaded, double longestSeconds = longestHit);
    void loadPads();
    void publishKit (int machine);
    void showDrums();
    void showSendMenu();
    void browseFor (int pad);                     // opens the list of sounds for a drum
    void useSample (const juce::String& path);    // for that drum
    void auditionSample (const juce::String& path);
    void showKitMenu();
    void fillKit (int machine, int genre);
    void fillStarterKit (Project&, int machine);  // the drums every drum machine starts with
    int getStarterGenre() const;                  // -1 if there are no drums to be had
    void scanLibrary (const juce::File& folder);
    void chooseLibraryFolder();

    // In MainStudio.cpp
    void startStudio (bool openAudio);
    void record();                                // starts or stops
    void recordMic();
    void recordKeys();
    bool recordsKeys() const;                     // rather than the mic
    AudioEditor::State getRecordState();
    void useMic (const juce::String& name);
    void endTake();
    void takeKey (int pitch, int volume, double beat);
    void finishKey (int pitch, double beat);
    void addPlayedNotes (bool all);
    SamplePtr findSound (const juce::String& path) const;
    void loadSounds();
    ClipLook getLook();
    void bringInSounds();
    void findSoundFile (std::uint32_t pattern);
    static std::uint32_t placeSound (Project&, Pattern, int step, std::uint32_t track);     // returns its clip
    void automate (const Target&);
    std::vector<int> getChannelsShown() const;
    void showMirrorMenu();
    void watchMirror();
    void askWhereToExport();
    void exportWith (const juce::String& title, const juce::String& text, std::function<juce::Result (const std::function<bool (double)>& onProgress)> work, std::function<void (juce::Result)> done);
    void consolidate (std::set<std::uint32_t> clips);    // into one recording for each channel they play through
    juce::File getNewTake (const juce::String& name) const;
    SamplePtr findTreated (const AudioFile&) const;       // cleaned and stretched, or as near to it as there is so far
    void watchTreatments();

    juce::PropertiesFile& settings;
    ProjectDocument document;
    Engine engine;
    DeviceManager devices;
    std::unique_ptr<MidiKeys> midi;
    StreamMirror mirror { engine };
    juce::uint32 lastMirrorTry = 0;

    HeaderBar header;
    NavBar nav;
    HelpLine help;
    PlaylistView playlist;
    DrumSheet drums;
    PianoRollView roll;
    SynthView synthView;
    AudioEditor audio;
    CurveEditor curve;
    MixerView mixer;
    SampleBrowser browser;
    juce::Component mixerTools;
    juce::TextButton eachDrum { "Show every drum" }, newSend { "+ Send" };
    juce::TextButton notesTab { "Notes" }, soundTab { "Sound" }, clipBefore { "<" }, clipButton, clipAfter { ">" }, clipNew { "+" }, lengthButton;
    bool synthFrame = false;
    TitleRow editorTitle;
    EditorView editor;
    juce::Component desk;
    std::array<std::unique_ptr<PopWindow>, numPops> pops;    // after what's in them, so they let go of it first
    Pop front = Pop::playlist;
    PatchShelf shelf;
    juce::Component::SafePointer<juce::DialogWindow> audioWindow;

    std::optional<int> measuredLatency;           // for the device as it's set now
    int latencyMeasuredAt = 0;                    // which opening of the device that was on
    std::shared_ptr<LatencyTest> latencyTest;
    juce::String latencyTestKey;                  // the device it started on
    int latencyTestOpening = 0;
    juce::uint32 latencyTestEnd = 0;
    LatencyView::State::Test latencyResult {};

    History history;
    std::optional<Project> shown;                 // the project as the screen and engine have it
    int lastEditClick = -1;                       // edits made during one mouse press are undone together
    bool joinEdit = false;                        // makes the next edit part of the last one

    std::uint32_t chosen = 0, current = 0;        // a track, and one of its clips
    std::array<std::uint32_t, 4> last {};         // tracks, by kind
    std::array<int, 4> lastSlot {};               // and their sounds, for when undo takes the track itself away
    Pattern::Kind chosenKind = Pattern::Kind::drums;
    int placeBar = 0, placeBars = 4;              // the part of the song being worked on
    bool sound = false;                           // whether the editor shows how a track sounds, rather than what it plays
    std::uint32_t patternShown = 0;               // in the audio or automation editor
    int drumShown = 0;                            // whose sounds are on show
    juce::String soundBrowsed;                    // and the one it had when they were

    int synthShown = -1, screenKey = -1;          // synthShown is a slot
    struct Typed { int synth = 0, pitch = -1; };
    std::array<Typed, 16> typed {};               // notes held on the computer keyboard
    int typedLowest = 48;
    bool songMode = false;
    double songStart = 0.0, clipStart = 0.0;      // where Play starts from, which is where the playhead was last put. The second is from the start of the part that loops.

    std::shared_ptr<Recording> take;              // while recording the mic
    int takeStep = 0;
    std::uint32_t takeTrack = 0, takePattern = 0; // where the mic or the keys are going
    double takeDelay = 0.0;                       // seconds between hearing the song and what you play arriving
    struct KeyDown { double beat = 0.0; int volume = 0; };
    bool takingKeys = false, firstOfTake = false;
    std::array<KeyDown, 128> keysDown {};
    std::vector<Note> played;

    std::map<juce::String, SamplePtr> sounds;     // for audio clips, by path
    std::set<juce::String> askedFor, missing;

    std::map<juce::String, SamplePtr> treated;    // by their treatment's key
    std::map<juce::String, std::shared_ptr<std::atomic<bool>>> treating;     // and those being worked on. True stops them.
    juce::uint32 treatAt = 0;                     // when to start on any that are missing, or 0

    std::unique_ptr<juce::AlertWindow> exportWindow;
    double shownProgress = 0.0;
    std::atomic<double> exportProgress { 0.0 };
    std::atomic<bool> exportCancelled { false };
    std::unique_ptr<juce::FileChooser> chooser;

    std::array<std::array<SamplePtr, numPads>, maxDrums> samples;
    std::array<std::array<juce::String, numPads>, maxDrums> sampleNotes;    // what to say where there's no sample
    std::array<KitPtr, maxDrums> kits;
    LibraryPtr library;
    juce::Random random;
    bool wantsStarterKit = false;                 // fill an empty new project once the library is ready
    juce::String auditionPath;                    // the latest sound asked for; slower loads before it are dropped
    std::unique_ptr<juce::FileChooser> folderChooser;
    std::atomic<bool> closing { false };
    juce::ThreadPool workers { 2 };               // last, so its jobs end before anything they use
};

} // namespace deadbeat
