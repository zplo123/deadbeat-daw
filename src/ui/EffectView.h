#pragma once

#include "Theme.h"
#include "engine/EffectPicture.h"

namespace deadbeat
{

// A picture of what the chosen effect does, which follows its knobs. A filter and a tilt can be dragged by it too.
class EffectView final : public juce::Component, private juce::AsyncUpdater
{
public:
    EffectView();
    ~EffectView() override;

    std::function<void (int param, float value)> onChange;

    void show (const EffectSettings&, double bpm, int songKey);
    bool isReady() const                        { return ! measuring && ! waiting; }      // the picture is of the latest settings

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    struct Wanted
    {
        EffectType type = EffectType::eq;
        EffectValues values {};
        double bpm = 0.0;
        int key = 0;
        bool operator== (const Wanted&) const = default;
    };
    struct Result { juce::CriticalSection lock; EffectPicture picture; Wanted of; };

    void start();
    void handleAsyncUpdate() override;
    void paintPanel (juce::Graphics&, juce::Rectangle<float>, const EffectPicture::Panel&) const;
    void paintShaper (juce::Graphics&, juce::Rectangle<float>) const;
    bool canDrag() const                        { return now.type == EffectType::filter || now.type == EffectType::tilt; }

    Wanted now;
    ShaperRack rack;
    EffectType shown = EffectType::eq;                    // what the picture is of
    EffectPicture picture;
    bool measuring = false, waiting = false;
    std::atomic<bool> stop { false };
    Result result;
    EffectValues atStart {};
    juce::ThreadPool worker { juce::ThreadPoolOptions().withNumberOfThreads (1).withDesiredThreadPriority (juce::Thread::Priority::low) };
};

} // namespace deadbeat
