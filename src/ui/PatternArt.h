#pragma once

#include "Theme.h"
#include "engine/Mixer.h"
#include "engine/Song.h"

namespace deadbeat
{

struct PatternColours { juce::Colour fill, ink, edge; };
PatternColours getColours (Pattern::Kind, bool chosen);
void fillPattern (juce::Graphics&, juce::Rectangle<float>, Pattern::Kind, bool chosen, float corner = 5.0f, float alpha = 1.0f);     // the box behind a clip

// What drawing sound files needs to know
struct ClipLook
{
    double bpm = 120.0;
    std::function<SamplePtr (const AudioFile&)> find = [] (const AudioFile&) { return SamplePtr(); };          // null while it's loading
    std::function<bool (const juce::String& path)> isMissing = [] (const juce::String&) { return false; };
};

// A small picture of what's in a pattern, repeated until it is length steps long. Clip to the area
// if it starts part way through, as the notes before that are drawn too.
void drawPattern (juce::Graphics&, juce::Rectangle<float> area, const Pattern&, int length, juce::Colour ink, int offset = 0, const ClipLook& = {});

// A text box over part of a component, for renaming things. It goes away by itself.
void askForText (juce::Component& over, juce::Rectangle<int> area, const juce::String& text, std::function<void (const juce::String&)> done);

// For the row of buttons on a form: no keyboard focus, and lit in the given colour when on.
void setUpButton (juce::Component& parent, juce::TextButton&, const juce::String& tooltip, std::function<void()> onClick);

// Text at the size buttons use, measured so buttons fit their words
int getButtonWidth (const juce::String& text);

} // namespace deadbeat
