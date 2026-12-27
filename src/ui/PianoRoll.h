#pragma once

#include "PatternArt.h"
#include "Sheets.h"
#include "engine/Writer.h"
#include <set>

namespace deadbeat
{

// The melody editor: keys and notes on the left, and what to do with the selected ones on the right.
class PianoRollView final : public juce::Component
{
public:
    PianoRollView();
    ~PianoRollView() override;

    std::function<void (std::function<void (Song&)>)> onEdit;
    std::function<void (std::function<void (Song&)>, bool isChords)> onWrite;     // the same, but a synth has to be able to play what's written
    std::function<void (const std::vector<int>& pitches, int volume)> onAudition;
    std::function<void (double step)> onSeek;          // within the pattern

    void setSong (const Song&, std::uint32_t pattern);
    void setPlayhead (double step, bool playing);      // within the pattern, or -1 to hide it
    bool handleKey (const juce::KeyPress&);
    void showNotes();                                  // scrolls to where the notes are

    void resized() override;

private:
    class Grid;
    class RollSheet;
    class NoteSheet;

    using Notes = std::vector<Note>;
    void refresh();
    void editNotes (std::function<void (Notes&)>);
    void changeSelected (std::function<void (Note&)>);
    void duplicateSelected();
    void deleteSelected();
    void write (Note::By);                             // chords, a bassline or a melody, in place of whatever any of them wrote here
    void moveView (int semitones);
    void setRows (int);
    int fit (int pitch) const;                         // the nearest note down that's in key, when staying in key
    int climb (int pitch, int notes) const;            // up or down by notes of the key, or by semitones when not staying in it

    Song song;
    Pattern pattern;                                   // the one being edited
    std::vector<Note> others;                          // what the other synths play at the same time
    std::set<std::uint32_t> selected;
    int snap = 2, stamp = 0, lowest = 48, rows = 24, newLength = 4;      // rows is how many notes there's room to see
    bool stayInKey = true, showOthers = true;

    juce::Random random;
    Writer::Feel feel = Writer::Feel::any;             // of the chords it writes
    std::array<Writer::Pace, 2> paces {};              // of basslines and melodies
    juce::String written;                              // the chords that were written or followed last

    std::unique_ptr<RollSheet> roll;
    std::unique_ptr<NoteSheet> form;
};

} // namespace deadbeat
