#pragma once

#include "engine/TableStore.h"

#include "engine/Engine.h"
#include "engine/Project.h"
#include <juce_dsp/juce_dsp.h>
#include <iostream>

namespace deadbeat
{

// What to play on each preset to try it: a low note for basses, a chord for most, and one note where only one sounds
inline std::vector<int> getNotes (const juce::String& patch)
{
    for (const auto& g : SynthPatch::groups())
        for (const auto& p : g.patches)
            if (p.name == patch)
            {
                if (juce::StringArray { "808s and subs", "Basses", "House basses", "Bass house", "Future house and bounce", "Acid", "Growls and wobbles", "Riddim" }.contains (g.name))
                    return { 33 };
                if (p.mono || g.name.startsWith ("Risers"))
                    return { 60 };
            }
    return { 60, 63, 67 };
}

// Whether a knob belongs to something that's switched on
inline bool canHear (const SynthPatch& p, int knob)
{
    using namespace param;
    if (knob < sub)                    return p.on[(size_t) (knob / perOsc)];
    if (knob < noise)                  return p.on[SynthPatch::sub];
    if (knob < filters)                return p.on[SynthPatch::noise];
    if (knob >= envs)                  return true;
    const auto f = (knob - filters) / perFilter;
    if (! p.on[(size_t) (SynthPatch::filter1 + f)])
        return false;
    auto fed = f == 0 && p.on[SynthPatch::noise];
    for (size_t i = 0; i < (size_t) numOscs; ++i)
        fed = fed || (p.on[i] && (p.route[i] == Route::both || p.route[i] == f));
    return fed;
}

struct SynthRig
{
    Synth synth;
    double rate, bpm = 120.0;
    std::vector<float> left, right;

    explicit SynthRig (const SynthPatch& p, double sampleRate = 48000.0) : rate (sampleRate)
    {
        set (p);
        synth.prepare (rate);
    }

    void set (const SynthPatch& p)    { plan = std::make_shared<SynthPlan> (p); synth.setPlan (plan); }

    // Replaces what was heard before
    void run (double seconds, int blockSize = 480)
    {
        const juce::ScopedNoDenormals noDenormals;
        left.assign ((size_t) (seconds * rate), 0.0f);
        right = left;
        for (int done = 0; done < (int) left.size(); done += blockSize)
            synth.render (left.data() + done, right.data() + done, juce::jmin (blockSize, (int) left.size() - done), bpm);
    }

    float peak() const
    {
        float p = 0.0f;
        for (size_t i = 0; i < left.size(); ++i)
            p = std::isfinite (left[i]) && std::isfinite (right[i]) ? juce::jmax (p, std::abs (left[i]), std::abs (right[i])) : 1.0e9f;
        return p;
    }

    double loudness (double from = 0.0, double to = 1.0) const    // in dB, over part of what was heard
    {
        double sum = 0.0;
        const auto a = (size_t) (from * (double) left.size()), b = (size_t) (to * (double) left.size());
        for (size_t i = a; i < b; ++i)
            sum += juce::square ((double) left[i]) + juce::square ((double) right[i]);
        return 10.0 * std::log10 (sum / (2.0 * (double) (b - a)) + 1.0e-20);
    }

    // The power at each of 16384 frequencies, averaged along the left side
    std::vector<double> spectrum() const
    {
        constexpr int order = 15, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<double> power (size / 2);
        std::vector<float> work;
        for (size_t start = 0; start + size <= left.size(); start += size / 2)
        {
            work.assign (size * 2, 0.0f);
            for (size_t i = 0; i < size; ++i)
            {
                const auto t = juce::MathConstants<double>::twoPi * (double) i / size;
                work[i] = left[start + i] * (float) (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t));
            }
            fft.performFrequencyOnlyForwardTransform (work.data());
            for (size_t i = 0; i < power.size(); ++i)
                power[i] += juce::square ((double) work[i]);
        }
        return power;
    }

    double binHz() const    { return rate / 32768.0; }

    // How often it swings up through zero, which is the pitch for a simple wave
    double swingHz() const
    {
        int count = 0;
        double first = -1.0, last = 0.0;
        for (size_t i = left.size() / 2; i + 1 < left.size(); ++i)
            if (left[i] < 0.0f && left[i + 1] >= 0.0f)
            {
                last = (double) i + left[i] / (left[i] - left[i + 1]);
                if (first < 0.0)
                    first = last;
                else
                    ++count;
            }
        return count > 0 ? count * rate / (last - first) : 0.0;
    }



    SynthPlanPtr plan;
};

