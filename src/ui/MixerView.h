#pragma once

#include "Automate.h"
#include "Sheets.h"
#include "ShaperView.h"
#include "engine/Project.h"

namespace deadbeat
{

// The mixer: a strip for every track, and beside them an order form to add effects and the chosen effect's controls.
class MixerView final : public juce::Component
{
public:
    MixerView();
    ~MixerView() override;

    std::function<void (std::function<void (MixerSettings&)>)> onEdit;
    std::function<void (const Target&)> onAutomate;
    std::function<void (int channel)> onRemoveSend;

    void setMixer (const MixerSettings&, const std::vector<int>& tracksShown, std::vector<juce::String> trackNames, const juce::String& songKey);
    void showTrack (int track);
    int getTrackShown() const    { return track; }
    void updateMeters (Engine&);
    bool handleKey (const juce::KeyPress&);
    void resized() override;

private:
    class Slot;
    class Strip;
    class EqCurve;
    class StripSheet;
    class OrderForm;
    class EffectPanel;

    const TrackSettings& getTrack() const    { return settings.tracks[(size_t) track]; }
    const EffectSettings* getEffect() const;

    void select (int track, std::uint32_t effect = 0);
    void editTrack (int track, std::function<void (TrackSettings&)>);
    void editEffect (std::uint32_t id, std::function<void (EffectSettings&)>);
    void add (int track, EffectSettings);
    void remove (int track, std::uint32_t id);
    void move (int track, std::uint32_t id, int newIndex);
    void showSlotMenu (int track, std::uint32_t id, juce::Component& at);
    void showAddMenu (int track, juce::Component& at);
    void openShaper (std::uint32_t id);                   // over the whole mixer, or 0 to go back
    void refresh();

    MixerSettings settings;
    std::vector<int> shown;
    std::vector<juce::String> names = std::vector<juce::String> (tracks::count);
    int track = tracks::master;
    juce::String songKey;
    std::uint32_t effect = 0;

    std::unique_ptr<StripSheet> strips;
    std::unique_ptr<OrderForm> form;
    std::unique_ptr<EffectPanel> panel;
    ShaperView shaper;
    std::uint32_t shaperOpen = 0;
};

} // namespace deadbeat
