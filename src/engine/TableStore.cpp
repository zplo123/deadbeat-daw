#include "TableStore.h"
#include "Grains.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace deadbeat
{

namespace
{
    constexpr juce::int64 mostBytes = 64 * 1024 * 1024;

    // How long each cycle is, which Serum and others note in a "clm " part of the file. Zero if this one doesn't say.
    int findCycleLength (const juce::MemoryBlock& wav)
    {
        const auto* bytes = static_cast<const char*> (wav.getData());
        const auto size = wav.getSize();
        for (size_t at = 12; at + 8 <= size;)
        {
            const auto length = (size_t) juce::ByteOrder::littleEndianInt (bytes + at + 4);
            if (std::memcmp (bytes + at, "clm ", 4) == 0 && at + 16 <= size)
            {
                const juce::String text (bytes + at + 8, juce::jmin (length, size - at - 8, (size_t) 32));
                return text.startsWith ("<!>") ? text.substring (3).getIntValue() : 0;
            }
            if (length > size)
                break;
            at += 8 + length + (length & 1);
        }
        return 0;
    }

    // Any other length of cycle, stretched to ours
    std::vector<float> stretch (const std::vector<float>& from, int length)
    {
        const auto count = from.size() / (size_t) length;
        std::vector<float> to (count * Wavetable::size);
        for (size_t c = 0; c < count; ++c)
            for (int i = 0; i < Wavetable::size; ++i)
            {
                const auto at = (double) i * length / Wavetable::size;
                const auto first = (int) at;
                const auto a = from[c * (size_t) length + (size_t) first], b = from[c * (size_t) length + (size_t) ((first + 1) % length)];
                to[c * Wavetable::size + (size_t) i] = a + (b - a) * (float) (at - first);
            }
        return to;
    }
}

TableStore& TableStore::get()
{
    static TableStore store;
    return store;
}

juce::File TableStore::getUsualFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Deadbeat").getChildFile ("Wavetables");
}

void TableStore::setFolder (const juce::File& f)
{
    const std::scoped_lock hold (lock);
    folder = f;
    loaded.clear();
    recent.clear();
}

juce::File TableStore::getFolder() const
{
    const std::scoped_lock hold (lock);
    return folder;
}

juce::File TableStore::getFile (const juce::String& name) const
{
    if (name.isEmpty() || juce::File::isAbsolutePath (name))
        return {};
    const auto file = folder.getChildFile (name + ".wav");
    return file.isAChildOf (folder) ? file : juce::File();
}

juce::StringArray TableStore::findNames() const
{
    const auto from = getFolder();
    juce::StringArray names;
    for (const auto& file : from.findChildFiles (juce::File::findFiles, true, "*.wav"))
        names.add (file.getRelativePathFrom (from).replaceCharacter ('\\', '/').dropLastCharacters (4));
    names.sortNatural();
    return names;
}

WavetablePtr TableStore::load (const juce::String& name)
{
    const std::scoped_lock hold (lock);
    if (const auto found = loaded.find (name); found != loaded.end())
        if (auto table = found->second.lock())
            return table;

    const auto file = getFile (name);
    juce::MemoryBlock bytes;
    juce::String problem;
    if (file == juce::File() || ! file.existsAsFile() || file.getSize() > mostBytes || ! file.loadFileAsData (bytes))
        return nullptr;
    auto table = read (bytes, problem);
    if (table == nullptr)
        return nullptr;

    loaded[name] = table;
    recent.push_back (table);
    if (recent.size() > 6)
        recent.erase (recent.begin());
    return table;
}

