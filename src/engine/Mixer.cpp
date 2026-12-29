#include "Mixer.h"

namespace deadbeat
{

int tracks::getChannel (const Track& t)
{
    switch (t.kind)
    {
        case Pattern::Kind::drums:       return firstDrums + t.slot;
        case Pattern::Kind::notes:       return firstSynth + t.slot;
        case Pattern::Kind::audio:       return firstAudio + t.slot;
        case Pattern::Kind::automation:  break;
    }
    return -1;
}

juce::String tracks::getKey (int track)
{
    if (isPad (track))
    {
        constexpr std::array<const char*, numPads> pads { "kick", "snare", "clap", "hat", "openHat", "perc" };
        const auto machine = track / numPads;
        return pads[(size_t) (track % numPads)] + (machine == 0 ? juce::String() : juce::String (machine + 1));
    }
    if (track < firstSynth)    return "drums" + juce::String (track - firstDrums + 1);
    if (track < firstAudio)    return "synth" + juce::String (track - firstSynth + 1);
    if (track < firstSend)     return "audio" + juce::String (track - firstAudio + 1);
    return track == master ? "master" : track == firstSend ? "sendA" : "sendB";
}

int tracks::fromKey (const juce::String& key)
{
    for (int t = 0; t < count; ++t)
        if (getKey (t) == key)
            return t;
    return -1;
}

namespace
{
    // The same curve as the faders on screen, with -12 dB half way up
    const double faderBend = std::log (0.5) / std::log ((-12.0 - TrackSettings::minDb) / (TrackSettings::maxDb - TrackSettings::minDb));
}

double TrackSettings::toDb (float position)       { return minDb + (maxDb - minDb) * std::pow (juce::jlimit (0.0, 1.0, (double) position), 1.0 / faderBend); }
float TrackSettings::toPosition (double db)       { return (float) std::pow (juce::jlimit (0.0, 1.0, (db - minDb) / (maxDb - minDb)), faderBend); }

MixerPlan::Levels MixerPlan::Track::getLevels (double newGain, double newPan, const std::array<double, tracks::numSends>& newSends) const
{
    const auto level = [] (double db) { return juce::Decibels::decibelsToGain ((float) db, (float) TrackSettings::minDb); };
    const auto gain = heard ? level (newGain) : 0.0f;
    const auto turned = juce::jlimit (-1.0, 1.0, newPan) * juce::MathConstants<double>::halfPi;
    Levels to;
    to.left = turned > 0.0 ? gain * (float) std::cos (turned) : gain;
    to.right = turned < 0.0 ? gain * (float) std::cos (turned) : gain;
    to.volume = level (newGain);
    for (size_t s = 0; s < to.sends.size(); ++s)
        to.sends[s] = reaches[s] ? level (newSends[s]) * level (newGain) : 0.0f;
    return to;
}

MixerSettings MixerSettings::starter()
{
    MixerSettings s;
    s.tracks[tracks::master].effects.push_back (EffectSettings (EffectType::limiter));
    return s;
}

//==============================================================================
void MixerPlanner::prepare (double sampleRate)
{
    rate = sampleRate;

    if (! kept.empty())
        for (const auto& track : kept.back()->tracks)
            for (const auto& slot : track.slots)
                slot.effect->prepare (rate);
    if (! kept.empty())
        for (const auto& slots : kept.back()->live)
            for (const auto& slot : slots)
                slot.effect->prepare (rate);
}

MixerPlanPtr MixerPlanner::make (const MixerSettings& newSettings)
{
    settings = newSettings;
    const auto previous = kept.empty() ? nullptr : kept.back();
    auto plan = std::make_shared<MixerPlan>();
    auto anySolo = false, sourceSolo = false;
    std::array<bool, maxDrums> drumSolo {};               // one drum of a machine, which leaves out the rest of it
    for (int t = 0; t < tracks::master; ++t)
        if (settings.tracks[(size_t) t].solo)
        {
            (tracks::isSource (t) ? sourceSolo : anySolo) = true;
            if (tracks::isPad (t))
                drumSolo[(size_t) (t / numPads)] = true;
        }
    anySolo = anySolo || sourceSolo;

    const auto find = [&] (std::uint32_t id) -> const MixerPlan::Slot*
    {
        const MixerPlan::Slot* fading = nullptr;               // only if there isn't one that's staying
        if (previous != nullptr)
            for (const auto& track : previous->tracks)
                for (const auto& slot : track.slots)
                    if (slot.id == id)
                    {
                        if (! slot.leaving)
                            return &slot;
                        fading = &slot;
                    }
        return fading;
    };

    for (int t = 0; t < tracks::count; ++t)
    {
        const auto& from = settings.tracks[(size_t) t];
        auto& to = plan->tracks[(size_t) t];

        // A drum also does what its machine is told to
        const auto isDrum = tracks::isPad (t), isMachine = ! isDrum && t < tracks::firstSynth;
        const auto& machine = settings.tracks[(size_t) (isDrum ? tracks::getMachine (t) : t)];
        const auto muted = from.mute || machine.mute;
        const auto soloed = from.solo || (isDrum && machine.solo && ! drumSolo[(size_t) (t / numPads)])
                                      || (isMachine && drumSolo[(size_t) (t - tracks::firstDrums)]);

        // Soloing a track still lets you hear its sends. Soloing a send plays only what reaches it.
        to.muted = muted;
        to.duck = tracks::canDuck (t) ? (float) from.duck : 0.0f;
        to.heard = ! muted && (! anySolo || t == tracks::master || soloed || (tracks::isSend (t) && sourceSolo));

        if (tracks::isSource (t))
            for (size_t s = 0; s < to.sends.size(); ++s)
            {
                const auto sendSolo = settings.tracks[(size_t) tracks::firstSend + s].solo;
                to.reaches[s] = ! muted && (! anySolo || soloed || sendSolo);
            }
        to.gainDb = from.gainDb;
        to.pan = from.pan;
        to.sendDb = from.sendDb;
        static_cast<MixerPlan::Levels&> (to) = to.getLevels (from.gainDb, from.pan, from.sendDb);

        for (const auto& e : from.effects)
        {
            const auto* old = find (e.id);
            const auto reuse = old != nullptr && old->effect->type == e.type && old->effect->fits (e.values);
            to.slots.push_back ({ reuse ? old->effect : Effect::create (e, rate), e.values, e.on, e.id, false, e.rack });
            to.slots.back().effect->makeRoom (e.rack.get());
        }
    }

    for (size_t a = 0; a < plan->live.size(); ++a)
        for (const auto& e : settings.tracks[(size_t) tracks::firstAudio + a].effects)
        {
            std::shared_ptr<Effect> effect;
            if (previous != nullptr)
                for (const auto& slot : previous->live[a])
                    if (slot.id == e.id && slot.effect->type == e.type && slot.effect->fits (e.values))
                        effect = slot.effect;
            plan->live[a].push_back ({ effect != nullptr ? effect : Effect::create (e, rate, true), e.values, e.on, e.id, false, e.rack });
            plan->live[a].back().effect->makeRoom (e.rack.get());
        }

    // Removed effects stay just long enough to fade out, in the place they were
    if (previous != nullptr)
        for (size_t t = 0; t < plan->tracks.size(); ++t)
        {
            const auto& old = previous->tracks[t].slots;
            for (size_t i = 0; i < old.size(); ++i)
            {
                const auto isKept = std::any_of (plan->tracks.begin(), plan->tracks.end(), [&] (const MixerPlan::Track& track)
                {
                    return std::any_of (track.slots.begin(), track.slots.end(), [&] (const MixerPlan::Slot& s) { return s.effect == old[i].effect; });
                });

                if (isKept || old[i].effect->isIdle())
                    continue;

                auto slot = old[i];
                slot.on = false;
                slot.leaving = true;
                auto& slots = plan->tracks[t].slots;
                slots.insert (slots.begin() + (std::ptrdiff_t) juce::jmin (i, slots.size()), slot);
            }
        }

    kept.push_back (plan);
    return plan;
}

MixerPlanPtr MixerPlanner::dropFinished()
{
    if (! kept.empty())
        for (const auto& track : kept.back()->tracks)
            for (const auto& slot : track.slots)
                if (slot.leaving && slot.effect->isIdle())
                    return make (MixerSettings (settings));

    return nullptr;
}

void MixerPlanner::collectGarbage()
{
    // The newest stays, because the next plan takes its effects from it
    if (kept.size() > 1)
        kept.erase (std::remove_if (kept.begin(), kept.end() - 1, [] (const MixerPlanPtr& p) { return p.use_count() == 1; }), kept.end() - 1);
}

float MixerPlanner::takeReduction (std::uint32_t id)
{
    if (! kept.empty())
        for (const auto& track : kept.back()->tracks)
            for (const auto& slot : track.slots)
                if (slot.id == id)
                    return slot.effect->reduction.take();

    return 0.0f;
}

std::shared_ptr<Effect> MixerPlanner::find (std::uint32_t id) const
{
    if (! kept.empty())
        for (const auto& track : kept.back()->tracks)
            for (const auto& slot : track.slots)
                if (slot.id == id && ! slot.leaving)
                    return slot.effect;
    return nullptr;
}

std::shared_ptr<const ShaperScope> MixerPlanner::getScope (std::uint32_t id) const
{
    const auto effect = find (id);
    return { effect, effect != nullptr ? effect->getScope() : nullptr };
}

std::shared_ptr<const LoudnessScope> MixerPlanner::getLoudness (std::uint32_t id) const
{
    const auto effect = find (id);
    return { effect, effect != nullptr ? effect->getLoudness() : nullptr };
}

std::shared_ptr<const SoundScope> MixerPlanner::getSound (std::uint32_t id) const
{
    const auto effect = find (id);
    return { effect, effect != nullptr ? effect->getSound() : nullptr };
}

//==============================================================================
void Mixer::prepare (double sampleRate)
{
    rate = sampleRate;
    quietFor.fill (1 << 30);
    clean.fill (false);
    const auto longest = (int) (2.2 * sampleRate);      // a full track of linear phase EQs is 1.1, and a synth can have 0.9 of its own

    for (size_t t = 0; t < channels.size(); ++t)
    {
        buffers[t].setSize (2, maxChunk);
        buffers[t].clear();
        auto& channel = channels[t];
        channel.lineUp.allocate (longest);

        const auto start = [&] (juce::SmoothedValue<float>& value, float target)
        {
            value.reset (sampleRate, 0.02);
            value.setCurrentAndTargetValue (target);
        };
        start (channel.left, plan != nullptr ? plan->tracks[t].left : 1.0f);
        start (channel.right, plan != nullptr ? plan->tracks[t].right : 1.0f);
        start (channel.volume, plan != nullptr ? plan->tracks[t].volume : 1.0f);
        for (size_t s = 0; s < channel.sends.size(); ++s)
            start (channel.sends[s], plan != nullptr ? plan->tracks[t].sends[s] : 0.0f);
        start (channel.duck, plan != nullptr ? plan->tracks[t].duck : 0.0f);
    }
    numKicks = numNewKicks = 0;
    dipAge = -1;
    dipNow = 0.0f;

    dryLineUp.allocate (longest);
    live.setSize (2, maxChunk);
    live.clear();
    liveTrack = -1;
    const auto& mic = channels[(size_t) tracks::firstAudio];
    liveLeft.reset (sampleRate, 0.02);
    liveRight.reset (sampleRate, 0.02);
    liveLeft.setCurrentAndTargetValue (mic.left.getTargetValue());
    liveRight.setCurrentAndTargetValue (mic.right.getTargetValue());
    updateLatency();
}

void Mixer::setPlan (const MixerPlanPtr& next)
{
    plan = next;

    for (int t = 0; t < tracks::count; ++t)
    {
        channels[(size_t) t].duck.setTargetValue (plan->tracks[(size_t) t].duck);
        if (! moves[(size_t) t].on)
            setLevels (t, plan->tracks[(size_t) t]);
    }

    updateLatency();
}

void Mixer::setLevels (int track, const MixerPlan::Levels& to)
{
    auto& channel = channels[(size_t) track];
    channel.left.setTargetValue (to.left);
    channel.right.setTargetValue (to.right);
    channel.volume.setTargetValue (to.volume);
    for (size_t s = 0; s < channel.sends.size(); ++s)
        channel.sends[s].setTargetValue (to.sends[s]);
}

void Mixer::clearMoves()
{
    numEffectMoves = 0;
    for (auto& m : moves)
    {
        const auto was = m.on;
        m = {};
        m.wasOn = was;
    }
}

void Mixer::move (const Target& target, float position)
{
    if (target.what == Target::What::effect)
    {
        if (numEffectMoves < effectMoves.size())
            effectMoves[numEffectMoves++] = { target.effect, target.param, position };
        return;
    }

    auto& m = moves[(size_t) target.index];
    switch (target.what)
    {
        case Target::What::volume:  m.volume = position; break;
        case Target::What::pan:     m.pan = position; break;
        case Target::What::sendA:   m.sends[0] = position; break;
        case Target::What::sendB:   m.sends[1] = position; break;
        default:                    return;
    }
    m.on = true;
}

void Mixer::applyMoves()
{
    for (int t = 0; t < tracks::count; ++t)
    {
        const auto& m = moves[(size_t) t];
        const auto& track = plan->tracks[(size_t) t];
        if (! m.on)
        {
            if (m.wasOn)
                setLevels (t, track);
            continue;
        }

        auto sends = track.sendDb;
        for (size_t s = 0; s < sends.size(); ++s)
            if (m.sends[s] >= 0.0f)
                sends[s] = TrackSettings::toDb (m.sends[s]);
        setLevels (t, track.getLevels (m.volume >= 0.0f ? TrackSettings::toDb (m.volume) : track.gainDb, m.pan >= 0.0f ? m.pan * 2.0 - 1.0 : track.pan, sends));
    }
}

void Mixer::updateLatency()
{
    if (plan == nullptr)
        return;

    std::array<int, tracks::count> own {};
    for (size_t t = 0; t < own.size(); ++t)
        for (const auto& slot : plan->tracks[t].slots)
            own[t] += slot.effect->getLatency();

    // The drums of a machine wait for the slowest of them, and it takes that long to reach the machine's own effects
    for (int m = 0; m < maxDrums; ++m)
    {
        const auto first = own.begin() + tracks::getPad (m, 0);
        const auto slowest = *std::max_element (first, first + numPads);
        for (int pad = 0; pad < numPads; ++pad)
            channels[(size_t) tracks::getPad (m, pad)].lineUp.setDelay (slowest - own[(size_t) tracks::getPad (m, pad)]);
        own[(size_t) (tracks::firstDrums + m)] += slowest;
    }

    const auto slowestSource = *std::max_element (own.begin() + tracks::firstDrums, own.begin() + tracks::firstSend);
    const auto slowestSend = *std::max_element (own.begin() + tracks::firstSend, own.begin() + tracks::master);

    for (int t = tracks::firstDrums; t < tracks::master; ++t)
        channels[(size_t) t].lineUp.setDelay ((tracks::isSource (t) ? slowestSource : slowestSend) - own[(size_t) t]);

    kickDelay = slowestSource;        // when a kick has made it through its effects, and so has everything else
    dryLineUp.setDelay (slowestSend);
    totalLatency = slowestSource + slowestSend + own[tracks::master];

    // Your voice doesn't wait for effects that are off, since they aren't run for it at all
    for (size_t a = 0; a < liveLatency.size(); ++a)
    {
        liveLatency[a] = 0;
        for (const auto& slot : plan->live[a])
            liveLatency[a] += slot.on ? slot.effect->getLatency() : 0;
    }
}

void Mixer::clear (int numSamples)
{
    for (size_t t = 0; t < buffers.size(); ++t)
    {
        if (! std::exchange (clean[t], true))
            buffers[t].clear();
        if (quietFor[t] <= rate)
            quietFor[t] += numSamples;
    }
}

void Mixer::silence()
{
    if (plan != nullptr)
        for (auto& track : plan->tracks)
            for (auto& slot : track.slots)
                slot.effect->reset();
    if (plan != nullptr)
        for (auto& slots : plan->live)
            for (auto& slot : slots)
                slot.effect->reset();
    for (auto& channel : channels)
        channel.lineUp.forget();
    dryLineUp.forget();
    numKicks = numNewKicks = 0;
    dipAge = -1;
    dipNow = 0.0f;
}

void Mixer::hitKick (int machine, int offset)
{
    if (plan != nullptr && plan->tracks[(size_t) tracks::getPad (machine, 0)].muted)
        return;
    if (numKicks < kicks.size())
        kicks[numKicks++] = offset + kickDelay;
    if (numNewKicks < newKicks.size())
        newKicks[numNewKicks++] = offset;
}

// Down in 3 ms, which is quick but clickless, then easing back over half a beat
void Mixer::makeDip (int numSamples, double bpm)
{
    dipping = dipAge >= 0 || numKicks > 0;
    if (! dipping)
        return;

    const auto down = (int) (0.003 * rate), up = (int) (juce::jlimit (0.12, 0.4, 30.0 / juce::jmax (1.0, bpm)) * rate);
    size_t next = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        for (; next < numKicks && kicks[next] <= i; ++next)
        {
            dipAge = 0;
            dipFrom = dipNow;
        }
        if (dipAge >= 0)
        {
            const auto back = (float) (dipAge - down) / (float) up;
            dipNow = dipAge < down ? dipFrom + (1.0f - dipFrom) * (float) (dipAge + 1) / (float) down : 1.0f - back * back * (3.0f - 2.0f * back);
            if (++dipAge > down + up)
            {
                dipAge = -1;
                dipNow = 0.0f;
            }
        }
        dip[(size_t) i] = dipNow;
    }
    std::copy (kicks.begin() + (std::ptrdiff_t) next, kicks.begin() + (std::ptrdiff_t) numKicks, kicks.begin());
    numKicks -= next;
    for (size_t k = 0; k < numKicks; ++k)
        kicks[k] -= numSamples;
}

