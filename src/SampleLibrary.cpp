#include "SampleLibrary.h"
#include <filesystem>
#include <map>
#include <numeric>

namespace deadbeat
{

const std::array<const char*, SampleLibrary::numTypes> SampleLibrary::typeNames {
    "Kicks", "Snares", "Claps", "Hats", "Percussion", "Cymbals", "808s and bass", "Fills",
    "Drum loops", "Melody loops", "One shots", "Effects", "Vocals", "Other" };

namespace
{
    bool containsAny (const juce::String& text, std::initializer_list<const char*> words)
    {
        return std::any_of (words.begin(), words.end(), [&] (auto* word) { return text.contains (word); });
    }

    // folder is lower case with spaces removed
    SampleLibrary::Type typeFromFolder (const juce::String& folder)
    {
        using L = SampleLibrary;
        if (containsAny (folder, { "drumloop", "toploop" }))              return L::drumLoops;
        if (containsAny (folder, { "melod" }))                            return L::melodyLoops;
        if (containsAny (folder, { "fill" }))                             return L::fills;
        if (containsAny (folder, { "kick" }))                             return L::kicks;
        if (containsAny (folder, { "snare", "clap" }))                    return L::snares;
        if (containsAny (folder, { "vocal", "chant", "quote" }))          return L::vocals;   // before hats: "cHANTs"
        if (containsAny (folder, { "hat" }))                              return L::hats;
        if (containsAny (folder, { "cymbal", "crash", "ride" }))          return L::cymbals;
        if (containsAny (folder, { "perc" }))                             return L::percussion;
        if (containsAny (folder, { "808", "bass" }) || folder == "sub")   return L::basses;
        if (containsAny (folder, { "oneshot", "instrument" }))            return L::oneShots;
        if (folder == "fx" || containsAny (folder, { "sfx" }))            return L::effects;
        return L::other;
    }

    // Folders are mostly tidy, but some hold a few loops and crashes, and snares and claps share one
    SampleLibrary::Type refineType (SampleLibrary::Type type, const juce::String& pack, const juce::String& name)
    {
        using L = SampleLibrary;
        const auto file = name.toLowerCase(), folder = pack.toLowerCase();

        if (! L::isDrum (type))
            return type;

        if (file.contains ("loop"))
            return L::drumLoops;

        const auto words = juce::StringArray::fromTokens (file, " -_.()", {});
        if (! containsAny (file, { "hat", "hh", "snare", "clap", "kick" })
            && (containsAny (file, { "crash", "cymbal" }) || words.contains ("ride")))
            return L::cymbals;

        if (type == L::snares && ! file.contains ("snare")
            && (file.contains ("clap") || (folder.contains ("clap") && ! folder.contains ("snare"))))
            return L::claps;

        return type;
    }

    // Packs shorten open hat to OH
    bool isOpenHat (const SampleLibrary::Sound& sound)
    {
        return sound.type == SampleLibrary::hats && (sound.searchText.contains ("open") || juce::StringArray::fromTokens (sound.searchText, " -_/()", {}).contains ("oh"));
    }

    juce::String squash (const juce::String& text)    { return text.toLowerCase().removeCharacters (" _-"); }

