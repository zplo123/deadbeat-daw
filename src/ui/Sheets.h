#pragma once

#include "PatternArt.h"
#include "engine/Engine.h"
#include "engine/Song.h"

namespace deadbeat
{

// One form on the desk: a coloured sheet with a ruled title.
class Sheet : public juce::Component
{
public:
    Sheet (const juce::String& title, juce::Colour background);

    void setHeading (const juce::String&);
    void setNote (const juce::String& cornerText);
    void setMessage (const juce::String& bodyText);
    void paint (juce::Graphics&) override;

protected:
    juce::Rectangle<int> getContent() const;

private:
    juce::String title, note, message;
    juce::Colour background;
};

class Meter final : public juce::Component
{
public:
    void update (float peak);
    void paint (juce::Graphics&) override;

private:
    float level = -60.0f;
    int clipHold = 0;
};

} // namespace deadbeat