void Mixer::runSlots (const std::vector<MixerPlan::Slot>& slots, juce::AudioBuffer<float>& buffer, int numSamples, double bpm, double beat, bool skipOff, int late)
{
    // The sound reaching each effect is a little behind the song, by whatever the ones before it took
    for (const auto& slot : slots)
    {
        if (skipOff && ! slot.on && slot.effect->isIdle())
            continue;
        const auto isMoved = std::any_of (effectMoves.begin(), effectMoves.begin() + (std::ptrdiff_t) numEffectMoves, [&] (const EffectMove& m) { return m.effect == slot.id; });
        auto values = slot.values;
        if (isMoved)
        {
            const auto& params = EffectInfo::get (slot.effect->type).params;
            for (size_t i = 0; i < numEffectMoves; ++i)
                if (const auto& m = effectMoves[i]; m.effect == slot.id && m.param < (int) params.size())
                    values[(size_t) m.param] = params[(size_t) m.param].toValue (m.position);
        }
        slot.effect->songKey = songKey;
        slot.effect->playedNote = noteNow;
        slot.effect->shaper = slot.rack.settings.get();
        for (size_t k = 0; k < numNewKicks; ++k)
            slot.effect->hitKick (newKicks[k] + late);
        slot.effect->process (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples, values, slot.on, bpm,
                              beat < 0.0 ? beat : juce::jmax (0.0, beat - late * bpm / 60.0 / rate));
        late += slot.effect->getLatency();
    }
}