    juce::String tidyGenre (const juce::String& folder)
    {
        const auto plain = squash (folder);
        if (plain == "hiphop")       return "Hip hop";
        if (plain == "808")          return "808s";
        if (folder.length() <= 3)    return folder.toUpperCase();
        return folder.substring (0, 1).toUpperCase() + folder.substring (1).toLowerCase();
    }
}

LibraryPtr SampleLibrary::scan (const juce::File& folder, const std::atomic<bool>& cancelled)
{
    namespace fs = std::filesystem;
    auto library = std::make_shared<SampleLibrary>();
    library->folder = folder;

    const juce::String prefix ("\\\\?\\");   // allows paths over 260 characters
    const auto root = prefix + folder.getFullPathName();
    std::vector<Genre> found;
    std::error_code error;

    for (fs::recursive_directory_iterator it (fs::path (root.toWideCharPointer()), fs::directory_options::skip_permission_denied, error), end;
         ! error && it != end; it.increment (error))
    {
        if (cancelled)
            return nullptr;

        const juce::String full (it->path().c_str());
        const auto file = full.fromLastOccurrenceOf ("\\", false, false);
        const auto extension = file.fromLastOccurrenceOf (".", true, false).toLowerCase();
        std::error_code ignored;

        // "._" files are leftovers from Macs, not sounds
        if (file.startsWith ("._") || ! juce::StringArray { ".wav", ".aif", ".aiff", ".mp3", ".flac", ".ogg" }.contains (extension)
            || it->is_directory (ignored))
            continue;

        auto parts = juce::StringArray::fromTokens (full.substring (root.length() + 1), "\\", "");
        parts.remove (parts.size() - 1);

        if (parts.isEmpty())
            parts.add ("Loose");

        // FX, 808 and the like hold packs directly. Genres have a folder per type first.
        const auto topType = typeFromFolder (squash (parts[0]));
        const auto genreName = tidyGenre (parts[0]);
        auto genre = std::find_if (found.begin(), found.end(), [&] (const Genre& g) { return g.name == genreName; });
        if (genre == found.end())
            genre = found.insert (found.end(), Genre { genreName, false, {} });

        Sound sound;
        sound.path = full.substring (prefix.length());
        sound.name = file.upToLastOccurrenceOf (".", false, false);
        sound.genre = (int) std::distance (found.begin(), genre);
        sound.type = topType != other ? topType : typeFromFolder (squash (parts[1]));
        parts.removeRange (0, topType != other ? 1 : 2);
        sound.pack = parts.joinIntoString (" / ");
        sound.type = refineType (sound.type, sound.pack, sound.name);
        sound.searchText = (genreName + " " + sound.pack + " " + sound.name).toLowerCase();
        sound.bytes = (juce::int64) it->file_size (ignored);
        ++genre->counts[(size_t) sound.type];
        library->sounds.push_back (std::move (sound));
    }

    for (auto& genre : found)
        genre.hasDrums = genre.counts[kicks] > 0 && genre.counts[snares] + genre.counts[claps] > 0 && genre.counts[hats] > 0;

    // Real genres first, then the rest, each alphabetically
    std::vector<int> order (found.size()), newIndex (found.size());
    std::iota (order.begin(), order.end(), 0);
    std::sort (order.begin(), order.end(), [&] (int a, int b)
    {
        const auto &x = found[(size_t) a], &y = found[(size_t) b];
        return x.hasDrums != y.hasDrums ? x.hasDrums : x.name.compareNatural (y.name) < 0;
    });

    for (size_t i = 0; i < order.size(); ++i)
    {
        newIndex[(size_t) order[i]] = (int) i;
        library->genres.push_back (found[(size_t) order[i]]);
    }

    for (auto& sound : library->sounds)
        sound.genre = newIndex[(size_t) sound.genre];

    std::sort (library->sounds.begin(), library->sounds.end(), [] (const Sound& a, const Sound& b)
    {
        if (a.genre != b.genre)    return a.genre < b.genre;
        if (a.type != b.type)      return a.type < b.type;
        if (a.pack != b.pack)      return a.pack.compareNatural (b.pack) < 0;
        return a.name.compareNatural (b.name) < 0;
    });

    // File names are all over the place, so each drum is numbered within its genre and type instead
    std::map<std::pair<int, juce::String>, int> counts;
    for (auto& sound : library->sounds)
    {
        constexpr std::array<const char*, 5> singles { "kick", "snare", "clap", "hat", "perc" };
        const juce::String kind = ! isDrum (sound.type) ? "" : isOpenHat (sound) ? "open hat" : singles[(size_t) sound.type];
        const auto& genre = library->genres[(size_t) sound.genre];
        sound.title = kind.isEmpty() ? sound.name : (genre.isKit() ? kind.substring (0, 1).toUpperCase() + kind.substring (1) : genre.name + " " + kind)
                                                        + " " + juce::String (++counts[{ sound.genre, kind }]);
        sound.searchText << " " << sound.title.toLowerCase();
    }

    return library;
}

const SampleLibrary::Sound* SampleLibrary::findPath (const juce::String& path) const
{
    const auto found = std::find_if (sounds.begin(), sounds.end(), [&] (const Sound& s) { return s.path == path; });
    return found == sounds.end() ? nullptr : &*found;
}

std::vector<int> SampleLibrary::find (int genre, int type, const juce::String& search) const
{
    const auto words = juce::StringArray::fromTokens (search.toLowerCase(), " ", "");
    std::vector<int> matches;

    for (size_t i = 0; i < sounds.size(); ++i)
    {
        const auto& sound = sounds[i];

        if ((genre < 0 || sound.genre == genre) && (type < 0 ? isDrum (sound.type) : sound.type == type)
            && std::all_of (words.begin(), words.end(), [&] (const juce::String& word) { return sound.searchText.contains (word); }))
            matches.push_back ((int) i);
    }

    // Typing a whole name puts that one first, ahead of "kick 10" and the like
    const auto exact = search.trim();
    std::stable_partition (matches.begin(), matches.end(), [&] (int i) { return sounds[(size_t) i].title.equalsIgnoreCase (exact); });

    return matches;
}

SampleLibrary::Type SampleLibrary::typeForPad (int pad)
{
    return std::array { kicks, snares, claps, hats, hats, percussion }[(size_t) pad];
}

const SampleLibrary::Sound* SampleLibrary::pickFor (int pad, int genre, juce::Random& random) const
{
    enum { kick, snare, clap, hat, openHat, perc };
    const auto type = typeForPad (pad);
    std::vector<const Sound*> ideal, acceptable;

    for (const auto& sound : sounds)
    {
        if (sound.genre != genre || sound.type != type || sound.bytes > 4 * 1024 * 1024 || containsAny (sound.searchText, { "loop", "roll" }))
            continue;

        const auto& text = sound.searchText;
        const auto isOpen = isOpenHat (sound);
        const auto suits = pad == snare   ? text.contains ("snare") && ! containsAny (sound.name.toLowerCase(), { "clap", "rim", "stick" })
                         : pad == hat     ? ! isOpen
                         : pad == openHat ? isOpen
                                          : true;
        acceptable.push_back (&sound);
        if (suits)
            ideal.push_back (&sound);
    }

    const auto& choices = ideal.empty() ? acceptable : ideal;
    return choices.empty() ? nullptr : choices[(size_t) random.nextInt ((int) choices.size())];
}

juce::File SampleLibrary::findBundledFolder()
{
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (bundledName);
}

juce::String SampleLibrary::findMoved (const juce::String& path, const juce::File& bundled)
{
    const auto marker = "\\" + juce::String (bundledName) + "\\";
    if (! path.contains (marker) || juce::File::createFileWithoutCheckingPath (path).existsAsFile())
        return path;

    // 0.3.0 called Drumkit 1 something else
    const auto here = bundled.getChildFile (path.fromLastOccurrenceOf (marker, false, false).replace ("ZPLO Drumkit\\", "Drumkit 1\\"));
    return here.existsAsFile() ? here.getFullPathName() : path;
}

juce::File SampleLibrary::findDefaultFolder()
{
    // getLinkedTarget() would return the .lnk file itself; this returns where it points
    const auto path = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("Samples.lnk").getNativeLinkedTarget();

    const auto target = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    const auto sorted = target.getChildFile ("NEWPACK"), bundled = findBundledFolder();

    if (target != juce::File() && sorted.isDirectory())
        return sorted;

    return bundled.isDirectory() ? bundled : target.isDirectory() ? target : juce::File();
}

} // namespace deadbeat
