#include "ProjectDocument.h"

namespace deadbeat
{

ProjectDocument::ProjectDocument (juce::PropertiesFile& s)
    : FileBasedDocument (".deadbeat", "*.deadbeat", "Open a Deadbeat project", "Save this Deadbeat project"),
      settings (s)
{
}

void ProjectDocument::reset()
{
    project = Project::fresh();
    setFile ({});
    setChangedFlag (false);
    onLoaded();
}

juce::String ProjectDocument::getDocumentTitle()
{
    return getFile() == juce::File() ? "Untitled" : getFile().getFileNameWithoutExtension();
}

juce::Result ProjectDocument::loadDocument (const juce::File& file)
{
    const auto result = Project::load (file, project);

    if (result.wasOk())
        onLoaded();

    return result;
}

juce::Result ProjectDocument::saveDocument (const juce::File& file)
{
    return project.save (file);
}

juce::File ProjectDocument::getLastDocumentOpened()
{
    const auto path = settings.getValue ("lastProject");
    return path.isEmpty() ? juce::File() : juce::File (path);
}

void ProjectDocument::setLastDocumentOpened (const juce::File& file)
{
    settings.setValue ("lastProject", file.getFullPathName());
}

} // namespace deadbeat
