#include "AudioClips.h"

namespace deadbeat
{

void AudioClips::step (const SongPlan& plan, int step, bool jumped, double bpm)
{
    for (auto& v : voices)
        v.wanted = false;

    for (const auto& part : plan.parts)
    {
        const auto into = step - part.start;
        const auto& pattern = plan.patterns[part.pattern];
        const auto& sound = plan.sounds[part.pattern];
        if (pattern.kind != Pattern::Kind::audio || sound == nullptr || into < 0 || into >= part.length)
            continue;

        const auto& audio = pattern.audio;
        const auto anchor = part.start - part.offset;
        const auto gain = juce::Decibels::decibelsToGain ((float) audio.gainDb);
        const auto track = audio.channel >= 0 ? audio.channel : tracks::firstAudio + part.slot;

        // Its place in the file, which may have been stretched already
        const auto placeAt = [&] (double steps) { return (audio.toSeconds (steps, bpm) + audio.skip) / sound->speed * sound->rate; };
        const auto from = part.trimStart > 0.0 ? placeAt (part.offset + part.trimStart) : -1.0;
        const auto to = part.trimEnd > 0.0 ? placeAt (part.offset + part.length - part.trimEnd) : 1.0e18;

        const auto fadesAt = [&] (Voice& v)
        {
            v.begins = placeAt (part.offset + part.trimStart);
            v.ends = juce::jmin ((double) sound->audio.getNumSamples(), placeAt (part.offset + part.length - part.trimEnd));
            v.fadeIn = audio.fadeIn * sound->rate;
            v.fadeOut = audio.fadeOut * sound->rate;
        };

        const auto going = std::find_if (voices.begin(), voices.end(), [&] (const Voice& v)
        {
            return v.sound == sound && v.clip == part.clip && v.anchor == anchor && ! v.leaving;
        });
        if (going != voices.end() && ! jumped)
        {
            going->wanted = true;
            going->wantedGain = gain;
            going->track = track;
            going->side = audio.side;
            going->from = from;
            going->to = to;
            fadesAt (*going);
            continue;
        }

        const auto position = placeAt (into + part.offset);
        if (position >= sound->audio.getNumSamples())
            continue;

        const auto free = std::find_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.sound == nullptr; });
        if (free == voices.end())
            continue;

        // Starting on a whole sample keeps the sound untouched when no resampling is needed
        *free = {};
        free->sound = sound;
        free->clip = part.clip;
        free->anchor = anchor;
        free->track = track;
        free->side = audio.side;
        free->position = std::round (position);
        free->increment = sound->rate / rate;
        free->from = from;
        free->to = to;
        free->level = position < 1.0 && from < 0.0 ? 1.0f : 0.0f;
        free->gain = free->wantedGain = gain;
        free->wanted = true;
        fadesAt (*free);
    }

    for (auto& v : voices)
        v.leaving = v.leaving || ! v.wanted;
}

void AudioClips::stop()
{
    for (auto& v : voices)
        v.leaving = true;
}

void AudioClips::render (Mixer& mixer, int start, int numSamples)
{
    const auto fade = (float) (1.0 / (0.004 * rate));

    for (auto& v : voices)
    {
        if (v.sound == nullptr)
            continue;

        auto& track = mixer.getTrack (v.track);
        auto *left = track.getWritePointer (0) + start, *right = track.getWritePointer (1) + start;
        const auto& audio = v.sound->audio;
        const auto length = audio.getNumSamples(), last = audio.getNumChannels() - 1;
        const auto *l = audio.getReadPointer (v.side == 2 ? last : 0), *r = audio.getReadPointer (v.side == 1 ? 0 : last);
        const auto whole = v.increment == 1.0;

        for (int i = 0; i < numSamples; ++i)
        {
            // A sound that has run out stays, silent, until its clip is over
            if (v.position < length)
            {
                v.gain += 0.002f * (v.wantedGain - v.gain);
                auto amount = v.gain * v.level;
                if (v.fadeIn > 0.0)
                    amount *= (float) juce::jlimit (0.0, 1.0, (v.position - v.begins) / v.fadeIn);
                if (v.fadeOut > 0.0)
                    amount *= (float) juce::jlimit (0.0, 1.0, (v.ends - v.position) / v.fadeOut);
                const auto at = (int) v.position;
                left[i] += amount * (whole ? l[at] : interpolate (l, length, v.position));
                right[i] += amount * (whole ? r[at] : interpolate (r, length, v.position));
                v.position += v.increment;
            }

            v.level = juce::jlimit (0.0f, 1.0f, v.level + (v.leaving || v.position < v.from || v.position >= v.to ? -fade : fade));
            if (v.leaving && v.level == 0.0f)
            {
                v.sound = nullptr;      // the plan or the engine still holds it, so nothing is freed here
                break;
            }
        }
    }
}

} // namespace deadbeat
