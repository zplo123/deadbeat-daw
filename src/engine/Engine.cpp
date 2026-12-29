#include "Engine.h"

namespace deadbeat
{

void ScopeFeed::push (const float* samples, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        if (std::abs (samples[i]) > std::abs (extreme))
            extreme = samples[i];

        if (++counted == samplesPerPoint)
        {
            // If the UI has fallen behind, the point is dropped
            fifo.write (1).forEach ([this] (int index) { points[(size_t) index] = extreme; });
            extreme = 0.0f;
            counted = 0;
        }
    }
}

int ScopeFeed::pull (float* destination, int maxPoints)
{
    int count = 0;
    fifo.read (juce::jmin (maxPoints, fifo.getNumReady()))
        .forEach ([&] (int index) { destination[count++] = points[(size_t) index]; });
    return count;
}

void StreamFeed::push (const float* left, const float* right, int numSamples)
{
    // If the other end has stopped reading, there's no room, and that's fine
    fifo.write (juce::jmin (numSamples, fifo.getFreeSpace())).forEach ([&] (int index)
    {
        samples[0][(size_t) index] = *left++;
        samples[1][(size_t) index] = *right++;
    });
}

void StreamFeed::read (float* left, float* right, int numSamples)
{
    fifo.read (numSamples).forEach ([&] (int index)
    {
        *left++ = samples[0][(size_t) index];
        *right++ = samples[1][(size_t) index];
    });
}

void Engine::Click::start (bool accent, double rate)
{
    phase = 0.0;
    increment = juce::MathConstants<double>::twoPi * (accent ? 1760.0 : 1175.0) / rate;
    level = accent ? 0.5f : 0.3f;
    decay = (float) std::exp (-1.0 / (0.012 * rate));
}

float Engine::Click::next()
{
    if (level < 1.0e-4f)
        return 0.0f;

    const auto value = (float) std::sin (phase) * level;
    phase += increment;
    level *= decay;
    return value;
}

void Engine::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    planner.prepare (sampleRate);
    mixer.prepare (sampleRate);
    clickLineUp.allocate ((int) (0.8 * sampleRate));
    click = {};
    stream.rate = sampleRate;
    clips.prepare (sampleRate);
    for (auto& d : drums)
        d.setSampleRate (sampleRate);
    auditions.setSampleRate (sampleRate);
    for (auto& s : synths)
        s.prepare (sampleRate);
    previewSynth.prepare (sampleRate);
}

void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepare (device->getCurrentSampleRate());
    stream.blockSize = device->getCurrentBufferSizeSamples();
    ++timesOpened;
}

void Engine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                               float* const* outputs, int numOutputs, int numSamples,
                                               const juce::AudioIODeviceCallbackContext&)
{
    render (inputs, numInputs, outputs, numOutputs, numSamples);
}

void Engine::render (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples)
{
    const juce::ScopedNoDenormals noDenormals;

    for (int start = 0; start < numSamples;)
    {
        takeMessages();
        playKeys();

        // Smaller pieces while automation is moving knobs, and one that ends exactly where a count-in does
        auto count = juce::jmin (song != nullptr && ! song->moves.empty() ? 256 : maxChunk, numSamples - start);
        if (countLeft > 0)
            count = juce::jmin (count, countLeft);
        renderChunk (inputs, numInputs, outputs, numOutputs, start, count);
        start += count;
        if (countLeft > 0 && (countLeft -= count) == 0)
            transport.play();
    }
    recordingNow = recording != nullptr && countLeft == 0;
    countShown = countLeft == 0 ? 0 : (int) std::ceil (countLeft / sampleRate * transport.getTempo() / 60.0 - 1.0e-6);
    latencyShown = mixer.getLatency();
    liveShown = mixer.getLiveLatency (inputTrack);
}

void Engine::setKit (int machine, KitPtr next)
{
    keptKits.push_back (next);

    for (const auto& pad : next->pads)
        if (pad.sample != nullptr && std::find (keptSamples.begin(), keptSamples.end(), pad.sample) == keptSamples.end())
            keptSamples.push_back (pad.sample);

    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newKits[(size_t) machine], next);
}

