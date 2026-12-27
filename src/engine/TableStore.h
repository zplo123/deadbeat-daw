#pragma once

#include "Wavetables.h"
#include <map>
#include <mutex>

namespace deadbeat
{

// Your own wavetables: WAV files in a folder, where each folder inside it is a pack. They're the kind Serum and Vital use, with
// up to 256 waves one after another. A table's name is its pack and file name, such as "BassTables/BassTables 01".
class TableStore
{
public:
    static TableStore& get();                                   // the one every synth looks in
    static juce::File getUsualFolder();                         // Documents\Deadbeat\Wavetables

    void setFolder (const juce::File&);
    juce::File getFolder() const;

    juce::StringArray findNames() const;                        // reads the folder each time, in the order to show them
    WavetablePtr load (const juce::String& name);               // null if it isn't there or can't be read. Not for the audio thread.

    // Copies WAV files in, and the ones inside zip files. Each zip becomes a pack.
    struct Added { juce::StringArray names; int alreadyHere = 0; juce::StringArray problems; };
    Added add (const juce::Array<juce::File>& wavsAndZips);

    static WavetablePtr read (const juce::MemoryBlock& wav, juce::String& problem);

private:
    juce::File getFile (const juce::String& name) const;        // nowhere, if the name leads out of the folder

    mutable std::mutex lock;                                    // songs are exported on another thread
    juce::File folder { getUsualFolder() };
    std::map<juce::String, std::weak_ptr<const Wavetable>> loaded;
    std::vector<WavetablePtr> recent;                           // kept a while, so going back to one is quick
};

} // namespace deadbeat