inline void playEffects (SynthRig& rig, const SynthPatch& p, int note)
{
    std::vector<float> l, r;
    Engine engine;
    engine.prepare (rig.rate);
    engine.metronomeOn = false;
    engine.transport.setTempo (rig.bpm);
    Project project;
    project.synths[0] = p;
    engine.setMixer (project.getPlayedMixer());
    engine.setSynth (0, p);
    engine.holdKey (0, note, 80);
    float a[480], b[480];
    float* outs[] { a, b };
    for (size_t i = 0; i < rig.left.size(); i += 480)
    {
        engine.render (nullptr, 0, outs, 2, 480);
        l.insert (l.end(), a, a + 480);
        r.insert (r.end(), b, b + 480);
    }
    rig.left = l;
    rig.right = r;
}

// The loudest 0.3 seconds, in dB
inline double getLoudest (const SynthRig& rig)
{
    double most = -200.0;
    const auto parts = (int) ((double) rig.left.size() / rig.rate / 0.1);
    for (int i = 0; i + 3 <= parts; ++i)
        most = juce::jmax (most, rig.loudness ((double) i / parts, (double) (i + 3) / parts));
    return most;
}

struct SynthTests final : juce::UnitTest
{
    SynthTests() : UnitTest ("Synth") {}

    static double noteHz (double pitch)    { return 440.0 * std::exp2 ((pitch - 69.0) / 12.0); }

    static SynthPatch still()              // holds steady, for measuring
    {
        SynthPatch p;
        p.values[param::env (0, param::sustain)] = 1.0f;
        p.on[SynthPatch::filter1] = false;
        return p;
    }

    void near (double a, double b, double within, const juce::String& what)
    {
        expect (std::abs (a - b) <= within, what + ": " + juce::String (a, 3) + ", expected " + juce::String (b, 3));
    }