void Engine::setSong (SongPlanPtr next)
{
    keptSongs.push_back (next);
    for (const auto& sound : next->sounds)
        if (sound != nullptr && std::find (keptSamples.begin(), keptSamples.end(), sound) == keptSamples.end())
            keptSamples.push_back (sound);

    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newSong, next);
}

void Engine::setSynth (int index, const SynthPatch& patch)
{
    SynthPlanPtr next = std::make_shared<SynthPlan> (patch);
    keptSynths.push_back (next);
    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newSynths[(size_t) index], next);
}

void Engine::press (const KeyEvent& e)
{
    const juce::SpinLock::ScopedLockType lock (keyLock);
    if (keyFifo.getFreeSpace() > 0)
        keyFifo.write (1).forEach ([&] (int index) { keyEvents[(size_t) index] = e; });
}

void Engine::holdKey (int synth, int pitch, int volume)
{
    press ({ KeyEvent::Type::allUp });
    press ({ KeyEvent::Type::down, synth, pitch, (float) volume });
}

void Engine::releaseKeys()    { press ({ KeyEvent::Type::allUp }); }

void Engine::startRecording (std::shared_ptr<Recording> next, double beat, bool countIn)
{
    keptRecordings.push_back (next);
    transport.pause();
    transport.setEndless (true);
    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newRecording, next);
    newRecordingBeat = beat;
    newCountIn = countIn;
    recordingChanged = true;
}

void Engine::stopRecording()
{
    transport.pause();
    transport.setEndless (false);
    std::shared_ptr<Recording> none;
    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newRecording, none);
    recordingChanged = true;
}

void Engine::setLatencyTest (std::shared_ptr<LatencyTest> next)
{
    if (next != nullptr)
        keptLatencyTests.push_back (next);
    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newLatencyTest, next);
    latencyTestChanged = true;
}

void Engine::setMixer (const MixerSettings& settings)    { publish (planner.make (settings)); }

void Engine::publish (MixerPlanPtr next)
{
    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newPlan, next);
}

void Engine::audition (SamplePtr sample, const PadSettings& settings)
{
    if (sample != nullptr && std::find (keptSamples.begin(), keptSamples.end(), sample) == keptSamples.end())
        keptSamples.push_back (sample);

    // Only the numbers matter to the player, and leaving the path out avoids sharing a string
    auto numbers = settings;
    numbers.path.clear();

    const juce::SpinLock::ScopedLockType lock (messageLock);
    std::swap (newAudition, sample);
    std::swap (newAuditionSettings, numbers);
    auditionChanged = true;
}

void Engine::stopAudition()    { audition (nullptr, {}); }

void Engine::auditionNotes (int synth, const std::vector<int>& pitches, int volume)
{
    const juce::SpinLock::ScopedLockType lock (messageLock);
    numNewNotes = juce::jmin (maxChord, (int) pitches.size());
    std::copy_n (pitches.begin(), numNewNotes, newNotes.begin());
    newNoteVolume = volume;
    newNoteSynth = synth;
}

void Engine::collectGarbage()
{
    if (auto next = planner.dropFinished())
        publish (std::move (next));

    planner.collectGarbage();

    // A count of one means only this list still has it, so nothing else can pick it up again
    std::erase_if (keptRecordings, [] (const auto& k) { return k.use_count() == 1; });
    std::erase_if (keptLatencyTests, [] (const auto& k) { return k.use_count() == 1; });
    std::erase_if (keptKits, [] (const KitPtr& k) { return k.use_count() == 1; });
    std::erase_if (keptSongs, [] (const SongPlanPtr& k) { return k.use_count() == 1; });
    std::erase_if (keptSynths, [] (const SynthPlanPtr& k) { return k.use_count() == 1; });
    std::erase_if (keptSamples, [] (const SamplePtr& k) { return k.use_count() == 1; });
}