WavetablePtr TableStore::read (const juce::MemoryBlock& wav, juce::String& problem)
{
    juce::WavAudioFormat format;
    const std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::MemoryInputStream (wav, false), true));
    if (reader == nullptr || reader->lengthInSamples < 16 || reader->numChannels < 1)
    {
        problem = "isn't a WAV file Deadbeat can read";
        return nullptr;
    }

    // Without a note of the cycle length, 2048 is what nearly everything uses. A short file is a single cycle.
    const auto total = reader->lengthInSamples;
    auto length = findCycleLength (wav);
    if (length < 16 || length > 65536 || total < length)
        length = total % Wavetable::size == 0 ? Wavetable::size : total <= 8192 ? (int) total : 0;
    if (length == 0 || total / length > 4096)
    {
        // An ordinary sound, which can be cut into grains
        const auto wanted = (int) juce::jmin (total, (juce::int64) (30.0 * reader->sampleRate));
        juce::AudioBuffer<float> sound ((int) reader->numChannels, wanted);
        if (! reader->read (&sound, 0, wanted, 0, true, true))
        {
            problem = "couldn't be read";
            return nullptr;
        }
        for (int c = 1; c < sound.getNumChannels(); ++c)
            sound.addFrom (0, 0, sound, c, 0, wanted);
        auto grains = makeGrains (sound.getReadPointer (0), wanted, reader->sampleRate);
        if (grains == nullptr)
            problem = "is too short or too quiet";
        return grains;
    }

    const auto count = (int) (total / length);
    juce::AudioBuffer<float> audio ((int) reader->numChannels, count * length);
    if (! reader->read (&audio, 0, audio.getNumSamples(), 0, true, true))
    {
        problem = "couldn't be read";
        return nullptr;
    }

    // Too many waves are thinned out evenly
    const auto kept = juce::jmin (count, Wavetable::maxFrames);
    std::vector<float> cycles;
    for (int i = 0; i < kept; ++i)
    {
        const auto* first = audio.getReadPointer (0) + (kept == count ? i : (int) ((juce::int64) i * (count - 1) / (kept - 1))) * length;
        cycles.insert (cycles.end(), first, first + length);
    }
    return std::make_shared<Wavetable> (length == Wavetable::size ? cycles : stretch (cycles, length), false);
}

TableStore::Added TableStore::add (const juce::Array<juce::File>& files)
{
    Added added;
    const auto root = getFolder();
    const auto keep = [&] (const juce::MemoryBlock& bytes, const juce::String& pack, const juce::String& fileName)
    {
        juce::String problem;
        const auto stem = juce::File::createLegalFileName (fileName.upToLastOccurrenceOf (".", false, false)).trim();
        const auto to = root.getChildFile (pack).getChildFile (stem + ".wav");
        if (stem.isEmpty() || read (bytes, problem) == nullptr)
            return added.problems.add (fileName + " " + (problem.isEmpty() ? "has no name" : problem));
        const auto name = pack + "/" + stem;
        if (juce::MemoryBlock there; to.existsAsFile() && to.loadFileAsData (there) && there == bytes)
        {
            ++added.alreadyHere;
            return;
        }
        if (to.exists())
            return added.problems.add (fileName + " has the same name as a different table in " + pack);
        if (to.getParentDirectory().createDirectory().failed() || ! to.replaceWithData (bytes.getData(), bytes.getSize()))
            return added.problems.add ("Couldn't write " + to.getFullPathName());
        added.names.add (name);
    };

    for (const auto& file : files)
    {
        if (! file.hasFileExtension ("zip"))
        {
            juce::MemoryBlock bytes;
            if (file.getSize() > mostBytes || ! file.loadFileAsData (bytes))
                added.problems.add (file.getFileName() + " couldn't be opened");
            else
                keep (bytes, "My tables", file.getFileName());
            continue;
        }

        juce::ZipFile zip (file);
        const auto pack = juce::File::createLegalFileName (file.getFileNameWithoutExtension()).trim();
        auto any = false;
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            // Only ever the last part of the path, so nothing in a zip can land outside its pack
            const auto* entry = zip.getEntry (i);
            const auto name = entry->filename.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
            if (! name.endsWithIgnoreCase (".wav") || name.startsWith (".") || entry->filename.contains ("__MACOSX"))
                continue;
            any = true;
            const std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (i));
            juce::MemoryBlock bytes;
            if (stream == nullptr || entry->uncompressedSize > mostBytes || stream->readIntoMemoryBlock (bytes, (juce::pointer_sized_int) mostBytes) == 0)
                added.problems.add (name + " couldn't be unpacked");
            else
                keep (bytes, pack.isEmpty() ? "My tables" : pack, name);
        }
        if (! any)
            added.problems.add (file.getFileName() + " has no WAV files in it");
    }
    added.names.sortNatural();
    return added;
}

} // namespace deadbeat
