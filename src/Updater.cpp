#include "Updater.h"
#include <juce_cryptography/juce_cryptography.h>

namespace deadbeat::updates
{

namespace
{
    constexpr auto newestRelease = "https://api.github.com/repos/zplo123/deadbeat-daw/releases/latest";
    constexpr auto downloads = "https://github.com/zplo123/deadbeat-daw/releases/download/";
    constexpr auto zipName = "Deadbeat-DAW-Windows.zip", appName = "Deadbeat.exe";
    constexpr juce::int64 mostBytes = 500 * 1024 * 1024;

    juce::File getFolder (const juce::File& app)    { return app.getSiblingFile ("Deadbeat update"); }
    juce::File getNew (const juce::File& app)       { return getFolder (app).getChildFile ("new"); }

    // The numbers of a version such as v0.3.3, or none if it's anything else
    std::vector<int> getNumbers (const juce::String& version)
    {
        std::vector<int> numbers;
        for (const auto& part : juce::StringArray::fromTokens (version.trimCharactersAtStart ("v"), ".", ""))
        {
            if (part.isEmpty() || part.length() > 6 || ! part.containsOnly ("0123456789"))
                return {};
            numbers.push_back (part.getIntValue());
        }
        numbers.resize (juce::jmax ((size_t) 4, numbers.size()));      // so 0.4 is the same as 0.4.0
        return numbers;
    }

    std::unique_ptr<juce::InputStream> open (const juce::URL& url, int& status)
    {
        return url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs (8000).withStatusCode (&status));
    }

    // The zip has everything inside one folder
    juce::File findApp (const juce::File& folder)
    {
        const auto found = folder.findChildFiles (juce::File::findFiles, true, appName);
        return found.size() == 1 ? found[0] : juce::File();
    }

    juce::Result download (const Release& release, const juce::File& to, const Progress& onProgress)
    {
        const auto lost = juce::Result::fail ("The download stopped part way. Check your internet connection and try again.");
        int status = 0;
        const auto in = open (release.zip, status);
        if (in == nullptr || status >= 400)
            return juce::Result::fail ("Couldn't download the update. Check your internet connection and try again.");

        juce::FileOutputStream out (to);
        if (out.failedToOpen())
            return out.getStatus();
        juce::HeapBlock<char> buffer (1 << 16);
        for (juce::int64 done = 0; done < release.size;)
        {
            if (! onProgress ((double) done / (double) release.size))
                return juce::Result::fail ({});
            const auto count = in->read (buffer, (int) juce::jmin ((juce::int64) 1 << 16, release.size - done));
            if (count <= 0)
                return lost;
            if (! out.write (buffer, (size_t) count))
                return juce::Result::fail ("Couldn't save the update. The disk may be full.");
            done += count;
        }
        out.flush();
        return out.getStatus();
    }

    juce::Result unpack (const juce::File& file, const juce::File& to, const Progress& onProgress)
    {
        juce::ZipFile zip (file);
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            if (! onProgress ((double) i / zip.getNumEntries()))
                return juce::Result::fail ({});
            if (const auto result = zip.uncompressEntry (i, to); result.failed())
                return result;
            // A full disk goes by without an error, but leaves a file that's too short
            const auto& entry = *zip.getEntry (i);
            if (const auto made = to.getChildFile (entry.filename); ! made.isDirectory() && made.getSize() != entry.uncompressedSize)
                return juce::Result::fail ("Couldn't unpack the update. The disk may be full.");
        }
        return findApp (to) == juce::File() ? juce::Result::fail ("The update doesn't have Deadbeat in it.") : juce::Result::ok();
    }
}

bool isNewer (const juce::String& version, const juce::String& than)
{
    const auto a = getNumbers (version), b = getNumbers (than);
    return ! a.empty() && ! b.empty() && a > b;
}

juce::Result read (const juce::String& json, Release& release)
{
    const auto all = juce::JSON::parse (json);
    Release r;
    r.version = all["tag_name"].toString().trimCharactersAtStart ("v");
    if (getNumbers (r.version).empty())
        return juce::Result::fail ("GitHub's answer didn't make sense. Try again later.");
    r.page = all["html_url"].toString();
    if (! r.page.startsWith ("https://github.com/"))
        r.page = downloadPage;

    if (const auto* assets = all["assets"].getArray())
        for (const auto& asset : *assets)
            if (asset["name"].toString() == zipName)
            {
                const auto address = asset["browser_download_url"].toString(), digest = asset["digest"].toString();
                r.zip = juce::URL (address);
                r.size = (juce::int64) asset["size"];
                r.sha256 = digest.fromFirstOccurrenceOf ("sha256:", false, true).toLowerCase();
                if (address.startsWith (downloads) && r.size > 0 && r.size <= mostBytes && r.sha256.length() == 64 && r.sha256.containsOnly ("0123456789abcdef"))
                {
                    release = r;
                    return juce::Result::ok();
                }
            }
    return juce::Result::fail ("Version " + r.version + " can't be installed from here.");
}

juce::Result findNewest (Release& release)
{
    int status = 0;
    const auto in = open (juce::URL (newestRelease), status);
    if (in == nullptr)
        return juce::Result::fail ("Couldn't reach GitHub. Check your internet connection and try again.");
    if (status != 200)
        return juce::Result::fail ("GitHub couldn't answer just now. Try again later.");
    return read (in->readEntireStreamAsString(), release);
}

juce::Result fetch (const Release& release, const juce::File& app, const Progress& onProgress)
{
    cleanUp (app);
    const auto folder = getFolder (app), zip = folder.getChildFile (zipName);
    if (folder.createDirectory().failed())
        return juce::Result::fail ("Deadbeat isn't allowed to change the folder it's in:\n" + app.getParentDirectory().getFullPathName() + "\n\nMove that folder somewhere else, such as your Documents, and try again.");

    auto result = download (release, zip, [&] (double p) { return onProgress (p * 0.9); });
    if (result.wasOk() && juce::SHA256 (zip).toHexString() != release.sha256)
        result = juce::Result::fail ("The download was damaged on the way, so it wasn't installed. Try again.");
    if (result.wasOk())
        result = unpack (zip, getNew (app), [&] (double p) { return onProgress (0.9 + p * 0.1); });
    if (result.failed())
        cleanUp (app);
    return result;
}

juce::Result install (const juce::File& app)
{
    const auto failed = juce::Result::fail ("Couldn't put the new version in place, so you still have the one you had. Try again.");
    const auto made = findApp (getNew (app)), old = getFolder (app).getChildFile ("old.exe");
    if (made == juce::File())
        return failed;

    // The app goes last, so whatever happens on the way there's one that works
    const auto from = made.getParentDirectory();
    for (const auto& file : from.findChildFiles (juce::File::findFiles, true))
        if (const auto to = app.getSiblingFile (file.getRelativePathFrom (from)); file != made && ! to.exists())
            if (to.getParentDirectory().createDirectory().failed() || ! file.moveFileTo (to))
                return failed;

    // Windows won't delete a program that's running, but it can be moved
    if (! app.moveFileTo (old))
        return failed;
    if (! made.moveFileTo (app))
    {
        old.moveFileTo (app);
        return failed;
    }
    return juce::Result::ok();
}

void cleanUp (const juce::File& app)    { getFolder (app).deleteRecursively(); }

} // namespace deadbeat::updates
