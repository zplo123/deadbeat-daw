#include "Export.h"
#include "Engine.h"

namespace deadbeat
{

namespace
{
    constexpr double headroomDb = -24.0;                  // the engine stops at full volume, so a part is played this much quieter
}

ExportJob makePart (const Project& project, const std::set<std::uint32_t>& clips, int channel)
{
    using Kind = Pattern::Kind;
    ExportJob job;
    job.isPart = true;
    job.project = project;
    auto& song = job.project.song;
    auto& strips = job.project.mixer.tracks;
    job.project.mixer = {};
    strips[(size_t) tracks::master].gainDb = headroomDb;

    // A drum machine's drums keep their own strips, since those come before its channel
    const auto isDrums = channel >= tracks::firstDrums && channel < tracks::firstSynth;
    const auto isIts = [=] (int pad) { return isDrums && tracks::isPad (pad) && tracks::getMachine (pad) == channel; };
    std::set<std::uint32_t> effects;
    for (int pad = 0; pad < tracks::firstDrums; ++pad)
        if (isIts (pad))
        {
            auto& strip = strips[(size_t) pad] = project.mixer.tracks[(size_t) pad];
            strip.sendDb.fill (TrackSettings::minDb);
            strip.solo = false;
            for (const auto& e : strip.effects)
                effects.insert (e.id);
        }

    job.from = Song::maxBars * stepsPerBar;
    job.to = 0;
    std::erase_if (song.clips, [&] (const Clip& c)
    {
        const auto* p = song.find (c.pattern);
        if (p == nullptr)
            return true;
        if (p->kind == Kind::automation)
        {
            const auto& t = p->target;
            using What = Target::What;
            return t.what == What::synth ? t.index != channel - tracks::firstSynth : t.what == What::effect ? ! effects.contains (t.effect)
                 : (t.what != What::volume && t.what != What::pan) || ! isIts (t.index);
        }
        if (! clips.contains (c.id))
            return true;
        job.from = juce::jmin (job.from, c.start);
        job.to = juce::jmax (job.to, c.getEnd());
        return false;
    });
    for (auto& p : song.patterns)
        p.audio.channel = -1;
    return job;
}

juce::Result exportSong (const ExportJob& job, const juce::File& file, const std::function<bool (double)>& onProgress, double* secondsHeard)
{
    // The real file appears only once it's complete
    const juce::TemporaryFile temporary (file);
    std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream();
    const auto cantWrite = juce::Result::fail ("Couldn't write to " + file.getFullPathName() + ". It may be open in another program.");
    if (stream == nullptr)
        return cantWrite;
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (job.sampleRate).withNumChannels (2).withBitsPerSample (job.isPart ? 32 : 24));
    if (writer == nullptr)
        return cantWrite;

    const auto engine = std::make_unique<Engine>();
    engine->metronomeOn = false;
    engine->transport.setTempo (job.project.bpm);
    engine->transport.setEndless (true);
    for (int i = 0; i < maxDrums; ++i)
        if (job.kits[(size_t) i] != nullptr)
            engine->setKit (i, job.kits[(size_t) i]);
    engine->setSong (job.plan);
    engine->setMixer (job.project.getPlayedMixer());
    for (size_t i = 0; i < job.project.synths.size(); ++i)
        engine->setSynth ((int) i, job.project.synths[i]);
    engine->prepare (job.sampleRate);

    constexpr int block = 512;
    juce::AudioBuffer<float> out (2, block);

    // Silence first, so the mixer knows how far behind its effects run, and every fader and knob has glided to where it belongs
    for (auto ready = (int) (0.3 * job.sampleRate); ready > 0; ready -= block)
        engine->render (nullptr, 0, out.getArrayOfWritePointers(), 2, block);
    auto late = engine->getLatency();
    engine->transport.seek (job.from / 4.0);
    engine->transport.play();

    const auto song = (juce::int64) std::ceil (((job.to >= 0 ? job.to : job.plan->bars * stepsPerBar) - job.from) * 15.0 / job.project.bpm * job.sampleRate);
    const auto longestTail = (juce::int64) (30.0 * job.sampleRate), enoughSilence = (juce::int64) (0.6 * job.sampleRate);
    juce::int64 quiet = 0, heard = 0;
    const auto delay = late;

    for (juce::int64 done = 0; done < song + longestTail && quiet < enoughSilence;)
    {
        if (done == song)
            engine->transport.pause();

        const auto count = (int) juce::jmin ((juce::int64) block, done < song ? song - done : (juce::int64) block);
        engine->render (nullptr, 0, out.getArrayOfWritePointers(), 2, count);
        if (job.isPart)
            out.applyGain (0, count, juce::Decibels::decibelsToGain ((float) -headroomDb));
        done += count;
        if (done > song)
            quiet = out.getMagnitude (0, count) < 1.0e-4f ? quiet + count : 0;

        if (done <= song || quiet == 0)
            heard = juce::jmax ((juce::int64) 0, done - delay);

        const auto skip = juce::jmin (late, count);
        late -= skip;
        const float* from[] { out.getReadPointer (0, skip), out.getReadPointer (1, skip) };
        if (count > skip && ! writer->writeFromFloatArrays (from, 2, count - skip))
            return juce::Result::fail ("The disk is full, or " + file.getFileName() + " can't be written to.");

        if (done % (block * 16) == 0 || done == song)
            if (! onProgress (juce::jmin (1.0, (double) done / (double) song)))
                return juce::Result::fail ({});
    }

    writer = nullptr;
    if (secondsHeard != nullptr)
        *secondsHeard = (double) juce::jmax (song, heard) / job.sampleRate;
    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok() : cantWrite;
}

} // namespace deadbeat
