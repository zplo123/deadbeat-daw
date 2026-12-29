#pragma once

#include "Automate.h"
#include "EffectList.h"
#include "EffectView.h"
#include "EqView.h"
#include "MeterViews.h"
#include "Sheets.h"
#include "ShaperView.h"
#include "engine/Project.h"

namespace deadbeat
{

// The mixer: a strip for every track, and beside them the chosen track's effects and the controls of the one being worked on.
class MixerView final : public juce::Component
{
public:
    MixerView();
    ~MixerView() override;

    std::function<void (std::function<void (MixerSettings&)>)> onEdit;
    std::function<void (const Target&)> onAutomate;
    std::function<void (int channel)> onRemoveSend;
    std::function<void (int channel, juce::Component& near)> onRename, onPresets, onSavePreset;

    // Effects with more to them have windows of their own, so the mixer stays in sight
    enum Window { shaperWindow, eqWindow, tonalWindow, loudnessWindow, numWindows };
    std::function<void (int window, bool open)> onWindow;                 // to open one, or close it when its effect has gone
    juce::Component& getContent (int window);
    juce::String getTitle (int window) const;
    void leave (int window)      { opened[(size_t) window] = 0; }         // it was closed
    static int getWindow (EffectType);                                    // -1 for effects without one
    ShaperView shaper;
    EqView eq;
    TonalView tonalBalance;
    LoudnessView loudness;

    void setMixer (const MixerSettings&, const std::vector<int>& tracksShown, std::vector<juce::String> trackNames, const juce::String& songKey, int keyNotes, double bpm);
    void showTrack (int track);
    void showEffect (std::uint32_t id);                                   // and its window, if it has one
    int getTrackShown() const    { return track; }
    void updateMeters (Engine&);
    void resized() override;

private:
    class Strip;
    class EqCurve;
    class StripSheet;
    class Rack;
    class EffectPanel;

    const TrackSettings& getTrack() const    { return settings.tracks[(size_t) track]; }
    const EffectSettings* getEffect() const;

    void select (int track, std::uint32_t effect = 0);
    void editTrack (int track, std::function<void (TrackSettings&)>);
    void editEffect (std::uint32_t id, std::function<void (EffectSettings&)>);
    void add (int track, EffectSettings);
    void remove (int track, std::uint32_t id);
    void move (int track, std::uint32_t id, int newIndex);
    void showEffectMenu (int track, std::uint32_t id, juce::Component& at);
    void browse (bool);
    void close();                                         // puts away the effect being worked on, or the ones to add. Nothing is removed.
    bool isBrowsing() const    { return browsing || (getTrack().effects.empty() && ! closed); }
    bool isPanelOpen() const   { return isBrowsing() || ! closed; }
    void openWindow (std::uint32_t id);
    void showWindows();
    int findChannel (std::uint32_t effectId) const;       // the one it's on, or -1
    void refresh();

    MixerSettings settings;
    std::vector<int> shown;
    std::vector<juce::String> names = std::vector<juce::String> (tracks::count);
    int track = tracks::master;
    juce::String songKey;
    int keyNotes = 0xfff;
    double bpm = 120.0;
    std::uint32_t effect = 0;

    std::unique_ptr<StripSheet> strips;
    std::unique_ptr<Rack> rack;
    std::unique_ptr<EffectPanel> panel;
    EffectPicker picker { EffectGroup::all() };
    bool browsing = false;                                // choosing an effect to add
    bool closed = false, wasOpen = true;                  // it stays closed until an effect is clicked or added
    std::array<std::uint32_t, numWindows> opened {};      // whichever track is chosen, each stays with its effect
};

} // namespace deadbeat
