#include "PatchShelf.h"

namespace deadbeat
{

PatchShelf::PatchShelf (juce::File f) : folder (std::move (f))    { refresh(); }

juce::File PatchShelf::getUsualFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Deadbeat").getChildFile ("Patches");
}

int PatchShelf::find (const juce::String& name) const
{
    const auto found = std::find_if (patches.begin(), patches.end(), [&] (const SynthPatch& p) { return p.name.equalsIgnoreCase (name); });
    return found == patches.end() ? -1 : (int) (found - patches.begin());
}

void PatchShelf::refresh()
{
    patches = SynthPatch::factory();
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*" + juce::String (extension));
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });

    for (const auto& file : files)
        if (const auto contents = juce::JSON::parse (file); contents.isObject() && contents["values"].isObject())
        {
            patches.push_back (SynthPatch::fromVar (contents));
            patches.back().name = file.getFileNameWithoutExtension();      // so renaming the file renames the patch
        }
}

juce::Result PatchShelf::save (SynthPatch& patch)
{
    refresh();
    const auto wanted = juce::File::createLegalFileName (patch.name).trim();
    auto name = wanted.isEmpty() ? juce::String ("My patch") : wanted;
    const auto first = name;
    for (int n = 2; find (name) >= 0 || folder.getChildFile (name + extension).exists(); ++n)
        name = first + " " + juce::String (n);

    patch.name = name;
    if (const auto made = folder.createDirectory(); made.failed())
        return made;
    if (! folder.getChildFile (name + extension).replaceWithText (juce::JSON::toString (patch.toVar())))
        return juce::Result::fail ("Couldn't write to " + folder.getFullPathName());

    refresh();
    return juce::Result::ok();
}

} // namespace deadbeat
