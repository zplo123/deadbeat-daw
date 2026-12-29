#pragma once

#include "PatternArt.h"
#include "engine/Engine.h"
#include "engine/Song.h"

namespace deadbeat
{

// One form on the desk: an outlined sheet with a title.
class Sheet : public juce::Component
{
public:
    explicit Sheet (const juce::String& title);

    void setHeading (const juce::String&);
    void setNote (const juce::String& cornerText);
    void setMessage (const juce::String& bodyText);
    void paint (juce::Graphics&) override;

protected:
    juce::Rectangle<int> getContent() const;

private:
    juce::String title, note, message;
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
