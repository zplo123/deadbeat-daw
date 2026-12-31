#pragma once

#include <juce_core/juce_core.h>

// Finds newer versions of Deadbeat on GitHub and puts them in place of this one. All of it but isNewer() and read() can be slow, so call it
// from a background thread.
namespace deadbeat::updates
{

struct Release
{
    juce::String version, page;                           // such as 0.3.3, and where to read about it
    juce::URL zip;
    juce::int64 size = 0;
    juce::String sha256;                                  // what the zip has to add up to
};

inline constexpr auto downloadPage = "https://github.com/zplo123/deadbeat-daw/releases/latest";

bool isNewer (const juce::String& version, const juce::String& than);

// From what GitHub says about a release. Fails if it has no zip for Windows, or one that couldn't be checked once it's here.
juce::Result read (const juce::String& json, Release&);
juce::Result findNewest (Release&);

// Progress runs from 0 to 1, and returning false cancels, which fails
using Progress = std::function<bool (double)>;

// Downloads, checks and unpacks it into a folder beside the app, which goes on running as it was
juce::Result fetch (const Release&, const juce::File& app, const Progress&);

// Puts what was fetched in place of the app, which can be running. If it can't, the app is left as it was.
// Only the app itself is replaced. Any other file that's there already may have been changed by hand, so it stays.
juce::Result install (const juce::File& app);

// Clears away what an update leaves behind, such as the old app, which can't be deleted while it's running
void cleanUp (const juce::File& app);

} // namespace deadbeat::updates