// The volume, the sends and a kick's dip are the track's own. Only the waiting is left out.
void Mixer::runLive (int numSamples, double bpm, double beat)
{
    const auto t = (size_t) liveTrack;
    noteNow = -1.0f;
    runSlots (plan->live[t - (size_t) tracks::firstAudio], live, numSamples, bpm, beat, true, 0);

    const auto& channel = channels[t];
    liveLeft.setTargetValue (channel.left.getTargetValue());
    liveRight.setTargetValue (channel.right.getTargetValue());
    const auto duck = dipping ? channel.duck.getTargetValue() : 0.0f;
    auto *left = live.getWritePointer (0), *right = live.getWritePointer (1);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto dipped = 1.0f - duck * (dipping ? dip[(size_t) i] : 0.0f);
        left[i] *= dipped;
        right[i] *= dipped;
    }

    for (size_t s = 0; s < channel.sends.size(); ++s)
        if (const auto amount = channel.sends[s].getTargetValue(); amount > 0.0f)
            for (int side = 0; side < 2; ++side)
                buffers[(size_t) tracks::firstSend + s].addFrom (side, 0, live, side, 0, numSamples, amount);

    liveLeft.applyGain (left, numSamples);
    liveRight.applyGain (right, numSamples);
    meters[t].push (live.getMagnitude (0, numSamples));
}