void Engine::takeMessages()
{
    const juce::SpinLock::ScopedTryLockType lock (messageLock);

    if (! lock.isLocked())
        return;   // the UI is mid-swap, so pick it up next time

    for (size_t i = 0; i < kits.size(); ++i)
        if (newKits[i] != nullptr)
            kits[i] = std::move (newKits[i]);

    if (newSong != nullptr)
    {
        song = std::move (newSong);
        transport.setLength (song->bars);
        mixer.setKey (song->key);
    }

    for (size_t i = 0; i < synths.size(); ++i)
        if (newSynths[i] != nullptr)
        {
            synths[i].setPlan (newSynths[i]);
            newSynths[i] = nullptr;
        }

    if (numNewNotes > 0)
    {
        previewSynth.releaseAll();
        previewSynth.setPlan (synths[(size_t) newNoteSynth].getPlan());
        for (int i = 0; i < numNewNotes; ++i)
            previewSynth.start (newNotes[(size_t) i], newNoteVolume, 0, (int) (0.35 * sampleRate));
        numNewNotes = 0;
    }

    if (std::exchange (recordingChanged, false))
    {
        recording = std::move (newRecording);
        countLeft = 0;
        countBeats = 0.0;
        if (recording != nullptr)
        {
            transport.seek (newRecordingBeat);
            if (newCountIn)
                countLeft = juce::roundToInt (Transport::beatsPerBar * 60.0 / transport.getTempo() * sampleRate);
            else
                transport.play();
        }
    }

    if (std::exchange (latencyTestChanged, false))
    {
        latencyTest = std::move (newLatencyTest);
        if (latencyTest != nullptr)
            silenceWanted = true;                  // it starts once everything has faded out
    }

    if (newPlan != nullptr)
    {
        mixer.setPlan (newPlan);
        newPlan = nullptr;
    }

    if (auditionChanged)
    {
        auditionChanged = false;
        auditions.silenceAll();
        auditions.trigger (0, newAudition, newAuditionSettings);
        newAudition = nullptr;
    }
}

void Engine::playKeys()
{
    keyFifo.read (juce::jmin (keyFifo.getNumReady(), (int) (waiting.size() - numWaiting))).forEach ([this] (int index) { waiting[numWaiting++] = keyEvents[(size_t) index]; });

    std::array<bool, 128> fresh {};
    auto anyFresh = false;
    size_t done = 0;
    for (; done < numWaiting; ++done)
    {
        const auto& e = waiting[done];
        const auto pitch = (size_t) (e.pitch & 127);

        // A quick tap can be let go before it was even heard, and still deserves its note. The rest waits for next time.
        if ((e.type == KeyEvent::Type::up && fresh[pitch]) || (e.type == KeyEvent::Type::allUp && anyFresh))
            break;

        switch (e.type)
        {
            case KeyEvent::Type::down:
                fresh[pitch] = anyFresh = true;
                underPedal[pitch] = false;
                synths[(size_t) e.synth].start (e.pitch, juce::roundToInt (e.value), 0, 0);
                break;

            case KeyEvent::Type::up:
                underPedal[pitch] = pedalDown;
                if (! pedalDown)
                    for (auto& s : synths)
                        s.releaseKey (e.pitch);
                break;

            case KeyEvent::Type::allUp:
                underPedal = {};
                for (auto& s : synths)
                    s.releaseKeys();
                break;

            case KeyEvent::Type::pedal:
                pedalDown = e.value >= 0.5f;
                if (! pedalDown)
                    for (size_t p = 0; p < underPedal.size(); ++p)
                        if (std::exchange (underPedal[p], false))
                            for (auto& s : synths)
                                s.releaseKey ((int) p);
                break;

            case KeyEvent::Type::bend:
                for (auto& s : synths)
                    s.setBend (e.value);
                break;

            case KeyEvent::Type::wheel:
                synths[(size_t) e.synth].setWheel (e.value);
                break;
        }
    }
    std::copy (waiting.begin() + (std::ptrdiff_t) done, waiting.begin() + (std::ptrdiff_t) numWaiting, waiting.begin());
    numWaiting -= done;
}

// Puts every automated knob where its curve is now
void Engine::moveKnobs()
{
    const auto moving = song != nullptr && transport.isPlaying() && ! song->moves.empty();
    if (! moving && ! hadMoves)
        return;

    hadMoves = moving;
    mixer.clearMoves();
    for (auto& s : synths)
        s.clearMoves();
    if (! moving)
        return;

    const auto step = transport.getBeat() * 4.0;
    for (const auto& m : song->moves)
        if (const auto value = song->getValue (m, step); value >= 0.0f)
        {
            if (m.target.what == Target::What::synth)
                synths[(size_t) m.target.index].move (m.target.param, value);
            else
                mixer.move (m.target, value);
        }
}

