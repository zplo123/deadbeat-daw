#pragma once

#include "PatternArt.h"
#include "SynthParts.h"
#include "engine/Project.h"

namespace deadbeat
{

// The whole synth: every knob, what moves what, and a keyboard to try it on.
class SynthView final : public juce::Component
{
public:
    SynthView();
    ~SynthView() override;

    std::function<void (std::function<void (SynthPatch&)>)>& onEdit;       // for the synth on show
    std::function<void (const Target&)> onAutomate;
    std::function<void (juce::Component& near)> onPatchMenu;
    std::function<void (int by)> onStepPatch;                              // to the next or previous one
    std::function<void (const juce::String& name)> onSavePatch;
    std::function<void()> onAddTables, onShowTables;                       // for your own waves
    std::function<void (int pitch, int volume)> onKey;
    std::function<void()> onKeysUp;

    void setSynth (const SynthPatch&, int slot);
    void update (const SynthScope&);                                       // every frame
    void refreshTables();                                                  // after some are added
    juce::Component& getPatchBar();                                        // for the title bar above
    bool handleKey (const juce::KeyPress&);
    void setTypedKeys (const juce::String& keys, int lowest);              // the letters to show on the keyboard

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Parts;
    void refresh();
    void drag (juce::Point<int> screen);
    void drop (juce::Point<int> screen);

    SynthFace face;
    int synth = 0;
    std::unique_ptr<Parts> parts;
    std::optional<juce::Point<int>> tag;                                   // where a link is being dragged
};

} // namespace deadbeat