    void runTest() override
    {
        using namespace param;
        auto random = getRandom();

        beginTest ("Wavetables are steady, within full scale, and lose overtones level by level");
        {
            const auto& w = Wavetables::get();
            for (int t = 0; t < Wavetables::numTables; ++t)
                for (int f = 0; f < Wavetables::numFrames; ++f)
                {
                    const auto* wave = w.frame (t, f, 0);
                    double sum = 0.0, power = 0.0;
                    for (int i = 0; i < Wavetables::size; ++i)
                    {
                        expect (std::abs (wave[i]) <= 1.0001f);
                        sum += wave[i];
                        power += juce::square ((double) wave[i]);
                    }
                    expect (std::abs (sum / Wavetables::size) < 1.0e-3);
                    expect (power / Wavetables::size > 0.005, "quiet frame " + juce::String (t) + ":" + juce::String (f) + " " + juce::String (power / Wavetables::size, 5));
                    expectEquals (wave[Wavetables::size], wave[0]);
                }
            for (int i = 0; i < Wavetables::size; i += 7)
                near (w.frame (Wavetables::due, 0, 3)[i], std::sqrt (0.5) * std::sin (juce::MathConstants<double>::twoPi * (i + 0.5) / Wavetables::size), 1.0e-3, "sine");
        }

        beginTest ("Your own wavetables: read, played, saved by name, and safe when missing or wrong");
        {
            const auto folder = juce::File::createTempFile ({});
            auto& store = TableStore::get();
            const auto usual = store.getFolder();
            store.setFolder (folder.getChildFile ("tables"));

            // As Serum writes them: 32-bit float, with the cycle length noted. Frame n has only overtone n + 1.
            const auto make = [] (int frames, int cycle, bool noted, float loud)
            {
                juce::MemoryOutputStream out;
                const auto bytes = frames * cycle * 4;
                const juce::String clm = "<!>" + juce::String (cycle) + " 40000000 wavetable (www.xferrecords.com)";
                const auto clmSize = (clm.length() + 1) & ~1;
                out << "RIFF"; out.writeInt (4 + 24 + (noted ? 8 + clmSize : 0) + 8 + bytes); out << "WAVEfmt "; out.writeInt (16);
                out.writeShort (3); out.writeShort (1); out.writeInt (44100); out.writeInt (44100 * 4); out.writeShort (4); out.writeShort (32);
                if (noted) { out << "clm "; out.writeInt (clmSize); out << clm; if (clm.length() & 1) out.writeByte (0); }
                out << "data"; out.writeInt (bytes);
                for (int f = 0; f < frames; ++f)
                    for (int i = 0; i < cycle; ++i)
                        out.writeFloat (loud * (f == 0 ? 1.0f : 0.5f) * (float) std::sin (juce::MathConstants<double>::twoPi * (f + 1) * i / cycle));
                return out.getMemoryBlock();
            };
            const auto wrote = [&] (const char* fileName, const juce::MemoryBlock& b) { const auto f = folder.getChildFile (fileName); f.create(); f.replaceWithData (b.getData(), b.getSize()); return f; };

            juce::String problem;
            for (const auto cycle : { 2048, 1024, 256 })
            {
                const auto table = TableStore::read (make (5, cycle, true, 0.25f), problem);
                expect (table != nullptr && table->getNumFrames() == 5, problem);
                for (int f = 0; f < 5 && table != nullptr; ++f)
                    for (int i = 0; i < Wavetable::size; i += 13)
                        near (table->frame (f, 0)[i], (f == 0 ? 0.7071 : 0.3536) * std::sin (juce::MathConstants<double>::twoPi * (f + 1) * i / Wavetable::size), cycle == 2048 ? 1.0e-3 : 0.01, "keeps its shape, and how loud each frame is beside the rest");
            }
            expectEquals (TableStore::read (make (256, 2048, true, 1.0f), problem)->getNumFrames(), 256);
            expectEquals (TableStore::read (make (400, 256, true, 1.0f), problem)->getNumFrames(), 256);
            expectEquals (TableStore::read (make (3, 2048, false, 1.0f), problem)->getNumFrames(), 3);
            expectEquals (TableStore::read (make (1, 600, false, 1.0f), problem)->getNumFrames(), 2);
            expect (TableStore::read (make (1, 50001, false, 1.0f), problem) != nullptr);      // an ordinary sound, cut into grains
            expect (TableStore::read (juce::MemoryBlock ("not a sound at all", 18), problem) == nullptr);
            for (int i = 0; i < 60; ++i)                                    // cut short or scrambled
            {
                auto bytes = make (3, 256, true, 1.0f);
                bytes.setSize ((size_t) random.nextInt ({ 1, (int) bytes.getSize() }));
                for (int n = 0; n < 4; ++n)
                    bytes[random.nextInt ((int) bytes.getSize())] = (char) random.nextInt (256);
                if (const auto table = TableStore::read (bytes, problem))
                    for (int x = 0; x < Wavetable::size; ++x)
                        expect (std::isfinite (table->frame (0, 0)[x]) && std::abs (table->frame (0, 0)[x]) <= 1.01f);
            }

            // Zips become packs, and nothing in one can land anywhere else
            juce::ZipFile::Builder builder;
            const auto one = wrote ("one.wav", make (4, 2048, true, 1.0f)), two = wrote ("two.wav", make (9, 2048, true, 1.0f)), bad = wrote ("bad.wav", juce::MemoryBlock ("nope", 4));
            builder.addFile (one, 5, "Pack/Growl 2.wav");
            builder.addFile (two, 5, "Pack/Growl 10.wav");
            builder.addFile (two, 5, "../../escape.wav");
            builder.addFile (bad, 5, "Pack/bad.wav");
            builder.addFile (one, 5, "__MACOSX/Pack/._Growl 2.wav");
            builder.addFile (one, 5, "Pack/read me.txt");
            const auto zip = folder.getChildFile ("Dirty Bass.zip");
            {
                juce::FileOutputStream out (zip);
                expect (builder.writeToStream (out, nullptr));
            }
            auto added = store.add ({ zip, one });
            expectEquals (store.findNames().joinIntoString (", "), juce::String ("Dirty Bass/escape, Dirty Bass/Growl 2, Dirty Bass/Growl 10, My tables/one"));
            expect (added.names.size() == 4 && added.problems.size() == 1 && added.problems[0].contains ("bad.wav") && ! folder.getParentDirectory().getChildFile ("escape.wav").exists());
            added = store.add ({ zip });
            expect (added.names.isEmpty() && added.alreadyHere == 3);
            expect (store.load ("../one") == nullptr && store.load (one.getFullPathName().dropLastCharacters (4)) == nullptr && store.load ("Dirty Bass/nothing") == nullptr);
            expect (store.load ("Dirty Bass/Growl 10")->getNumFrames() == 9 && store.load ("Dirty Bass/Growl 10") == store.load ("Dirty Bass/Growl 10"));

            // Played by a patch, which remembers it by name
            SynthPatch p;
            p.ownTable[0] = "Dirty Bass/Growl 10";
            p.values[osc (0, pos)] = 1.0f;
            expect (SynthPatch::fromVar (juce::JSON::parse (juce::JSON::toString (p.toVar()))) == p);
            const SynthPlan plan (p);
            expect (plan.table[0]->getNumFrames() == 9 && plan.table[1] == Wavetables::get()[Wavetables::due]);
            const auto play = [&] (const SynthPatch& patch)
            {
                Synth synth;
                synth.prepare (48000.0);
                synth.setPlan (std::make_shared<SynthPlan> (patch));
                synth.start (57, 100, 0, 48000);
                std::vector<float> left (24000), right (24000);
                for (size_t at = 0; at < left.size(); at += 480)
                    synth.render (left.data() + at, right.data() + at, 480, 120.0);
                return left;
            };
            const auto crossings = [] (const std::vector<float>& a) { int n = 0; for (size_t i = 12001; i < a.size(); ++i) n += a[i - 1] < 0.0f && a[i] >= 0.0f; return n; };
            near (crossings (play (p)), 220.0 * 9 / 4, 3.0, "the last frame's ninth overtone");      // a quarter of a second
            p.values[osc (0, pos)] = 0.0f;
            near (crossings (play (p)), 220.0 / 4, 2.0, "the first frame");

            // Without its file it still plays, and still remembers what it wanted
            p.ownTable[0] = "Gone/missing";
            p.table[0] = Wave::fold;
            expect (SynthPlan (p).table[0] == Wavetables::get()[Wavetables::fold] && SynthPatch::fromVar (p.toVar()).ownTable[0] == "Gone/missing");
            expect (crossings (play (p)) > 0);

            store.setFolder (usual);
            folder.deleteRecursively();
        }

        beginTest ("Notes are in tune at any sample rate, and with unison, sub, sliding and vibrato");
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
            for (const auto pitch : { 28, 60, 91 })
            {
                SynthRig rig (still(), rate);
                rig.synth.start (pitch, 100, 0, 0);
                rig.run (1.0, 441);
                near (rig.swingHz() / noteHz (pitch), 1.0, 2.0e-4, "pitch " + juce::String (pitch));
            }
        {
            auto p = still();
            p.on = { false, false, true, false, false, false };
            p.values[sub] = 12.0f / 48.0f;                             // an octave down
            SynthRig rig (p);
            rig.synth.start (60, 100, 0, 0);
            rig.run (1.0);
            near (rig.swingHz() / noteHz (48), 1.0, 2.0e-4, "sub");

            p = still();
            p.values[osc (0, unison)] = 6.0f / 15.0f;
            SynthRig wide (p);
            wide.synth.start (69, 100, 0, 0);
            wide.run (6.0);
            double total = 0.0, centre = 0.0;
            const auto spectrum = wide.spectrum();
            for (size_t i = 0; i < spectrum.size(); ++i)
            {
                total += spectrum[i];
                centre += spectrum[i] * (double) i * wide.binHz();
            }
            near (centre / total, 440.0, 1.0, "unison");

            p = still();
            p.link (source::lfos, osc (0, pitch), 0.2f);
            SynthRig vibrato (p);
            vibrato.synth.start (69, 100, 0, 0);
            vibrato.run (4.0);
            near (vibrato.swingHz(), 440.0, 3.0, "vibrato");
        }

        beginTest ("The place in a table can be anywhere, not only on one of its waves");
        {
            auto p = still();
            const auto last = (float) (Wavetables::get()[p.table[0]]->getNumFrames() - 1);
            for (const auto place : { 0.0f, 0.313f, 0.5f, 0.777f, 1.0f })
            {
                p.values[osc (0, pos)] = place;
                near (SynthPlan (p).values[osc (0, pos)], place, 0.011 / last, juce::String (place));
            }
        }

        beginTest ("High notes don't fold back as noise");
        for (const auto type : { Warp::none, Warp::bend, Warp::sync, Warp::squeeze, Warp::fm })
            for (const auto pitch : { 84, 101 })
            {
                auto p = still();
                p.values[osc (0, pos)] = 0.5f;                         // a sawtooth
                p.warp[0] = type;
                p.values[osc (0, warp)] = 0.37f;
                SynthRig rig (p);
                rig.synth.start (pitch, 100, 0, 0);
                rig.run (3.0);
                rig.run (3.0);
                const auto power = rig.spectrum();
                double wanted = 0.0, folded = 0.0;
                for (size_t i = 4; (double) i * rig.binHz() < 15000.0; ++i)
                {
                    const auto overtone = (double) i * rig.binHz() / noteHz (pitch);
                    const auto off = std::abs (overtone - std::round (overtone)) * noteHz (pitch) / rig.binHz();
                    (off < 6.0 && overtone > 0.5 ? wanted : folded) += power[i];
                }
                const auto db = 10.0 * std::log10 (folded / wanted);
                logMessage ("    " + juce::String (warpChoices[(size_t) type].name) + " at " + pitchName (pitch) + ": " + juce::String (db, 1) + " dB");
                expect (db < (type == Warp::none ? -55.0 : pitch < 100 ? -40.0 : -25.0));
            }

        beginTest ("Filters do what their picture shows");
        for (int type = 0; type < (int) filterChoices.size(); ++type)
            for (const auto cut : { 0.45f, 0.65f })
                for (const auto res : { 0.1f, 0.6f })
                {
                    auto p = still();
                    p.on = { false, false, false, true, false, false };
                    p.values[noise] = 1.0f;
                    p.values[noise + 1] = 0.6f;
                    p.filter[0] = type;
                    p.values[filter (0, cutoff)] = cut;
                    p.values[filter (0, reso)] = res;
                    SynthRig plain (p);
                    p.on[SynthPatch::filter1] = true;
                    SynthRig filtered (p);
                    for (auto* rig : { &plain, &filtered })
                    {
                        rig->synth.start (48, 100, 0, 0);
                        rig->run (0.3);
                        rig->run (6.0);
                    }
                    const auto a = plain.spectrum(), b = filtered.spectrum();
                    for (double hz = 100.0; hz < 7000.0; hz *= 1.3)
                    {
                        double before = 0.0, after = 0.0, drawn = 0.0;
                        for (auto i = (size_t) (hz / plain.binHz()); i < (size_t) (hz * 1.15 / plain.binHz()) + 1; ++i)
                        {
                            before += a[i];
                            after += b[i];
                            drawn += a[i] * std::pow (10.0, 0.1 * filterDb (type, cut, res, (float) ((double) i * plain.binHz())));
                        }
                        const auto heard = 10.0 * std::log10 (after / before), shown = 10.0 * std::log10 (drawn / before);
                        if (shown > -40.0)
                            near (heard, shown, type == FilterType::comb && hz > 3000.0 ? 5.0 : 2.0, juce::String (filterChoices[(size_t) type].name) + " cut " + juce::String (cut) + " res " + juce::String (res) + " at " + juce::String ((int) hz));
                    }
                }

        beginTest ("Links move knobs by the right amount, and LFOs keep time");
        {
            auto p = still();
            p.values[macros] = 0.5f;
            p.link (source::macros, osc (0, pos), 0.6f);
            p.link (source::velocity, osc (0, warp), -1.0f);
            p.link (source::wheel, glide, 0.5f);
            expect (! p.link (source::macros, osc (0, pos), 0.1f) && ! p.link (source::macros, macros) && ! p.link (source::lfos + 1, lfo (1, rate)) && ! p.link (source::envs + 2, env (2, sustain)));
            expectEquals ((int) p.links.size(), 3);
            p.values[osc (0, warp)] = 0.9f;
            SynthRig rig (p);
            rig.synth.start (60, 50, 0, 0);
            rig.run (0.1);
            near (rig.synth.scope.values[osc (0, pos)], 0.3, 1.0e-4, "macro");
            near (rig.synth.scope.values[osc (0, warp)], 0.4, 1.0e-4, "velocity");

            // A square LFO on the level, twice a beat, at 120 bpm
            p = still();
            p.lfos[0] = { { { 0.0f, 1.0f }, { 0.5f, 1.0f }, { 0.5f, 0.0f }, { 1.0f, 0.0f } }, false, false };
            p.values[lfo (0, rate)] = 5.0f / 8.0f;
            p.values[osc (0, level)] = 0.0f;
            p.link (source::lfos, osc (0, level), 1.0f);
            for (const auto perNote : { false, true })
            {
                p.lfos[0].perNote = perNote;
                SynthRig gate (p);
                gate.synth.setBeat (0.25);                             // half way round, unless it starts with the note
                gate.synth.start (60, 100, 0, 0);
                gate.run (1.0);
                for (int i = 0; i < 8; ++i)
                    expect ((gate.loudness (i / 8.0 + 0.02, i / 8.0 + 0.1) > -40.0) == ((i % 2 == 0) == perNote), "gate " + juce::String (i));
            }
        }

        beginTest ("One-note patches slide, and hold on when notes overlap");
        {
            auto p = still();
            p.mono = true;
            p.values[glide] = std::cbrt (0.1f / 8.0f);                 // about a tenth of a second
            p.values[env (0, attack)] = 0.3f;
            SynthRig rig (p);
            rig.synth.start (57, 100, 0, 0);
            rig.run (0.5);
            rig.synth.start (69, 100, 2, 0);
            rig.run (0.05);
            near (rig.synth.scope.held[1] != 0 ? 1.0 : 0.0, 1.0, 0.0, "held");
            expect (rig.synth.scope.envs[0] >= 1.0f, "the volume shouldn't start over");
            rig.run (0.3);
            near (rig.swingHz(), 440.0, 0.5, "arrived");
            rig.synth.step();
            rig.synth.step();
            rig.run (0.4);
            near (rig.swingHz(), 220.0, 0.5, "back to the held note");
            rig.synth.releaseKeys();
            rig.synth.start (60, 100, 0, 0);
            rig.run (0.005);
            expect (rig.synth.scope.envs[0] < 1.0f, "a separate note starts over");
        }

        beginTest ("Crowds, stolen notes and turned knobs don't click");
        {
            const auto roughness = [] (const SynthRig& rig)            // the biggest jolt between samples
            {
                float worst = 0.0f;
                for (size_t i = 2; i < rig.left.size(); ++i)
                    worst = juce::jmax (worst, std::abs (rig.left[i] - 2.0f * rig.left[i - 1] + rig.left[i - 2]));
                return worst;
            };
            SynthRig rig (still());
            for (int i = 0; i < 60; ++i)
            {
                rig.synth.start (30 + i % 45, 100, 0, 0);
                rig.run (0.02);
                expect (roughness (rig) < 0.02f, "stealing " + juce::String (roughness (rig)));
            }
            rig.synth.releaseKeys();
            rig.run (0.5);
            expect (! rig.synth.scope.sounding);
            expect (rig.peak() < 0.8f);

            auto p = still();
            p.on[SynthPatch::filter1] = true;
            SynthRig knob (p);
            knob.synth.start (45, 100, 0, 0);
            knob.run (0.2);
            const auto calm = roughness (knob);
            for (const auto target : { osc (0, level), osc (0, pos), osc (0, width), filter (0, cutoff), filter (0, mix), filter (0, drive), volume })
            {
                auto turned = p;
                turned.values[(size_t) target] = 0.25f;
                knob.set (turned);
                knob.run (0.1);
                const auto there = roughness (knob);
                knob.run (0.1);
                expect (there < juce::jmax (calm, roughness (knob)) + 0.012f, ParamInfo::get (target).label + " " + juce::String (there, 4));
                knob.set (p);
                knob.run (0.2);
            }
        }

        beginTest ("Factory patches are a sensible volume, and end");
        for (const auto& p : SynthPatch::factory())
        {
            SynthRig rig (p);
            for (const auto pitch : getNotes (p.name))
                rig.synth.start (pitch, 80, 0, 0);
            rig.run (4.0);
            const auto loud = getLoudest (rig);
            expect (loud > -27.0 && loud < -12.0 && rig.peak() < 1.0f, p.name + " " + juce::String (loud, 1) + " dB, peak " + juce::String (rig.peak(), 2));
            rig.synth.releaseKeys();
            rig.run (toSeconds (p.values[env (0, release)]) + 0.05);
            rig.run (0.1);
            expect (! rig.synth.scope.sounding && rig.peak() == 0.0f, p.name + " ends");
        }

        beginTest ("Presets are about as loud with their effects as without, and never clip");
        for (const auto& g : SynthPatch::groups())
            for (const auto& p : g.patches)
                if (! p.effects.empty())
                {
                    SynthRig dry (p), wet (p);
                    dry.run (0.01);
                    dry.left.assign ((size_t) (3.0 * dry.rate), 0.0f);
                    wet.left = dry.left;
                    auto without = p;
                    without.effectsOn = false;
                    playEffects (dry, without, getNotes (p.name).front());
                    playEffects (wet, p, getNotes (p.name).front());
                    const auto a = getLoudest (dry), b = getLoudest (wet);
                    logMessage ("    " + p.name + ": dry " + juce::String (a, 1) + " dB, wet " + juce::String (b, 1) + " dB, peak " + juce::String (juce::Decibels::gainToDecibels (wet.peak()), 1));
                    expect (std::abs (a - b) < 5.0 && wet.peak() < 1.0f && b > (getNotes (p.name).size() > 1 ? -29.0 : -24.0), p.name);     // one note of a chord is quieter than all of it
                }

        beginTest ("Presets: named once, in groups, with four macros that all do something");
        {
            juce::StringArray names;
            for (const auto& p : SynthPatch::factory())
                names.add (p.name.toLowerCase());
            const auto total = names.size();
            names.removeDuplicates (false);
            expect (names.size() == total && total > 160 && SynthPatch::groups().size() == 17);
            expect (SynthPatch::factory().front().name == "Blank" && SynthPatch::factory ("No such thing").name == "Blank");
            for (const auto& g : SynthPatch::groups())
                for (const auto& p : g.patches)
                {
                    const auto play = [&] (int macro)
                    {
                        auto turned = p;
                        if (macro >= 0)
                            turned.values[(size_t) (macros + macro)] = p.values[(size_t) (macros + macro)] > 0.6f ? 0.0f : 1.0f;
                        SynthRig rig (turned);
                        for (const auto pitch : getNotes (p.name))
                            rig.synth.start (pitch, 80, 24, 0);
                        rig.run (1.0);
                        rig.synth.releaseAll();
                        std::vector<float> all = rig.left;
                        rig.run (0.8);
                        all.insert (all.end(), rig.left.begin(), rig.left.end());
                        return all;
                    };
                    const auto usual = play (-1);
                    for (int m = 0; m < numMacros; ++m)
                    {
                        const auto linked = std::any_of (p.links.begin(), p.links.end(), [m] (const Link& l) { return l.source == source::macros + m; });
                        const auto turned = play (m);
                        double change = 0.0, was = 1.0e-9;
                        for (size_t i = 0; i < usual.size(); ++i)
                        {
                            change += juce::square ((double) turned[i] - usual[i]);
                            was += juce::square ((double) usual[i]);
                        }
                        expect (linked && ! p.macros[(size_t) m].startsWith ("Macro") && change / was > 0.003, p.name + ": " + p.macros[(size_t) m] + " " + juce::String (change / was, 5));
                    }
                    for (const auto& l : p.links)
                        expect (canHear (p, l.target), p.name + " links to " + ParamInfo::get (l.target).label + ", which is off");
                }
        }

        beginTest ("Any patch at all stays finite, sounds alike at any block size, and falls silent");
        for (int n = 0; n < 150; ++n)
        {
            SynthPatch p;
            for (auto& v : p.values)
                v = random.nextFloat();
            for (auto& on : p.on)
                on = random.nextInt (4) != 0;
            for (int i = 0; i < 2; ++i)
            {
                p.table[(size_t) i] = random.nextInt ((int) waveChoices.size());
                p.warp[(size_t) i] = random.nextInt ((int) warpChoices.size());
                p.route[(size_t) i] = random.nextInt ((int) routeChoices.size());
                p.filter[(size_t) i] = random.nextInt ((int) filterChoices.size());
            }
            p.subShape = random.nextInt (3);
            p.noiseType = random.nextInt (3);
            p.mono = random.nextBool();
            for (int i = 0; i < 20; ++i)
                p.link (random.nextInt (source::count), random.nextInt (count), random.nextFloat() * 2.0f - 1.0f);
            for (int e = 0; e < numEnvs; ++e)
                p.values[(size_t) env (e, release)] *= 0.4f;
            p.links.erase (std::remove_if (p.links.begin(), p.links.end(), [] (const Link& l) { return l.target == env (0, release); }), p.links.end());

            std::array<double, 2> loud {};
            for (size_t way = 0; way < 2; ++way)
            {
                SynthRig rig (p, n % 5 == 0 ? 96000.0 : 48000.0);
                float worst = 0.0f;
                for (int note = 0; note < 6; ++note)
                {
                    rig.synth.start (note * 21 + n % 20, 100, 0, 0);
                    rig.run (0.05, way == 0 ? 512 : 1 + (n + note) % 97);
                    worst = juce::jmax (worst, rig.peak());
                }
                expect (worst < 8.0f, "loudest " + juce::String (worst) + ", filters " + juce::String (p.filter[0]) + " " + juce::String (p.filter[1]) + ", warps " + juce::String (p.warp[0]) + " " + juce::String (p.warp[1]));
                rig.run (0.2, way == 0 ? 512 : 77);
                loud[way] = rig.loudness();
                rig.synth.releaseKeys();
                rig.run (1.5);
                rig.run (0.05);
                expect (! rig.synth.scope.sounding && rig.peak() == 0.0f, "still sounding");
            }
            if (loud[0] > -50.0)
                near (loud[1], loud[0], 6.0, "block sizes");
        }

        beginTest ("Patches survive saving, and damaged ones are made safe");
        {
            for (auto p : SynthPatch::factory())
            {
                p.values[osc (1, pos)] = 1.0f / 3.0f;
                p.lfos[2].points = { { 0.0f, 0.1f }, { 0.123f, 0.9f }, { 0.123f, 0.2f }, { 1.0f, 0.4f } };
                auto loaded = SynthPatch::fromVar (juce::JSON::parse (juce::JSON::toString (p.toVar())));
                expectEquals ((int) loaded.effects.size(), (int) p.effects.size());
                for (size_t i = 0; i < juce::jmin (loaded.effects.size(), p.effects.size()); ++i)
                    loaded.effects[i].id = p.effects[i].id;              // which aren't saved
                expect (loaded == p, p.name);
            }
            Project project;
            project.synths[1].name = "Mine";
            project.synths[2].values[volume] = 0.123f;
            Project loaded;
            expect (Project::fromJson (project.toJson(), loaded).wasOk() && loaded.synths == project.synths);
            expect (Project::fromJson (R"({"app":"Deadbeat","format":4})", loaded).wasOk() && loaded.synths == Project::starterSynths());

            for (const auto* text : { "7", "{}", R"({"values":7,"on":{},"waves":"x","lfos":[4,{"points":[[5,5]]},{"points":[[0.9,9],[0.1,-3],["a"]]}],"links":[["e1","e1.a",1],["l1","o1.pos",900],["zz",4],3],"macros":[1,{}]})" })
            {
                const auto p = SynthPatch::fromVar (juce::JSON::parse (juce::String (text)));
                SynthRig rig (p);
                rig.synth.start (60, 100, 0, 0);
                rig.run (0.1);
                expect (rig.peak() < 1.0f);
                for (const auto& l : p.lfos)
                    expect (l.points.size() >= 2 && l.points.front().x == 0.0f && l.points.back().x == 1.0f && std::is_sorted (l.points.begin(), l.points.end(), [] (auto a, auto b) { return a.x < b.x; }));
                for (const auto& l : p.links)
                    expect (std::abs (l.amount) <= 1.0f);
            }
        }

        beginTest ("Slow LFOs carry on when a pattern repeats, and played keys go through the mixer");
        {
            Engine engine;
            engine.prepare (48000.0);
            engine.metronomeOn = false;
            engine.transport.setTempo (240.0);                         // a bar a second
            SynthPatch p = still();
            p.link (source::lfos, osc (0, pos), 0.5f);
            p.values[lfo (0, rate)] = 0.0f;                            // four bars
            engine.setSynth (0, p);
            auto song = Song::starter();
            song.find (song.addClip (song.tracks[1].id, 0, 16)->pattern)->notes.push_back ({ 60, 0, 16, 100 });
            engine.setSong (SongPlan::forPlace (song, 0, 1));
            engine.transport.play();
            std::vector<float> l (480), r (480);
            float* outs[] { l.data(), r.data() };
            const auto run = [&] (int blocks) { for (int i = 0; i < blocks; ++i) engine.render (nullptr, 0, outs, 2, 480); };
            run (250);
            near (engine.getSynthScope (0).lfos[0], 0.625, 0.01, "two and a half bars in");
            engine.transport.stop();
            run (100);
            engine.takeTrackPeak (tracks::firstSynth);
            engine.holdKey (0, 60, 100);
            engine.releaseKeys();
            run (5);
            expect (engine.takeTrackPeak (tracks::firstSynth) > 0.02f);
            engine.holdKey (0, 64, 100);
            run (100);
            expect (engine.getSynthScope (0).sounding && engine.getSynthScope (0).held[1] == 1);
            engine.releaseKeys();
            run (100);
            expect (! engine.getSynthScope (0).sounding);
        }
    }
};

