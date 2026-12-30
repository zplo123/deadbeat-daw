#include "Doer.h"
#include <map>

namespace deadbeat::assistant
{

// The answers are written by hand, so they can only be about things that are really there
const HelpAnswer& HelpAnswer::get (Topic topic)
{
    using T = Topic;
    static const std::map<T, HelpAnswer> all {
        { T::sidechain,    { "Turn up Sidechain to kick on its mixer track", Act::showMixer, "sidechain" } },
        { T::record,       { "Press Record, or R. An audio track records your mic, and a synth records your keys", Act::none, "Record" } },
        { T::monitor,      { "Open an audio track and turn on Hear myself. Wear headphones", Act::none, "Hear myself" } },
        { T::latency,      { "Click the Audio box, then Make it faster. A smaller buffer means less delay too", Act::showAudio, "Measure it" } },
        { T::addTrack,     { "Press + Add. To remove one, use the ... beside its name", Act::none, "+ Add" } },
        { T::addEffect,    { "Pick a track in the mixer, then + Add effect", Act::showMixer, "Add mixer effect" } },
        { T::order,        { "Drag an effect up or down in the mixer. The top one comes first", Act::showMixer, "" } },
        { T::sends,        { "Press + Send in the mixer. Every track then gets a knob for it", Act::showMixer, "+ Send" } },
        { T::automation,   { "Right-click a knob and pick Automate, then draw its curve on the playlist", Act::none, "" } },
        { T::exportSong,   { "File, then Export to WAV, or Ctrl+E", Act::none, "File" } },
        { T::saveChain,    { "Pick the track in the mixer, then Save. Presets brings it back", Act::showMixer, "Save" } },
        { T::savePatch,    { "Press Save as new at the top of the synth", Act::showSound, "Save as new" } },
        { T::duplicate,    { "Use the ... beside the track's name, then Duplicate", Act::showPlaylist, "..." } },
        { T::rename,       { "Right-click the track's name, then Rename", Act::showPlaylist, "" } },
        { T::loop,         { "Drag the end of a clip. The buttons above the playlist choose between looping and extending", Act::showPlaylist, "Drag ends to" } },
        { T::copyClip,     { "Shift+drag a clip, or Ctrl+C and Ctrl+V. You can also click a pattern in the list, then a track", Act::showPlaylist, "" } },
        { T::resizeClip,   { "Drag either end of the clip", Act::showPlaylist, "" } },
        { T::stretch,      { "Right-click an audio clip and turn on Drag to stretch, then drag its end", Act::showPlaylist, "" } },
        { T::tempoLock,    { "Click the audio clip, then Lock to tempo", Act::showPlaylist, "Lock to tempo" } },
        { T::pitchClip,    { "Double-click the audio clip and turn Pitch", Act::showPlaylist, "" } },
        { T::denoise,      { "Click the audio clip, then Remove noise. The knob beside it is how much", Act::showPlaylist, "Remove noise" } },
        { T::consolidate,  { "Highlight the clips, then Consolidate. For a whole track, use the ... beside its name", Act::showPlaylist, "Consolidate" } },
        { T::split,        { "Highlight the clip, put the playhead where you want the cut, then Split", Act::showPlaylist, "Split" } },
        { T::drumSounds,   { "Click a drum to choose its sound. Kit changes them all", Act::showNotes, "Kit" } },
        { T::sampler,      { "Click a drum to open its sounds, then Edit", Act::showNotes, "" } },
        { T::swing,        { "Turn the Swing knob above the drums", Act::showNotes, "Swing" } },
        { T::triplets,     { "Click the grid button at the end of a drum's row", Act::showNotes, "" } },
        { T::rolls,        { "Right-click a step for a roll of 2, 3 or 4 hits", Act::showNotes, "" } },
        { T::patterns,     { "Press Patterns, or the arrows beside it", Act::showNotes, "Drum patterns" } },
        { T::randomize,    { "Press Randomize above the drums. Ctrl+Z brings the last beat back", Act::showNotes, "Randomize" } },
        { T::longerBeat,   { "Click the number of bars at the top of the editor", Act::showNotes, "Pattern length" } },
        { T::generators,   { "Use Chords, Bassline and Melody in the piano roll. Press again for another, or right-click for a mood", Act::showNotes, "Chords" } },
        { T::key,          { "Click the Key box. Your notes move with it", Act::none, "Project key" } },
        { T::tempo,        { "Drag the Tempo box, or double-click to type", Act::none, "Tempo" } },
        { T::transpose,    { "Select notes in the piano roll, then press Up or Down. Hold Ctrl for an octave", Act::showNotes, "" } },
        { T::matrix,       { "Drag an LFO, envelope or macro onto any knob. The Matrix lists them all", Act::showSound, "" } },
        { T::lfo,          { "Draw its shape, then drag the LFO's name onto a knob", Act::showSound, "LFO shape" } },
        { T::wavetables,   { "Open the synth and click the name of the waves on an oscillator", Act::showSound, "" } },
        { T::graintables,  { "Set an oscillator's warp to Graintable, then turn Motion and Shift", Act::showSound, "" } },
        { T::synthEffects, { "Press Effects at the top of the synth. Every effect on switches them all", Act::showSound, "Effects" } },
        { T::combs,        { "Pick a comb as the synth's filter, or add Comb Filter in the mixer. Both follow your notes", Act::showSound, "" } },
        { T::presets,      { "Click the patch's name at the top of the synth, or the arrows beside it", Act::showSound, "Next patch" } },
        { T::dynamicEq,    { "Add Dynamic EQ to a track and open its window. Drag the dots over your sound", Act::showMixer, "Add mixer effect" } },
        { T::linearPhase,  { "Turn on Linear phase in the Dynamic EQ. It adds delay, so leave it off while you record", Act::showMixer, "Linear phase" } },
        { T::loudness,     { "Put Loudness Meter on the master and play the whole song", Act::showMixer, "Add mixer effect" } },
        { T::balance,      { "Put Tonal Balance on the master and play the loudest part. Stay inside the shaded area", Act::showMixer, "Add mixer effect" } },
        { T::targets,      { "Open Tonal Balance, click the target's name, then From songs", Act::showMixer, "Tonal target" } },
        { T::autoTune,     { "Add Auto-tune to the vocal. It follows your song's key", Act::showMixer, "Add mixer effect" } },
        { T::vocoder,      { "Add Vocoder to the vocal", Act::showMixer, "Add mixer effect" } },
        { T::altarBoy,     { "Add Voice Shifter to the vocal and turn Pitch or Formant. Link moves both", Act::showMixer, "Add mixer effect" } },
        { T::shaper,       { "Add Shaper Cox to a track, then pick a preset or draw a curve", Act::showMixer, "Add mixer effect" } },
        { T::stream,       { "Click Stream at the top right and choose where it goes", Act::none, "Stream mirror" } },
        { T::midi,         { "Plug it in and pick a synth. A to L on your computer keyboard works too", Act::showSound, "" } },
        { T::looks,        { "Open Settings", Act::showSettings, "" } },
        { T::undo,         { "Ctrl+Z, and Ctrl+Y to bring it back", Act::none, "Undo" } },
        { T::shortcuts,    { "Space plays, R records, F5 playlist, F6 editor, F9 mixer, Ctrl+Z undo, Ctrl+B duplicate, Ctrl+E export", Act::none, "" } },
        { T::midSide,      { "In the Dynamic EQ, set Works on to the middle or the sides", Act::showMixer, "Works on" } },
        { T::riddim,       { "Pick a sound from Riddim in the synth's presets. Write short notes around F1, at 140 to 145 bpm", Act::showSound, "Next patch" } },
        { T::channel,      { "Double-click the audio clip and pick its Mixer channel", Act::showPlaylist, "" } },
        { T::metronome,    { "Click the metronome at the top", Act::none, "Metronome" } } };
    static const HelpAnswer none { "I don't know that one", Act::none, "" };
    const auto at = all.find (topic);
    return at != all.end() ? at->second : none;
}

} // namespace deadbeat::assistant
