#pragma once

#include "PatternArt.h"
#include "engine/LatencyTest.h"

namespace deadbeat
{

// How late you hear yourself, and a button that measures it for real. Sits under the audio device settings.
class LatencyView final : public juce::Component
{
public:
    struct State
    {
        enum class Test { none, listening, notHeard, deviceStopped } test = Test::none;
        Latency latency;
        double progress = 0.0;
        bool canMeasure = true;                               // not while recording
        bool canGoFaster = false;                             // there's a quicker kind of Windows audio than this one
        int dropouts = 0;                                     // times the sound broke up since the device was opened
        bool operator== (const State&) const = default;
    };

    LatencyView();

    std::function<void()> onMeasure, onForget, onFaster;                // forgetting goes back to what the driver says

    void setState (const State&);
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int idealHeight = 172;

private:
    State state;
    juce::Rectangle<int> title, number, meaning, parts, advice, bar;
    juce::TextButton measure { "Measure it" }, forget { "Forget it" }, faster { "Make it faster" };
};

} // namespace deadbeat