void Engine::playStep (std::int64_t step)
{
    const auto jumped = step != lastStep + 1;

    // After a jump, notes from the old place mustn't hang on
    if (jumped)
    {
        for (auto& s : synths)
            s.releaseAll();

        const auto total = song != nullptr ? song->bars * stepsPerBar : 0;
        loopedBeats = step == 0 && lastStep + 1 == total ? loopedBeats + total / 4.0 : 0.0;
    }
    lastStep = step;
    for (auto& s : synths)
    {
        s.setBeat (loopedBeats + (double) step / 4.0);
        s.step();
    }

    if (song == nullptr)
        return;

    clips.step (*song, (int) step, jumped, transport.getTempo());

    for (const auto& part : song->parts)
    {
        const auto into = (int) step - part.start;
        if (into < 0 || into >= part.length)
            continue;

        const auto& pattern = song->patterns[part.pattern];
        const auto at = (into + part.offset) % pattern.getSteps();

        if (pattern.kind == Pattern::Kind::notes)
            for (const auto& note : pattern.notes)
                if (note.start == at)
                    synths[(size_t) part.slot].start (note.pitch, note.volume, juce::jmin (note.length, part.length - into), 0);
    }
}

// Every drum that lands on this tick
void Engine::playDrums (std::int64_t tick, int offset)
{
    if (song == nullptr)
        return;

    for (const auto& part : song->parts)
    {
        const auto& pattern = song->patterns[part.pattern];
        const auto into = (int) tick - part.start * ticksPerStep;
        const auto& kit = kits[(size_t) (pattern.kind == Pattern::Kind::drums ? part.slot : 0)];
        if (pattern.kind != Pattern::Kind::drums || into < 0 || into >= part.length * ticksPerStep || kit == nullptr)
            continue;

        const auto at = (into + part.offset * ticksPerStep) % (pattern.getSteps() * ticksPerStep);
        for (int i = 0; i < numPads; ++i)
            if (pattern.rows[(size_t) i].plays (at, part.swing))
            {
                drums[(size_t) part.slot].trigger (i, kit->pads[(size_t) i].sample, kit->pads[(size_t) i].settings);
                if (i == 0 && kit->pads[0].sample != nullptr)
                    mixer.hitKick (part.slot, offset);
            }
    }
}

