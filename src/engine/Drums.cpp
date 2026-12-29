#include "Drums.h"

namespace deadbeat
{

namespace
{
    constexpr int attackLength = 32;   // softens the click of starting in the middle of a sound
}

PadSettings PadSettings::getRest() const
{
    PadSettings rest;
    rest.path = path;
    rest.gainDb = gainDb;
    rest.cutsItself = cutsItself;
    rest.cutGroup = cutGroup;
    return rest;
}

bool PadSettings::sameHit (const PadSettings& other) const
{
    return path == other.path && start == other.start && end == other.end && pitch == other.pitch && fadeMs == other.fadeMs && reverse == other.reverse && shape == other.shape;
}

void SamplePlayer::trigger (int pad, const SamplePtr& sample, const PadSettings& settings)
{
    if (sample == nullptr)
        return;

    for (auto& voice : voices)
        if ((settings.cutsItself && voice.pad == pad) || (settings.cutGroup > 0 && voice.group == settings.cutGroup))
            silence (voice);

    // A free voice, or else the one that has been playing longest
    auto& voice = *std::min_element (voices.begin(), voices.end(), [] (const Voice& a, const Voice& b)
    {
        return std::pair (a.remaining > 0, a.age) < std::pair (b.remaining > 0, b.age);
    });

    const auto length = sample->audio.getNumSamples();
    const auto first = settings.start * length, last = juce::jmax (first + 1.0, settings.end * length);
    const auto speed = std::exp2 (settings.pitch / 12.0) * sample->rate / sampleRate;

    voice.sample = sample;
    voice.position = settings.reverse ? last - 1.0 : first;
    voice.increment = settings.reverse ? -speed : speed;
    voice.remaining = juce::jmax (1, (int) ((last - first) / speed));
    voice.fadeLength = juce::jlimit (1, voice.remaining, (int) (juce::jmax (1.0, settings.fadeMs) * 0.001 * sampleRate));
    voice.attack = settings.start > 0.0 || settings.reverse ? 0 : attackLength;
    voice.group = settings.cutGroup;
    voice.pad = pad;
    voice.gain = juce::Decibels::decibelsToGain ((float) settings.gainDb);
    voice.level = 1.0f;
    voice.levelStep = 0.0f;
    voice.age = ++counter;
}

void SamplePlayer::silence (Voice& voice) const
{
    if (voice.remaining > 0 && voice.levelStep == 0.0f)
        voice.levelStep = (float) (-1.0 / (0.004 * sampleRate));   // 4 ms, quick but clickless
}

void SamplePlayer::silenceAll()
{
    for (auto& voice : voices)
        silence (voice);
}

void SamplePlayer::render (float* left, float* right, int numSamples)
{
    std::array<Output, numPads> outputs;
    outputs.fill ({ left, right });
    render (outputs, 0, numSamples);
}

void SamplePlayer::render (const std::array<Output, numPads>& outputs, int start, int numSamples)
{
    for (auto& voice : voices)
    {
        if (voice.remaining <= 0)
            continue;

        auto* left = outputs[(size_t) voice.pad].left + start;
        auto* right = outputs[(size_t) voice.pad].right + start;
        const auto& audio = voice.sample->audio;
        const auto length = audio.getNumSamples();
        const auto* l = audio.getReadPointer (0);
        const auto* r = audio.getReadPointer (audio.getNumChannels() - 1);

        for (int i = 0; i < numSamples && voice.remaining > 0; ++i)
        {
            auto amount = voice.gain * voice.level;

            if (voice.remaining < voice.fadeLength)
                amount *= (float) voice.remaining / (float) voice.fadeLength;

            if (voice.attack < attackLength)
                amount *= (float) ++voice.attack / (float) attackLength;

            left[i] += amount * interpolate (l, length, voice.position);
            right[i] += amount * interpolate (r, length, voice.position);

            voice.position = juce::jmax (0.0, voice.position + voice.increment);
            voice.level += voice.levelStep;
            voice.remaining = voice.level > 0.0f ? voice.remaining - 1 : 0;
        }
    }
}

} // namespace deadbeat
