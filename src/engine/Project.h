#pragma once

#include "Mixer.h"
#include "Song.h"
#include "SynthPatch.h"

namespace deadbeat
{

// What a .deadbeat file holds. Audio device choices live in the app settings instead,
// so a project opens on any computer.
struct Project
{
    static constexpr int formatVersion = 14;
    static constexpr double minBpm = 20.0, maxBpm = 300.0;

    double bpm = 84.0;
    bool metronome = false;
    using Pads = std::array<PadSettings, numPads>;
    std::array<Pads, maxDrums> kits = defaultKits();      // one for each drum machine there can be
    MixerSettings mixer = MixerSettings::starter();
    Song song = Song::starter();
    std::vector<SynthPatch> synths = starterSynths();     // by slot. There can be ones no track uses.

    // For a new song: a drum machine and one synth. A plain Project has the three synths that older ones started with.
    static Project fresh();

    // A track with its own sound, or null if there's no room for another. A synth starts with this patch, and drums and synths with an empty clip to write in.
    Track* addTrack (Pattern::Kind, const juce::String& name = {}, const SynthPatch& = SynthPatch::factory ("Blank"), int start = 0, int length = 4 * stepsPerBar);
    // Another one just under it with the same sound, effects and levels, which can then be changed on its own. With clips it also gets everything
    // that plays on it, and the automation that moves its knobs, as far as there's room. Null if there's no room for another track.
    const Track* duplicateTrack (std::uint32_t track, bool withClips);
    void removeTrack (std::uint32_t track);               // along with its sound, its place on the mixer and any automation of them

    // A place on the mixer that every track can send some of its sound to, with an effect on it. Gives its channel, or -1 if there are no more.
    int addSend (std::optional<EffectType>);
    void removeSend (int channel);

    juce::String getTrackName (int channel) const;        // on the mixer
    MixerSettings getPlayedMixer() const;                 // with each synth's own effects ahead of its track's
    juce::String getSynthName (int synth) const    { return getTrackName (tracks::firstSynth + synth); }

    void removeAutomation (const std::function<bool (const Target&)>& isGone);

    static const std::array<const char*, numPads> padNames;
    static Pads defaultPads();
    static std::array<Pads, maxDrums> defaultKits();
    static std::vector<SynthPatch> starterSynths();   // a bass, chords and a lead, as in Song::starter()

    bool operator== (const Project&) const = default;

    juce::String toJson() const;

    // On failure, project is left as it was.
    static juce::Result fromJson (const juce::String& text, Project& project);

    juce::Result save (const juce::File& file) const;
    static juce::Result load (const juce::File& file, Project& project);
};

} // namespace deadbeat