static SynthTests synthTests;

// --presets: how each preset measures up, for setting their volumes and finding dull or broken ones
inline int measurePresets()
{
    for (const auto& g : SynthPatch::groups())
        for (const auto& p : g.patches)
        {
            SynthRig rig (p);
            const auto notes = getNotes (p.name);
            for (const auto pitch : notes)
                rig.synth.start (pitch, 80, 0, 0);
            rig.run (4.0);
            const auto loud = getLoudest (rig);
            const auto peak = juce::Decibels::gainToDecibels (rig.peak());
            // When it gets loud, and how much is left after a second
            auto rise = 0.0;
            while (rise < 3.9 && rig.loudness (rise / 4.0, (rise + 0.02) / 4.0) < loud - 6.0)
                rise += 0.02;
            const auto left = rig.loudness (0.25, 0.3) - loud;
            const auto spectrum = rig.spectrum();
            const auto width = rig.rate / 2.0 / (double) spectrum.size();
            double sum = 0.0, weighted = 0.0, inTune = 0.0, heard = 0.0;
            for (size_t i = 1; i < spectrum.size(); ++i)
            {
                const auto hz = (double) i * width, f = hz * hz;
                // How ears weigh it, known as A-weighting
                const auto ear = 1.2589 * 148693636.0 * f * f / ((f + 424.36) * std::sqrt ((f + 11599.29) * (f + 544496.41)) * (f + 148693636.0));
                heard += spectrum[i] * ear * ear;
                sum += spectrum[i];
                weighted += spectrum[i] * std::log2 (hz);
                for (const auto pitch : notes)
                    if (const auto n = hz / (110.0 * std::exp2 ((pitch - 45.0 - 24.0) / 12.0)); std::abs (n - std::round (n)) < 0.03 * juce::jmax (1.0, n * 0.35) + width / 20.0)
                    {
                        inTune += spectrum[i];
                        break;
                    }
            }
            double both = 0.0, apart = 0.0;
            for (size_t i = 0; i < rig.left.size(); ++i)
            {
                both += juce::square ((double) rig.left[i] + rig.right[i]);
                apart += juce::square ((double) rig.left[i] - rig.right[i]);
            }
            std::cout << g.name << "|" << p.name << "|" << juce::String (p.values[param::volume], 3) << "|" << juce::String (loud, 1) << "|" << juce::String (peak, 1) << "|" << juce::String (rise, 2) << "|"
                      << juce::String (left, 1) << "|" << juce::roundToInt (std::exp2 (weighted / sum)) << "|" << juce::String (inTune / sum, 2) << "|" << juce::String (std::sqrt (apart / (both + 1.0e-12)), 2)
                      << "|" << juce::String (10.0 * std::log10 (heard / sum), 1) << std::endl;
        }
    return 0;
}

inline int benchSynth()
{
    const auto measure = [] (const juce::String& name, const SynthPatch& p, int numNotes)
    {
        SynthRig rig (p);
        for (int i = 0; i < numNotes; ++i)
            rig.synth.start (40 + i * 5, 80, 0, 0);
        rig.run (1.0);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        rig.run (10.0);
        std::cout << "  " << name << ", " << numNotes << " notes: " << juce::String ((juce::Time::getMillisecondCounterHiRes() - started) / 100.0, 2) << "% of one core" << std::endl;
    };
    for (const auto& p : SynthPatch::factory())
        for (const auto n : { 1, 4 })
            measure (p.name, p, n);

    auto big = SynthPatch::factory ("Final Notice");
    big.values[param::osc (0, param::unison)] = big.values[param::osc (1, param::unison)] = 1.0f;
    measure ("Two oscillators of 16 voices", big, 8);
    return 0;
}

} // namespace deadbeat