void Engine::renderSong (int count)
{
    struct Event { int offset; std::int64_t tick; };
    std::array<Event, 64> events;   // steps, and the ticks between them if any drum needs those. A chunk holds a third of this at most.
    size_t numEvents = 0;
    songBeat = -1.0;

    transport.process (count, sampleRate, [&] (int offset, int length, double startBeat, double beatsPerSample)
    {
        if (songBeat < 0.0)
            songBeat = startBeat;
        forEachGridPoint (startBeat, beatsPerSample, length, 0.25, [&] (int at, std::int64_t step)
        {
            if (numEvents < events.size())
                events[numEvents++] = { offset + at, step * ticksPerStep };
        });
        if (song != nullptr && song->hasFineHits)
            forEachGridPoint (startBeat, beatsPerSample, length, 0.25 / ticksPerStep, [&] (int at, std::int64_t tick)
            {
                if (tick % ticksPerStep != 0 && numEvents < events.size())
                    events[numEvents++] = { offset + at, tick };
            });
    });

    std::sort (events.begin(), events.begin() + (std::ptrdiff_t) numEvents, [] (const Event& a, const Event& b) { return a.offset != b.offset ? a.offset < b.offset : a.tick < b.tick; });

    if (! transport.isPlaying())
    {
        for (auto& s : synths)
            s.releaseAll();
        clips.stop();
        lastStep = -1;
        loopedBeats = 0.0;
    }


    auto* clicks = privateMix.getWritePointer (0);
    const auto clicking = metronomeOn.load();

    // The count-in is one click per beat, whether or not the metronome is on
    std::array<int, 8> counts;
    size_t numCounts = 0, nextCount = 0;
    if (countLeft > 0)
    {
        const auto perSample = transport.getTempo() / 60.0 / sampleRate;
        forEachGridPoint (countBeats, perSample, count, 1.0, [&] (int at, std::int64_t beat)
        {
            if (numCounts < counts.size() && beat < Transport::beatsPerBar)
                counts[numCounts++] = beat == 0 ? -at - 1 : at;    // below zero is the first of the bar
        });
        countBeats += count * perSample;
    }

    // Render up to each step, act on it, then carry on
    for (size_t e = 0, done = 0; e <= numEvents; ++e)
    {
        const auto until = e < numEvents ? (size_t) events[e].offset : (size_t) count;
        for (int m = 0; m < maxDrums && until > done; ++m)
        {
            if (! drums[(size_t) m].isBusy())
                continue;
            std::array<SamplePlayer::Output, numPads> outputs;
            for (int i = 0; i < numPads; ++i)
            {
                auto& track = mixer.getTrack (tracks::getPad (m, i));
                outputs[(size_t) i] = { track.getWritePointer (0), track.getWritePointer (1) };
            }
            drums[(size_t) m].render (outputs, (int) done, (int) (until - done));
        }
        clips.render (mixer, (int) done, (int) (until - done));
        for (int s = 0; s < maxSynths && until > done; ++s)
        {
            if (! synths[(size_t) s].isBusy())
            {
                synths[(size_t) s].rest ((int) (until - done), transport.getTempo());
                continue;
            }
            auto& track = mixer.getTrack (tracks::firstSynth + s);
            synths[(size_t) s].render (track.getWritePointer (0) + done, track.getWritePointer (1) + done, (int) (until - done), transport.getTempo());
            mixer.setNote (tracks::firstSynth + s, synths[(size_t) s].getNote());
        }

        for (auto i = done; i < until; ++i)
        {
            if (nextCount < numCounts && (int) i == (counts[nextCount] < 0 ? -counts[nextCount] - 1 : counts[nextCount]))
                click.start (counts[nextCount++] < 0, sampleRate);
            clicks[i] += click.next();
        }

        done = until;

        if (e == numEvents)
            break;

        playDrums (events[e].tick, events[e].offset);
        if (events[e].tick % ticksPerStep != 0)
            continue;
        const auto step = events[e].tick / ticksPerStep;

        if (clicking && step % 4 == 0)
            click.start (step % (4 * Transport::beatsPerBar) == 0, sampleRate);

        playStep (step);
    }

    juce::FloatVectorOperations::copy (privateMix.getWritePointer (1), clicks, count);
    clickLineUp.setDelay (mixer.getLatency());
    clickLineUp.process (clicks, privateMix.getWritePointer (1), count);
}

// Your voice skips the master's effects, and so the limiter there. This one can't look ahead, but it makes nothing wait.
void Engine::addLive (juce::AudioBuffer<float>& mix, bool isLive, int count)
{
    if (isLive)
        for (int side = 0; side < 2; ++side)
            mix.addFrom (side, 0, mixer.getLiveResult(), side, 0, count);

    const auto back = (float) (1.0 - std::exp (-1.0 / (0.25 * sampleRate)));
    auto *left = mix.getWritePointer (0), *right = mix.getWritePointer (1);
    for (int i = 0; i < count; ++i)
    {
        const auto loudest = juce::jmax (std::abs (left[i]), std::abs (right[i]));
        room = juce::jmin (room + back * (1.0f - room), loudest > 0.98f ? 0.98f / loudest : 1.0f);
        left[i] *= room;
        right[i] *= room;
    }
    if (room > 0.9999f)
        room = 1.0f;
}

void Engine::fadeForSilence (juce::AudioBuffer<float>& mix, int count)
{
    hushing = silenceWanted.exchange (false) || hushing;
    if (! hushing && hush == 1.0f)
        return;

    const auto step = (float) (1.0 / (0.01 * sampleRate));
    for (int i = 0; i < count; ++i)
    {
        hush = juce::jlimit (0.0f, 1.0f, hush + (hushing ? -step : step));
        for (auto* buffer : { &mix, &privateMix })
            for (int side = 0; side < 2; ++side)
                buffer->getWritePointer (side)[i] *= hush;
    }

    if (hushing && hush == 0.0f)
    {
        hushing = false;
        numWaiting = 0;
        pedalDown = false;
        underPedal = {};
        for (auto& s : synths)
            s.silence();
        previewSynth.silence();
        for (auto& d : drums)
            d.silenceAll();
        auditions.silenceAll();
        mixer.silence();
    }
}

