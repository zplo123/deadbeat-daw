#pragma once

#include "PatternArt.h"
#include "engine/Project.h"

namespace deadbeat
{

// Six drums, each with its own grid of steps. Clicking a drum's name opens the list of sounds it could have.
class DrumSheet final : public juce::Component
{
public:
    DrumSheet();
    ~DrumSheet() override;

    std::function<void (int pad)> onChooseSound;
    std::function<void (int pad, int step, int times)> onHit;           // the step of the whole beat, and 0 to clear it
    std::function<void (int pad, int steps)> onGrid;
    std::function<void (int from, int to)> onCopyBar;                   // from -1 to clear it

    juce::TextButton kitButton { "Kit" }, clearButton { "Clear" };      // these go in the title bar

    void setPattern (const Pattern&);
    void setSamples (const std::array<juce::String, numPads>&);         // their names, or what's wrong
    void setPlayhead (double step);                                     // in sixteenths, or -1 when stopped
    void select (int pad);                                              // the one whose sounds are on show, or -1

    void resized() override;

private:
    class Step;
    class Name;
    class Bars;

    void paintSteps (const juce::MouseEvent&);
    void showGridMenu (int pad);

    void showBar (int);

    int selected = -1;
    std::uint32_t shownPattern = 0;
    int bar = 0, numBars = 1, playingBar = -1;                          // one bar shows at a time
    std::unique_ptr<Bars> bars;
    std::array<int, numPads> playing;                                   // the step each row is on, or -1
    std::array<DrumRow, numPads> rows;
    bool brush = true;
    std::array<juce::String, numPads> samples;
    std::vector<std::unique_ptr<Name>> names;
    std::vector<std::unique_ptr<Step>> steps;                           // as many per drum as the finest grid needs
    std::array<juce::TextButton, numPads> grids;
};

} // namespace deadbeat
