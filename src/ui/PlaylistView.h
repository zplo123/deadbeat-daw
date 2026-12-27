#pragma once

#include "PatternPicker.h"

namespace deadbeat
{

// The whole song. Every line is a track with one sound of its own, and clips of it are placed along the line.
class PlaylistView final : public juce::Component
{
public:
    enum Edges { extend, repeat, stretch };

    PlaylistView();
    ~PlaylistView() override;

    std::function<void (std::function<void (Project&)>)> onEdit;
    std::function<void (std::uint32_t clip)> onChooseClip, onOpenClip;       // pressing one, and double-clicking it
    std::function<void (std::uint32_t track)> onOpenTrack;                       // from clicking its name
    std::function<void (std::uint32_t track, juce::Component& near)> onTrackMenu;
    std::function<void (juce::Component& near)> onAddTrack;
    std::function<void (double step)> onSeek;
    std::function<void (const std::set<std::uint32_t>& clips)> onConsolidate;
    std::function<void (int)> onEdges;
    std::function<void (const juce::StringArray& files, int step, std::uint32_t track)> onDropFiles;    // the track is 0 below the last one

    void setProject (const Project&, std::uint32_t track, std::uint32_t clip);   // what's being worked on
    void setLoop (int step, int length);                   // the part Play goes round and round, or no length for the whole song
    void forgetPick();                                     // and what was copied, before showing another project
    void setEdges (int how);                               // what dragging the end of a clip does
    void setLook (const ClipLook& l)                       { look = l; }
    void setTake (int step, std::uint32_t track);          // where a recording is being made, or -1
    void setPlayhead (double step, bool playing);          // -1 hides it
    void reveal (std::uint32_t track);                     // scrolls to it
    std::uint32_t getSelected() const                      { return selected; }
    bool handleKey (const juce::KeyPress&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Timeline;

    void refresh();
    void explain (const juce::String& why);
    void duplicateSelected();
    void splitSelected();
    void muteSelected();
    void deleteSelected();
    void copyMarked();
    void paste();
    void moveMarked (int steps);
    void showMade (const std::vector<std::uint32_t>& clips);     // highlights what was just added
    void editSounds (std::function<void (AudioFile&)>);    // the highlighted ones
    void changeSounds (std::function<void (Song&, const Clip&)>);
    void showSoundMenu (std::uint32_t clip);
    void useEdges (int how);
    int getUnit() const                                    { return juce::jmax (1, snap); }
    bool isHeard (const Track&) const;

    Project project;
    Song& song = project.song;
    ClipLook look;
    std::uint32_t chosenTrack = 0, selected = 0, takeTrack = 0;
    std::set<std::uint32_t> marked;                        // the highlighted clips, which the buttons and keys work on
    std::vector<Copied> clipboard;
    int edges = extend;
    int takeStep = -1, snap = stepsPerBar, loopStart = 0, loopLength = 0;
    double head = -1.0;

    static constexpr std::array<int, 5> lengths { 0, 1, 4, stepsPerBar, 4 * stepsPerBar };
    std::array<juce::TextButton, 5> snaps { juce::TextButton ("None"), juce::TextButton ("Step"), juce::TextButton ("Beat"), juce::TextButton ("Bar"), juce::TextButton ("4 bars") };
    juce::TextButton duplicate { "Duplicate" }, split { "Split" }, mute { "Mute" }, remove { "Delete" }, lock { "Lock to tempo" }, clean { "Remove noise" }, join { "Consolidate" };
    juce::Slider amount { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    std::array<juce::TextButton, 3> ends { juce::TextButton ("Extend"), juce::TextButton ("Loop"), juce::TextButton ("Stretch") };
    juce::String chosenText;
    juce::Rectangle<int> snapLabel, endsLabel, nameArea;
    PatternPicker picker;
    std::unique_ptr<Timeline> timeline;
};

} // namespace deadbeat