// What each side records: a mono source feeds both
std::array<const float*, 2> Engine::findInputs (const float* const* inputs, int numInputs, int start) const
{
    std::array<const float*, 2> heard {};
    const auto chosen = inputSide.load();
    for (int side = 0; side < 2; ++side)
        if (const auto channel = juce::jmin (chosen == 0 ? side : chosen - 1, numInputs - 1); channel >= 0 && inputs[channel] != nullptr)
            heard[(size_t) side] = inputs[channel] + start;
    return heard;
}

void Engine::renderChunk (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int start, int count)
{
    const auto heard = findInputs (inputs, numInputs, start);
    for (size_t side = 0; side < heard.size(); ++side)
        if (heard[side] != nullptr)
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax (heard[side], count);
            inputMeters[side].push (juce::jmax (std::abs (range.getStart()), std::abs (range.getEnd())));
        }

    if (latencyTest != nullptr && ! latencyTest->isDone() && ! hushing && ! silenceWanted)
    {
        privateMix.clear (0, count);
        if (stream.wanted)
            stream.push (privateMix.getReadPointer (0), privateMix.getReadPointer (1), count);
        latencyTest->process (heard, privateMix.getWritePointer (0), privateMix.getWritePointer (1), count);
        for (int channel = 0; channel < numOutputs; ++channel)
            if (outputs[channel] != nullptr && channel < 2)
                juce::FloatVectorOperations::copy (outputs[channel] + start, privateMix.getReadPointer (channel), count);
            else if (outputs[channel] != nullptr)
                juce::FloatVectorOperations::clear (outputs[channel] + start, count);
        return;
    }

    mixer.clear (count);
    privateMix.clear (0, count);
    moveKnobs();
    renderSong (count);
    auditions.render (privateMix.getWritePointer (0), privateMix.getWritePointer (1), count);

    previewSynth.render (privateMix.getWritePointer (0), privateMix.getWritePointer (1), count, transport.getTempo());

    const auto isLive = hearInput && heard[0] != nullptr && heard[1] != nullptr;
    if (isLive)
        for (int side = 0; side < 2; ++side)
            juce::FloatVectorOperations::copy (mixer.getLive (inputTrack).getWritePointer (side), heard[(size_t) side], count);

    if (recording != nullptr && countLeft == 0 && heard[0] != nullptr && heard[1] != nullptr)
        recording->write (heard.data(), count);

    mixer.process (count, transport.getTempo(), songBeat);
    auto& mix = mixer.getTrack (tracks::master);
    if (isLive || room < 1.0f)
        addLive (mix, isLive, count);
    fadeForSilence (mix, count);
    const auto privateGain = mixer.getMasterGain();
    auto* left = mix.getWritePointer (0);
    auto* right = mix.getWritePointer (1);

    // The stream mirror takes its copy before the private mix goes in, so viewers never hear the metronome or you browsing samples
    if (stream.wanted)
        stream.push (left, right, count);

    for (int i = 0; i < count; ++i)
    {
        left[i] = juce::jlimit (-1.0f, 1.0f, left[i] + privateGain * privateMix.getSample (0, i));
        right[i] = juce::jlimit (-1.0f, 1.0f, right[i] + privateGain * privateMix.getSample (1, i));
    }

    for (int side = 0; side < 2; ++side)
        outputMeters[(size_t) side].push (mix.getMagnitude (side, 0, count));

    scope.push (left, count);

    for (int channel = 0; channel < numOutputs; ++channel)
    {
        if (outputs[channel] == nullptr)
            continue;

        auto* destination = outputs[channel] + start;

        if (numOutputs == 1)
            for (int i = 0; i < count; ++i)
                destination[i] = 0.5f * (left[i] + right[i]);
        else if (channel < 2)
            juce::FloatVectorOperations::copy (destination, mix.getReadPointer (channel), count);
        else
            juce::FloatVectorOperations::clear (destination, count);
    }
}

} // namespace deadbeat
