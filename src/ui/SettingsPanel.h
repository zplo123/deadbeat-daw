#pragma once

#include "PatternArt.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace deadbeat
{

// How Deadbeat looks: its style, its three colours and its letters. Everything changes as soon as it's picked. Its version is at the bottom.
class SettingsPanel final : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int width = 432, height = 534;

    SettingsPanel();
    ~SettingsPanel() override;

    std::function<void (const theme::Look&)> onChange;
    std::function<theme::Look (int style)> getLast;       // with the colours that style had when it was last used
    std::function<void()> onClose, onUpdate;

    void setUpdate (const juce::String& says, const juce::String& button, bool enabled = true);

    void refresh();                                       // to the look as it is now
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Swatch;
    enum Row { mainColour, secondaryColour, accentColour, numRows };
    static constexpr int numSwatches = 8;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void change (std::function<void (theme::Look&)>);
    void pick (int row);                                  // any colour at all, or -1 to put that away

    juce::TextButton closeButton { "X" }, updateButton;
    juce::String version;
    juce::Rectangle<int> versionPlace;
    std::vector<std::unique_ptr<juce::TextButton>> styles, fonts, more;
    std::vector<std::unique_ptr<Swatch>> swatches;
    juce::ColourSelector any { juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour | juce::ColourSelector::showColourspace, 4, 6 };
    int picking = -1;
    std::array<juce::Rectangle<int>, 3> headings;
    std::array<juce::Rectangle<int>, numRows> names;
};

// Gives text boxes their new letters and colours after the look has changed, and lays everything out again if need be
void takeNewLook (juce::Component&, bool layOut);

} // namespace deadbeat
