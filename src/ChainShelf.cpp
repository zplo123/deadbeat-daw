#include "ChainShelf.h"

namespace deadbeat
{

ChainShelf::ChainShelf (juce::File f) : folder (std::move (f)) {}

juce::File ChainShelf::getUsualFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Deadbeat").getChildFile ("Mixer presets");
}

juce::StringArray ChainShelf::getNames() const
{
    juce::StringArray names;
    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*" + juce::String (extension)))
        names.add (file.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

std::optional<std::vector<EffectSettings>> ChainShelf::load (const juce::String& name) const
{
    const auto contents = juce::JSON::parse (folder.getChildFile (name + extension));
    if (! contents["effects"].isArray())
        return {};
    return effectsFromVar (contents["effects"]);
}

juce::Result ChainShelf::save (juce::String& name, const std::vector<EffectSettings>& effects) const
{
    const auto wanted = juce::File::createLegalFileName (name).trim();
    const auto first = wanted.isEmpty() ? juce::String ("My preset") : wanted;
    name = first;
    for (int n = 2; folder.getChildFile (name + extension).exists(); ++n)
        name = first + " " + juce::String (n);

    if (const auto made = folder.createDirectory(); made.failed())
        return made;
    auto* root = new juce::DynamicObject();
    root->setProperty ("effects", effectsToVar (effects));
    if (! folder.getChildFile (name + extension).replaceWithText (juce::JSON::toString (juce::var (root))))
        return juce::Result::fail ("Couldn't write to " + folder.getFullPathName());
    return juce::Result::ok();
}

} // namespace deadbeat