void Mixer::runEffects (int track, int numSamples, double bpm, double beat)
{
    auto& buffer = buffers[(size_t) track];
    noteNow = played[(size_t) track];
    if (plan != nullptr)
        runSlots (plan->tracks[(size_t) track].slots, buffer, numSamples, bpm, beat, false, tracks::isSource (track) ? 0 : kickDelay);

    channels[(size_t) track].lineUp.process (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
}

void Mixer::process (int numSamples, double bpm, double beat)
{
    auto& master = buffers[tracks::master];
    for (int t = tracks::firstSend; t < tracks::count; ++t)
    {
        quietFor[(size_t) t] = 0;
        clean[(size_t) t] = false;
    }
    if (plan != nullptr)
        applyMoves();
    makeDip (numSamples, bpm);

    const auto fade = [&] (int track)
    {
        auto& buffer = buffers[(size_t) track];
        channels[(size_t) track].left.applyGain (buffer.getWritePointer (0), numSamples);
        channels[(size_t) track].right.applyGain (buffer.getWritePointer (1), numSamples);
        meters[(size_t) track].push (buffer.getMagnitude (0, numSamples));
    };

    const auto addTo = [&] (juce::AudioBuffer<float>& to, int track)
    {
        for (int side = 0; side < 2; ++side)
            to.addFrom (side, 0, buffers[(size_t) track], side, 0, numSamples);
    };

    for (int t = 0; t < tracks::firstSend; ++t)
    {
        // Nothing there, and long enough that nothing is still on its way through either
        if (quietFor[(size_t) t] > rate && (plan == nullptr || plan->tracks[(size_t) t].slots.empty()))
        {
            meters[(size_t) t].push (0.0f);
            continue;
        }

        clean[(size_t) t] = false;      // a tail left here must never be heard as new sound next time
        runEffects (t, numSamples, bpm, beat);

        // Before the sends, so its reverb dips too
        if (auto& duck = channels[(size_t) t].duck; ! dipping)
            duck.skip (numSamples);
        else if (duck.isSmoothing() || duck.getTargetValue() > 0.0f)
            for (int i = 0; i < numSamples; ++i)
            {
                const auto gain = 1.0f - duck.getNextValue() * dip[(size_t) i];
                buffers[(size_t) t].getWritePointer (0)[i] *= gain;
                buffers[(size_t) t].getWritePointer (1)[i] *= gain;
            }

        // Sends follow the track's volume, but not its pan
        for (int s = 0; s < tracks::numSends; ++s)
        {
            auto& amount = channels[(size_t) t].sends[(size_t) s];
            if (! amount.isSmoothing() && amount.getTargetValue() == 0.0f)
                continue;

            const auto *left = buffers[(size_t) t].getReadPointer (0), *right = buffers[(size_t) t].getReadPointer (1);
            auto& send = buffers[(size_t) (tracks::firstSend + s)];
            auto *toLeft = send.getWritePointer (0), *toRight = send.getWritePointer (1);
            auto machine = tracks::isPad (t) ? channels[(size_t) tracks::getMachine (t)].volume : juce::SmoothedValue<float> (1.0f);   // a copy
            for (int i = 0; i < numSamples; ++i)
            {
                const auto gain = amount.getNextValue() * machine.getNextValue();
                toLeft[i] += gain * left[i];
                toRight[i] += gain * right[i];
            }
        }

        fade (t);
        addTo (tracks::isPad (t) ? getTrack (tracks::getMachine (t)) : master, t);
    }
    for (int m = tracks::firstDrums; m < tracks::firstSynth; ++m)
        channels[(size_t) m].volume.skip (numSamples);

    if (liveTrack >= 0 && plan != nullptr)
        runLive (numSamples, bpm, beat);

    dryLineUp.process (master.getWritePointer (0), master.getWritePointer (1), numSamples);

    for (int t = tracks::firstSend; t < tracks::master; ++t)
    {
        runEffects (t, numSamples, bpm, beat);
        fade (t);
        addTo (master, t);
    }

    runEffects (tracks::master, numSamples, bpm, beat);
    fade (tracks::master);
    masterGain = juce::jmax (channels[tracks::master].left.getCurrentValue(), channels[tracks::master].right.getCurrentValue());

    if (liveTrack >= 0)
        live.applyGain (0, numSamples, masterGain);
    liveTrack = -1;
    numNewKicks = 0;
}

} // namespace deadbeat
