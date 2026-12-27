#pragma once

#include "engine/Project.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace deadbeat
{

// The open project plus its file: tracks unsaved changes and runs the open/save dialogs.
class ProjectDocument final : public juce::FileBasedDocument
{
public:
    explicit ProjectDocument (juce::PropertiesFile& settings);

    Project project = Project::fresh();
    std::function<void()> onLoaded;   // the project was replaced by another one

    void reset();

    juce::String getDocumentTitle() override;
    juce::Result loadDocument (const juce::File&) override;
    juce::Result saveDocument (const juce::File&) override;
    juce::File getLastDocumentOpened() override;
    void setLastDocumentOpened (const juce::File&) override;

private:
    juce::PropertiesFile& settings;
};

} // namespace deadbeat
