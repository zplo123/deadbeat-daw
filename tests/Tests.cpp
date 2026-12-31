#include "engine/Engine.h"
#include "engine/FastAudio.h"
#include "engine/Project.h"
#include "SampleLibrary.h"
#include "ClipTests.h"
#include "ShaperTests.h"
#include "ShaperPresetTests.h"
#include "SoundTests.h"
#include "MashTests.h"
#include "MixerTests.h"
#include "DynamicEqTests.h"
#include "MeterTests.h"
#include "GrainTests.h"
#include "AssistantTests.h"
#include "DoerTests.h"
#include "SongTests.h"
#include "WriterTests.h"
#include "StudioTests.h"
#include "SynthTests.h"
#include "UpdaterTests.h"
#include <map>
#include <numeric>
#include <thread>
#include <iostream>

using namespace deadbeat;

struct EngineTests final : juce::UnitTest
{
    EngineTests() : UnitTest ("Engine") {}

    // Renders with the given block sizes in rotation and returns the left output.
    static std::vector<float> render (Engine& engine, int total, const std::vector<int>& blocks, int numOutputs = 2)
    {
        juce::AudioBuffer<float> out (numOutputs, total);
        std::vector<float*> pointers ((size_t) numOutputs);

        for (int done = 0, i = 0; done < total; ++i)
        {
            const auto n = juce::jmin (total - done, blocks[(size_t) i % blocks.size()]);
            for (int c = 0; c < numOutputs; ++c)
                pointers[(size_t) c] = out.getWritePointer (c, done);
            engine.render (nullptr, 0, pointers.data(), numOutputs, n);
            done += n;
        }

        return { out.getReadPointer (0), out.getReadPointer (0) + total };
    }

    // Sample numbers where a click begins. A click's very first sample is sin(0) = 0.
    static std::vector<int> onsets (const std::vector<float>& audio)
    {
        std::vector<int> found;
        int quiet = 100000;
        for (int i = 0; i < (int) audio.size(); ++i)
        {
            if (std::abs (audio[(size_t) i]) > 1.0e-3f)
            {
                if (quiet > 2000)
                    found.push_back (i - 1);
                quiet = 0;
            }
            else
                ++quiet;
        }
        return found;
    }

    void runTest() override
    {
        beginTest ("Clicks land on the exact sample for a whole song, at any block size");
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
            for (const auto bpm : { 84.0, 120.0, 173.3 })
                for (const auto& blocks : std::vector<std::vector<int>> { { 128 }, { 1, 37, 480 }, { 4096 } })
                {
                    Engine engine;
                    engine.prepare (rate);
                    engine.transport.setTempo (bpm);
                    engine.transport.play();
                    const auto perBeat = 60.0 / bpm * rate;
                    const auto found = onsets (render (engine, (int) (perBeat * 40.5), blocks));
                    expectEquals ((int) found.size(), 41);
                    for (int i = 0; i < (int) found.size(); ++i)
                        expectWithinAbsoluteError ((double) found[(size_t) i], std::ceil (i * perBeat - 1.0e-3), 0.0);
                }

        beginTest ("The song loops without losing or doubling a beat");
        {
            Engine engine;
            engine.prepare (48000.0);
            engine.transport.setTempo (173.3);
            engine.transport.setLength (1);
            engine.transport.play();
            const auto perBeat = 60.0 / 173.3 * 48000.0;
            const auto found = onsets (render (engine, (int) (perBeat * 400.5), { 128, 441 }));
            expectEquals ((int) found.size(), 401);
            for (int i = 0; i < (int) found.size(); ++i)
                expectWithinAbsoluteError ((double) found[(size_t) i], i * perBeat, 1.01);
        }

        beginTest ("Stopped is silent; stop rewinds, pause doesn't, seek works while stopped");
        {
            Engine engine;
            engine.prepare (48000.0);
            for (const auto s : render (engine, 48000, { 128 }))
                expect (s == 0.0f);
            engine.transport.play();
            render (engine, 48000, { 128 });
            engine.transport.pause();
            expectWithinAbsoluteError (engine.transport.getBeat(), 1.4, 1.0e-9);
            engine.transport.stop();
            expectEquals (engine.transport.getBeat(), 0.0);
            engine.transport.seek (8.0);
            render (engine, 128, { 128 });
            expectEquals (engine.transport.getBeat(), 8.0);
        }

        beginTest ("Input is metered always, but only heard when switched on");
        {
            Engine engine;
            engine.prepare (48000.0);
            std::vector<float> in (256, 0.25f), l (256), r (256);
            const float* ins[] { in.data() };
            float* outs[] { l.data(), r.data() };
            engine.render (ins, 1, outs, 2, 256);
            expectEquals (engine.inputMeters[1].take(), 0.25f);
            expectEquals (l[255], 0.0f);
            engine.hearInput = true;
            engine.render (ins, 1, outs, 2, 256);
            expectEquals (l[255], 0.25f);
            expectEquals (r[255], 0.25f);
        }

        beginTest ("Extra outputs are silenced, and mono and missing outputs are safe");
        {
            Engine engine;
            engine.prepare (48000.0);
            engine.transport.play();
            std::vector<float> a (512, 9.0f), c (512, 9.0f);
            float* outs[] { a.data(), nullptr, c.data() };
            engine.render (nullptr, 0, outs, 3, 512);
            for (const auto s : c)
                expect (s == 0.0f);
            expect (std::abs (a[10]) <= 1.0f);
            render (engine, 5000, { 5000 }, 1);
            engine.render (nullptr, 0, nullptr, 0, 512);
        }
    }
};

struct DrumTests final : juce::UnitTest
{
    DrumTests() : UnitTest ("Drums") {}

    static SamplePtr makeSample (std::vector<float> values, double rate = 48000.0)
    {
        auto sample = std::make_shared<SampleData>();
        sample->rate = rate;
        sample->audio.setSize (1, (int) values.size());
        std::copy (values.begin(), values.end(), sample->audio.getWritePointer (0));
        return sample;
    }

    static std::vector<float> play (const SamplePtr& sample, const PadSettings& settings, int length)
    {
        SamplePlayer player;
        std::vector<float> l ((size_t) length), r ((size_t) length);
        player.trigger (0, sample, settings);
        player.render (l.data(), r.data(), length);
        return l;
    }

    void runTest() override
    {
        std::vector<float> ramp (4800);
        std::iota (ramp.begin(), ramp.end(), 1.0f);
        for (auto& v : ramp)
            v /= 4800.0f;
        const auto sample = makeSample (ramp);

        beginTest ("A sample at its own pitch plays back bit for bit");
        auto out = play (sample, {}, 5000);
        for (size_t i = 0; i < 4700; ++i)
            expectEquals (out[i], ramp[i]);
        expectEquals (out[4801], 0.0f);

        beginTest ("Pitch, sample rate, trim, reverse, fade and gain do what they say");
        PadSettings up;
        up.pitch = 12.0;
        out = play (sample, up, 5000);
        expectWithinAbsoluteError (out[1000], ramp[2000], 1.0e-4f);
        expectEquals (out[2401], 0.0f);
        out = play (makeSample (ramp, 24000.0), {}, 10000);
        expectWithinAbsoluteError (out[2000], ramp[1000], 1.0e-4f);
        PadSettings trimmed;
        trimmed.start = 0.25;
        trimmed.end = 0.5;
        out = play (sample, trimmed, 5000);
        expectWithinAbsoluteError (out[100], ramp[1300], 1.0e-4f);
        expectEquals (out[1201], 0.0f);
        PadSettings backwards;
        backwards.reverse = true;
        out = play (sample, backwards, 5000);
        expectWithinAbsoluteError (out[1000], ramp[3799], 1.0e-4f);
        PadSettings faded;
        faded.fadeMs = 50.0;
        faded.gainDb = 6.0206;
        out = play (sample, faded, 5000);
        expectWithinAbsoluteError (out[1000], 2.0f * ramp[1000], 1.0e-3f);
        expectWithinAbsoluteError (out[3600], ramp[3600], 2.0e-3f);

        beginTest ("Steps play on the exact sample and loop with the pattern");
        for (const auto block : { 64, 441, 3000 })
        {
            Engine engine;
            engine.prepare (48000.0);
            engine.metronomeOn = false;
            engine.transport.setTempo (120.0);   // a step is 6000 samples
            auto kit = std::make_shared<Kit>();
            kit->pads[0].sample = makeSample ({ 1.0f });
            auto song = Song::starter();
            const auto beat = song.addClip (song.tracks[0].id, 0, 16)->pattern;
            for (const auto step : { 0, 3, 15 })
                song.find (beat)->setHit (0, step, 1);
            engine.setKit (0, kit);
            engine.setSong (SongPlan::forPlace (song, 0, 1));
            engine.transport.play();
            const auto audio = EngineTests::render (engine, 6000 * 32, { block });
            std::vector<int> hits;
            for (int i = 0; i < (int) audio.size(); ++i)
                if (audio[(size_t) i] > 0.5f)
                    hits.push_back (i);
            expect (hits == std::vector<int> { 0, 18000, 90000, 96000, 114000, 186000 });
        }

        beginTest ("A closed hat cuts off an open one, but other drums ring on");
        const auto tone = makeSample (std::vector<float> (48000, 0.5f));
        for (const auto group : { 0, 1 })
        {
            SamplePlayer player;
            std::vector<float> l (2000), r (2000);
            PadSettings settings;
            settings.cutGroup = group;
            player.trigger (3, tone, settings);
            player.trigger (4, tone, settings);
            player.render (l.data(), r.data(), 2000);
            expectWithinAbsoluteError (l[1999], group == 1 ? 0.5f : 1.0f, 1.0e-6f);
        }

        beginTest ("A drum cuts off its own last hit without a click, unless told not to");
        std::vector<float> softStart (48000, 0.5f);
        for (size_t i = 0; i < 200; ++i)
            softStart[i] = 0.5f * (float) i / 200.0f;
        const auto soft = makeSample (softStart);
        for (const auto cuts : { true, false })
        {
            SamplePlayer player;
            std::vector<float> l (4000), r (4000);
            PadSettings settings;
            settings.cutsItself = cuts;
            player.trigger (0, soft, settings);
            player.render (l.data(), r.data(), 1000);
            player.trigger (0, soft, settings);
            player.render (l.data() + 1000, r.data() + 1000, 3000);
            expectWithinAbsoluteError (l[3000], cuts ? 0.5f : 1.0f, 1.0e-6f);
            for (size_t i = 1000; i < 3000; ++i)
                expect (std::abs (l[i] - l[i - 1]) < 0.02f);
        }

        beginTest ("Swapped-out samples are freed, but only once nothing is playing them");
        {
            Engine engine;
            engine.prepare (48000.0);
            auto held = makeSample (std::vector<float> (4800, 0.1f));
            const std::weak_ptr<const SampleData> watch = held;
            engine.audition (std::move (held), {});
            EngineTests::render (engine, 480, { 480 });
            engine.collectGarbage();
            expect (! watch.expired());
            engine.audition (makeSample ({ 0.0f }), {});
            EngineTests::render (engine, 9600, { 480 });
            for (int i = 0; i < 40; ++i)   // reuse every voice so none still points at it
            {
                engine.audition (makeSample ({ 0.0f }), {});
                EngineTests::render (engine, 480, { 480 });
            }
            engine.collectGarbage();
            expect (watch.expired());
        }

        beginTest ("The library sorts folders into genres and types");
        {
            const auto root = juce::File::createTempFile ("library");
            for (const auto* path : { "HIPHOP/KICKS/Pack A/boom 2.wav", "HIPHOP/KICKS/Pack A/boom 10.wav", "HIPHOP/SNARE CLAP/B/Clap/hit clap.wav",
                                      "HIPHOP/SNARE CLAP/B/Snare/crack.wav", "HIPHOP/HATS/C/Open Hats/tss.wav", "HIPHOP/HATS/C/tik.wav", "HIPHOP/HATS/C/HH Roll 14.wav", "HIPHOP/HATS/C/NM - Say OH.wav", "HIPHOP/CHANTS + EXTRAS/yo.wav",
                                      "EDM/DRUMLOOPS/D/full.wav", "808/Big Pack/low.wav", "FX/E/._junk.wav", "FX/E/Snare riser.wav", "HIPHOP/HATS/C/Synth Crash.wav", "HIPHOP/PERCUSSION/D/Perc_Loop.wav", "HIPHOP/SNARE CLAP/B/Fat Clap.wav", "FX/E/notes.txt" })
                root.getChildFile (path).create();
            const auto library = SampleLibrary::scan (root, std::atomic<bool> { false });
            expectEquals ((int) library->sounds.size(), 15);
            expectEquals (library->genres[0].counts[SampleLibrary::hats], 4);
            expectEquals (library->genres[0].name, juce::String ("Hip hop"));
            expect (library->genres[0].hasDrums && ! library->genres[1].hasDrums);
            const auto kicks = library->find (0, SampleLibrary::kicks, {});
            expectEquals ((int) kicks.size(), 2);
            expectEquals (library->sounds[(size_t) kicks[0]].name, juce::String ("boom 2"));
            expectEquals ((int) library->find (-1, SampleLibrary::effects, {}).size(), 1);
            expectEquals ((int) library->find (-1, -1, "HIP open").size(), 2);
            expectEquals ((int) library->find (0, SampleLibrary::claps, {}).size(), 2);
            expectEquals ((int) library->find (0, SampleLibrary::snares, {}).size(), 1);
            expectEquals ((int) library->find (-1, -1, {}).size(), 9);   // drums only: no loops, crashes, 808s, FX or chants
            juce::Random random (1);
            const auto pick = [&] (int pad) { const auto* s = library->pickFor (pad, 0, random); return s != nullptr ? s->name : juce::String(); };
            expectEquals (pick (1), juce::String ("crack"));
            expect (juce::StringArray { "hit clap", "Fat Clap" }.contains (pick (2)));

            // Named by genre, type and number, which can be searched for. The file's own name still can too.
            const auto titleOf = [&] (const char* file) { const auto* s = library->findPath (root.getChildFile (file).getFullPathName()); return s != nullptr ? s->title : juce::String(); };
            expectEquals (titleOf ("HIPHOP/KICKS/Pack A/boom 2.wav") + ", " + titleOf ("HIPHOP/KICKS/Pack A/boom 10.wav"), juce::String ("Hip hop kick 1, Hip hop kick 2"));
            expectEquals (titleOf ("HIPHOP/SNARE CLAP/B/Snare/crack.wav") + ", " + titleOf ("HIPHOP/PERCUSSION/D/Perc_Loop.wav"), juce::String ("Hip hop snare 1, Perc_Loop"));
            expect (titleOf ("HIPHOP/HATS/C/Open Hats/tss.wav").startsWith ("Hip hop open hat ") && titleOf ("HIPHOP/HATS/C/tik.wav").startsWith ("Hip hop hat "));
            expectEquals (library->sounds[(size_t) library->find (-1, -1, "hip hop kick 2")[0]].title, juce::String ("Hip hop kick 2"));
            expectEquals ((int) library->find (-1, -1, "boom 10").size(), 1);
            for (int i = 0; i < 50; ++i)
            {
                expectEquals (pick (3), juce::String ("tik"));
                expect (juce::StringArray { "tss", "NM - Say OH" }.contains (pick (4)));
            }
            expectEquals (pick (5), juce::String());
            root.deleteRecursively();
        }

        beginTest ("The drums that come with it make a kit, and all of them open");
        {
            const auto library = SampleLibrary::scan (juce::File (DEADBEAT_ASSETS).getSiblingFile (SampleLibrary::bundledName), std::atomic<bool> { false });
            expectEquals ((int) library->genres.size(), 1);
            expect (library->genres[0].hasDrums);
            expectEquals (library->genres[0].name, juce::String ("Drumkit 1"));
            for (const auto type : { SampleLibrary::kicks, SampleLibrary::snares, SampleLibrary::claps, SampleLibrary::hats, SampleLibrary::percussion })
                expect (! library->find (0, type, {}).empty(), SampleLibrary::typeNames[(size_t) type]);
            for (const auto& sound : library->sounds)
            {
                juce::String error;
                const auto sample = loadSample (sound.path, error);
                expect (SampleLibrary::isDrum (sound.type) && sample != nullptr && sample->audio.getMagnitude (0, sample->audio.getNumSamples()) > 0.01f, sound.name + " " + error);
            }
            juce::Random random (1);
            for (int pad = 0; pad < numPads; ++pad)
                expect (library->pickFor (pad, 0, random) != nullptr);
            expect (library->pickFor (4, 0, random)->title.startsWith ("Open hat "));

            const std::array<juce::String, numPads> usual { "Kick 2", "Snare 3", "Clap 4", "Hat 5", "Open hat 2", "Perc 1" };
            for (int pad = 0; pad < numPads; ++pad)
            {
                const auto* sound = library->findPath (SampleLibrary::getStarterDrum (pad, library->folder).getFullPathName());
                expect (sound != nullptr);
                if (sound != nullptr)
                    expectEquals (sound->title, usual[(size_t) pad]);
            }
            for (const auto* title : { "Kick 1", "Kick 16", "Snare 14", "Clap 33", "Hat 11", "Open hat 4", "Perc 7" })
            {
                const auto found = library->find (-1, -1, title);
                expect (! found.empty() && library->sounds[(size_t) found[0]].title == title, title);
            }
        }

        beginTest ("Drums beside the app are found again when it moves");
        {
            const auto root = juce::File::createTempFile ("moved");
            const auto now = root.getChildFile ("new/" + juce::String (SampleLibrary::bundledName));
            const auto drum = now.getChildFile ("HOUSE/KICKS/Kick 01.wav");
            drum.create();
            const auto old = root.getFullPathName() + "\\old\\" + SampleLibrary::bundledName + "\\HOUSE\\KICKS\\";
            expectEquals (SampleLibrary::findMoved (old + "Kick 01.wav", now), drum.getFullPathName());
            expectEquals (SampleLibrary::findMoved (old + "Kick 99.wav", now), old + "Kick 99.wav");
            expectEquals (SampleLibrary::findMoved ("C:\\kits\\HOUSE\\KICKS\\Kick 01.wav", now), juce::String ("C:\\kits\\HOUSE\\KICKS\\Kick 01.wav"));
            expectEquals (SampleLibrary::findMoved (drum.getFullPathName(), root), drum.getFullPathName());
            expectEquals (SampleLibrary::findMoved ({}, now), juce::String());

            const auto renamed = now.getChildFile ("Drumkit 1/Kicks/boom.wav");
            renamed.create();
            expectEquals (SampleLibrary::findMoved (now.getFullPathName() + "\\ZPLO Drumkit\\Kicks\\boom.wav", now), renamed.getFullPathName());
            root.deleteRecursively();
        }
    }
};

struct ProjectTests final : juce::UnitTest
{
    ProjectTests() : UnitTest ("Project") {}

    void runTest() override
    {
        beginTest ("Everything survives a save and load");
        juce::TemporaryFile temp (".deadbeat");
        Project saved;
        saved.bpm = 141.37;
        saved.mixer.tracks[tracks::master].gainDb = -7.25;
        saved.metronome = true;
        saved.kits[0][2].path = "C:\\kits\\snare \xc3\xa9.wav";
        saved.kits[0][2].start = 0.125;
        saved.kits[0][2].end = 0.75;
        saved.kits[0][2].pitch = -3.0;
        saved.kits[0][2].reverse = true;
        saved.kits[0][3].cutGroup = 0;
        saved.kits[0][5].cutsItself = false;
        saved.kits[3][1].path = "C:\\kits\\other.wav";
        expect (saved.save (temp.getFile()).wasOk());
        Project loaded;
        expect (Project::load (temp.getFile(), loaded).wasOk());
        expectEquals (loaded.toJson(), saved.toJson());
        expectEquals (loaded.bpm, 141.37);
        expectEquals (loaded.kits[0][3].cutGroup, 0);
        expect (loaded.kits == saved.kits);
        expect (loaded.kits[0][0].cutsItself && ! loaded.kits[0][5].cutsItself);

        beginTest ("Every knob of every effect is saved, and ones that older versions lost come back");
        for (const auto& g : EffectGroup::all())
            for (const auto type : g.types)
            {
                const auto& info = EffectInfo::get (type);
                EffectSettings e (type);
                e.on = false;
                for (size_t i = 0; i < info.params.size(); ++i)
                    e.values[i] = info.params[i].unit == EffectParam::Unit::choice ? info.params[i].high : (info.params[i].low * 3.0f + info.params[i].high) / 4.0f;
                auto back = effectsFromVar (juce::JSON::parse (juce::JSON::toString (effectsToVar ({ e }))));
                expectEquals ((int) back.size(), 1, info.name);
                if (back.size() == 1)
                {
                    back[0].id = e.id;
                    for (size_t i = 0; i < info.params.size(); ++i)
                        expectWithinAbsoluteError (back[0].values[i], e.values[i], std::abs (e.values[i]) * 1.0e-5f + 1.0e-6f, juce::String (info.name) + " " + info.params[i].label);
                    expect (back[0].type == type && ! back[0].on, info.name);
                }
            }
        {
            const auto back = effectsFromVar (juce::JSON::parse (R"([{"type":2.0,"on":true,"drive":31.0,"bite":10.0,"tone":5000.0,"output":-3.0,"mix":80.0},{"type":1.0,"on":true,"cutoff":300.0,"reso":25.0,"drive":0.0,"wobble":0.0,"rate":3.0,"mix":100.0},{"type":1.0},{"type":"reverb"}])"));
            expect (back.size() == 3 && back[0].type == EffectType::distortion && back[0].values[0] == 2.0f && back[0].values[1] == 31.0f && back[1].type == EffectType::filter && back[1].values[0] == 1.0f && back[1].values[1] == 300.0f && back[2].type == EffectType::reverb);
        }

        beginTest ("Bad files are refused and change nothing");
        for (const auto* text : { "", "not json", "[]", "{}", "{\"app\":\"Other\"}", "{\"app\":\"Deadbeat\",\"format\":99}" })
        {
            expect (Project::fromJson (text, loaded).failed());
            expectEquals (loaded.bpm, 141.37);
        }

        beginTest ("Out-of-range and missing values are made safe");
        expect (Project::fromJson ("{\"app\":\"Deadbeat\",\"format\":1,\"bpm\":0,\"bars\":-4,\"masterDb\":\"loud\"}", loaded).wasOk());
        expectEquals (loaded.bpm, Project::minBpm);
        expectEquals (loaded.song.getBars(), 1);
        expectEquals (loaded.mixer.tracks[tracks::master].gainDb, 0.0);
    }
};

static EngineTests engineTests;
static DrumTests drumTests;
static UpdaterTests updaterTests;
static ProjectTests projectTests;
static EffectTests effectTests;
static DynamicEqTests dynamicEqTests;
static MeterTests meterTests;
static GrainTests grainTests;
static MoreEffectTests moreEffectTests { false }, lastEffectTests { true };
static RingingTests ringing1 { 0, 3 }, ringing2 { 1, 3 }, ringing3 { 2, 3 };
static MashTests mash1 { 0, 3 }, mash2 { 1, 3 }, mash3 { 2, 3 };
static StudioTests studioTests;
static MixerTests mixerTests;
static SongTests songTests;
static WriterTests writerTests;
static ClipTests clipTests;
static SoundTests soundTests;
static PictureTests pictures1 { 0 }, pictures2 { 1 }, pictures3 { 2 };
static ShaperTests shaperTests1 { 0 }, shaperTests2 { 1 }, shaperTests3 { 2 }, shaperTests4 { 3 };
static ShaperPresetTests shaperPresetTests1 { 0 }, shaperPresetTests2 { 1 };

struct ConsoleRunner final : juce::UnitTestRunner
{
    void logMessage (const juce::String& message) override    { std::cout << message << std::endl; }
};

// --probe "driver": opens an ASIO driver, plays one second of silence, and reports what it ran at.
static int probe (const juce::String& name)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    std::unique_ptr<juce::AudioIODeviceType> type (juce::AudioIODeviceType::createAudioIODeviceType_ASIO());
    type->scanForDevices();
    std::cout << "ASIO drivers: " << type->getDeviceNames().joinIntoString (", ") << std::endl;

    if (name.isEmpty())
        return 0;

    std::unique_ptr<juce::AudioIODevice> device (type->createDevice (name, name));
    if (device == nullptr)
        return 1;

    juce::BigInteger ins, outs;
    ins.setRange (0, juce::jmin (2, device->getInputChannelNames().size()), true);
    outs.setRange (0, juce::jmin (2, device->getOutputChannelNames().size()), true);
    const auto error = device->open (ins, outs, 48000.0, device->getDefaultBufferSize());
    if (error.isNotEmpty())
    {
        std::cout << "Couldn't open: " << error << std::endl;
        return 1;
    }

    Engine engine;
    engine.metronomeOn = false;
    engine.transport.play();
    device->start (&engine);
    juce::Thread::sleep (1000);
    const auto beats = engine.transport.getBeat();
    std::cout << name << ": " << device->getCurrentSampleRate() << " Hz, buffer " << device->getCurrentBufferSizeSamples()
              << ", in/out " << ins.countNumberOfSetBits() << "/" << outs.countNumberOfSetBits()
              << ", latency in/out " << device->getInputLatencyInSamples() << "/" << device->getOutputLatencyInSamples()
              << " samples, transport moved " << beats << " beats in 1 s (1.4 expected)" << std::endl;
    device->stop();
    device->close();
    return beats > 0.0 ? 0 : 1;
}

// --latency "type" "in" "out" buffer: measures a real device the way the app does, a few times over
static int measureLatency (const juce::String& type, const juce::String& in, const juce::String& out, int buffer)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioDeviceManager devices;
    devices.initialise (0, 0, nullptr, false);
    devices.setCurrentAudioDeviceType (type, true);
    auto setup = devices.getAudioDeviceSetup();
    setup.inputDeviceName = in;
    setup.outputDeviceName = out;
    setup.bufferSize = buffer;
    setup.sampleRate = 48000.0;
    setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;
    setup.inputChannels.setRange (0, 2, true);
    setup.outputChannels.setRange (0, 2, true);
    if (const auto error = devices.setAudioDeviceSetup (setup, true); error.isNotEmpty() || devices.getCurrentAudioDevice() == nullptr)
    {
        std::cout << "Couldn't open: " << error << std::endl;
        return 1;
    }

    Engine engine;
    engine.metronomeOn = false;
    devices.addAudioCallback (&engine);
    auto* device = devices.getCurrentAudioDevice();
    std::cout << type << ", buffer " << device->getCurrentBufferSizeSamples() << ", " << device->getCurrentSampleRate() << " Hz. The driver says "
              << device->getInputLatencyInSamples() << " + " << device->getOutputLatencyInSamples() << " samples. Measured:";
    for (int i = 0; i < 3; ++i)
    {
        const auto test = std::make_shared<LatencyTest> (device->getCurrentSampleRate());
        engine.setLatencyTest (test);
        for (int waited = 0; ! test->isDone() && waited < 8000; waited += 50)
            juce::Thread::sleep (50);
        const auto delay = test->findDelay();
        std::cout << " " << (delay ? juce::String (*delay) : juce::String ("nothing"));
    }
    std::cout << std::endl;
    devices.removeAudioCallback (&engine);
    return 0;
}

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>       // down here because it takes common words, like small, for itself

double deadbeat::getThreadSeconds()
{
    FILETIME made, ended, kernel, user;
    GetThreadTimes (GetCurrentThread(), &made, &ended, &kernel, &user);
    const auto ticks = [] (const FILETIME& t) { return ((juce::int64) t.dwHighDateTime << 32) + (juce::int64) t.dwLowDateTime; };
    return (double) (ticks (kernel) + ticks (user)) * 1.0e-7;
}
#include <avrt.h>
#pragma comment (lib, "avrt.lib")
#undef small
#undef near
#undef far
#undef min
#undef max

// --load "project" buffer: how long each buffer of a real project takes to make, while hearing yourself. Makes no sound.
static int measureLoad (const juce::File& file, int buffer, double rate, const juce::File& voice, const juce::File& result, bool withSong)
{
    juce::ScopedJuceInitialiser_GUI gui;
    Project p;
    if (const auto opened = Project::load (file, p); opened.failed())
    {
        std::cout << opened.getErrorMessage() << std::endl;
        return 1;
    }
    Engine engine;
    engine.metronomeOn = false;
    engine.transport.setTempo (p.bpm);
    const auto find = [] (const juce::String& path) { juce::String error; return path.isEmpty() ? SamplePtr() : loadSample (path, error, 600.0); };
    for (int m = 0; m < maxDrums; ++m)
    {
        auto kit = std::make_shared<Kit>();
        for (size_t i = 0; i < kit->pads.size(); ++i)
            kit->pads[i] = { p.kits[(size_t) m][i], find (p.kits[(size_t) m][i].path) };
        engine.setKit (m, kit);
    }
    engine.setSong (SongPlan::forSong (p.song, [&] (const AudioFile& a) { return Treatment (a, p.bpm).apply (find (a.path)); }));
    engine.setMixer (p.mixer);
    for (size_t i = 0; i < p.synths.size(); ++i)
        engine.setSynth ((int) i, p.synths[i]);
    engine.prepare (rate);
    engine.hearInput = true;
    if (withSong)
        engine.transport.play();
    // A real take instead of a tone, and what comes back saved to look at
    juce::String error;
    const auto sung = voice == juce::File() ? SamplePtr() : loadSample (voice.getFullPathName(), error, 600.0);
    std::unique_ptr<juce::AudioFormatWriter> writer;
    if (result != juce::File())
    {
        result.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = result.createOutputStream();
        writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    }
    size_t place = 0;
    std::vector<float> in ((size_t) buffer), l (in), r (in);
    const float* ins[] { in.data() };
    float* outs[] { l.data(), r.data() };
    // As urgent as the real thing, and counting only the time it has the processor, not what other programs take
    DWORD task = 0;
    AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);
    const auto cycles = [] { ULONG64 c = 0; QueryThreadCycleTime (GetCurrentThread(), &c); return (double) c; };
    const auto began = juce::Time::getMillisecondCounterHiRes();
    const auto firstTick = __rdtsc();
    juce::Thread::sleep (100);
    const auto perMs = (double) (__rdtsc() - firstTick) / (juce::Time::getMillisecondCounterHiRes() - began);
    std::vector<double> took, busy;
    auto phase = 0.0;
    for (int b = 0; b < (sung != nullptr ? sung->audio.getNumSamples() : (int) (20.0 * rate)) / buffer; ++b)
    {
        for (auto& x : in)
            x = sung != nullptr ? sung->audio.getSample (0, (int) place++) : 0.2f * (float) std::sin (phase += 0.02);
        const auto start = juce::Time::getMillisecondCounterHiRes(), used = cycles();
        engine.render (ins, 1, outs, 2, buffer);
        busy.push_back ((cycles() - used) / perMs);
        took.push_back (juce::Time::getMillisecondCounterHiRes() - start);
        if (writer != nullptr)
            writer->writeFromFloatArrays (outs, 2, buffer);
        if (b % (1024 / buffer) == 0)
            juce::Thread::sleep (1);
    }
    std::sort (took.begin(), took.end());
    std::sort (busy.begin(), busy.end());
    std::cout << file.getFileName() << " at " << buffer << ": " << 1000.0 * buffer / rate << " ms to make each one. Usual " << took[took.size() / 2] << ", 99.9% under "
              << took[took.size() * 999 / 1000] << ", worst " << took.back() << " ms; its own work: usual " << busy[busy.size() / 2] << ", 99.9% under " << busy[busy.size() * 999 / 1000] << ", worst " << busy.back() << " ms. The song is " << engine.getLatency() << " samples late, your voice " << engine.getLiveLatency() << std::endl;
    return 0;
}

// --modes "in" "out": opens a mic and headphones every way Windows allows, without a sound, to find the quickest that keeps up
static int tryModes (const juce::String& in, const juce::String& out, bool fastOnly)
{
    struct Watcher final : public juce::AudioIODeviceCallback
    {
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int count, const juce::AudioIODeviceCallbackContext&) override
        {
            for (int c = 0; c < numOutputs; ++c)
                if (outputs[c] != nullptr)
                    juce::FloatVectorOperations::clear (outputs[c], count);
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (calls++ > 20)
                longest = juce::jmax (longest, now - last);
            last = now;
        }
        void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
        void audioDeviceStopped() override {}
        std::atomic<int> calls { 0 };
        double last = 0.0, longest = 0.0;
    };

    juce::ScopedJuceInitialiser_GUI gui;
    using Mode = juce::WASAPIDeviceMode;
    const std::array<std::function<juce::AudioIODeviceType*()>, 4> kinds { [] { return juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (Mode::shared); },
        [] { return juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (Mode::sharedLowLatency); }, [] { return juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (Mode::exclusive); },
        [] { return new FastAudioType(); } };
    for (size_t k = fastOnly ? 3 : 0; k < kinds.size(); ++k)
    {
        std::unique_ptr<juce::AudioIODeviceType> type (kinds[k]());
        type->scanForDevices();
        std::cout << type->getTypeName() << std::endl;
        std::unique_ptr<juce::AudioIODevice> device (type->createDevice (out, in));
        if (device == nullptr)
        {
            std::cout << "  can't use these together" << std::endl;
            continue;
        }
        juce::StringArray rates, sizes;
        for (auto r : device->getAvailableSampleRates()) rates.add (juce::String (r, 0));
        for (auto b : device->getAvailableBufferSizes()) sizes.add (juce::String (b));
        std::cout << "  inputs " << device->getInputChannelNames().size() << ", outputs " << device->getOutputChannelNames().size() << std::endl;
        std::cout << "  rates " << rates.joinIntoString (" ") << "\n  buffers " << sizes.joinIntoString (" ") << std::endl;

        for (const auto rate : { 44100.0, 48000.0 })
        {
            if (! device->getAvailableSampleRates().contains (rate))
                continue;
            auto tried = 0, last = 0;
            for (const auto size : device->getAvailableBufferSizes())
            {
                if (size < last * 5 / 4 || ++tried > 3)
                    continue;
                last = size;
                juce::BigInteger channels;
                channels.setRange (0, 2, true);
                juce::BigInteger ins;
                ins.setRange (0, juce::jmin (2, device->getInputChannelNames().size()), true);
                if (const auto error = device->open (ins, channels, rate, size); error.isNotEmpty())
                {
                    std::cout << "  " << rate << " / " << size << ": " << error << std::endl;
                    continue;
                }
                Watcher watcher;
                const auto actual = device->getCurrentBufferSizeSamples();
                device->start (&watcher);
                juce::Thread::sleep (2500);
                device->stop();
                std::cout << "  " << rate << " / " << size << " -> " << actual << ": in " << device->getInputLatencyInSamples() * 1000.0 / rate << " + out "
                          << device->getOutputLatencyInSamples() * 1000.0 / rate << " ms, " << watcher.calls << " calls (" << juce::roundToInt (2.5 * rate / actual)
                          << " expected), longest gap " << watcher.longest << " ms, dropouts " << device->getXRunCount() << std::endl;
                device->close();
            }
        }
    }
    return 0;
}

// --names "folder" "out.txt": writes what Deadbeat calls every drum in a folder, and which file it is.
static int listNames (const juce::File& folder, const juce::File& out)
{
    const auto library = SampleLibrary::scan (folder, std::atomic<bool> { false });
    juce::StringArray lines;
    for (const auto i : library->find (-1, -1, {}))
        lines.add (library->sounds[(size_t) i].title + "\t" + library->sounds[(size_t) i].path);
    std::cout << lines.size() << " drums" << std::endl;
    return out.replaceWithText (lines.joinIntoString ("\n"), false, false, "\n") ? 0 : 1;
}

// --library "folder": sorts a real sample folder, then tries to decode the start of every sound in it.
static int checkLibrary (const juce::File& folder)
{
    const auto started = juce::Time::getMillisecondCounter();
    const auto library = SampleLibrary::scan (folder, std::atomic<bool> { false });
    std::cout << library->sounds.size() << " sounds sorted in " << juce::Time::getMillisecondCounter() - started << " ms" << std::endl;

    for (const auto& genre : library->genres)
    {
        std::cout << (genre.hasDrums ? "* " : "  ") << genre.name << ":";
        for (size_t t = 0; t < genre.counts.size(); ++t)
            if (genre.counts[t] > 0)
                std::cout << " " << SampleLibrary::typeNames[t] << " " << genre.counts[t] << ";";
        std::cout << std::endl;
    }

    std::atomic<size_t> next { 0 };
    std::vector<char> failed (library->sounds.size());
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back ([&]
        {
            for (size_t i; (i = next++) < library->sounds.size();)
            {
                const auto reader = openAudioFile (library->sounds[i].path);
                juce::AudioBuffer<float> start (2, 2048);
                failed[i] = reader == nullptr || reader->lengthInSamples <= 0 || ! reader->read (&start, 0, 2048, 0, true, true);
            }
        });
    for (auto& thread : threads)
        thread.join();

    std::map<juce::String, int> byKind;
    for (size_t i = 0; i < failed.size(); ++i)
        if (failed[i])
        {
            juce::uint8 head[40] {};
            const auto file = juce::File::createFileWithoutCheckingPath ("\\\\?\\" + library->sounds[i].path);
            juce::FileInputStream (file).read (head, 40);
            const auto kind = library->sounds[i].path.fromLastOccurrenceOf (".", true, false) + " starts " + juce::String::toHexString (head, 4)
                            + ", wav tag " + juce::String (head[20] + 256 * head[21]);
            if (++byKind[kind] == 1)
                std::cout << "  e.g. " << library->sounds[i].path << std::endl;
        }
    std::cout << std::count (failed.begin(), failed.end(), 1) << " unreadable, " << juce::Time::getMillisecondCounter() - started << " ms in all" << std::endl;
    for (const auto& [kind, count] : byKind)
        std::cout << "  " << count << "  " << kind << std::endl;
    return 0;
}

// --decode "sound" "out.raw": writes a sound as plain 16-bit samples, to compare with another decoder.
static int decode (const juce::String& path, const juce::File& out)
{
    juce::String error;
    const auto sample = loadSample (path, error);
    if (sample == nullptr)
        return 1;

    juce::MemoryOutputStream data;
    for (int i = 0; i < sample->audio.getNumSamples(); ++i)
        for (int c = 0; c < sample->audio.getNumChannels(); ++c)
            data.writeShort ((short) juce::roundToInt (sample->audio.getSample (c, i) * 32768.0f));
    return out.replaceWithData (data.getData(), data.getDataSize()) ? 0 : 1;
}

// What removing noise and stretching do to a real recording. Reads it and writes nothing.
static int tryTreatments (const juce::String& path)
{
    juce::String error;
    const auto raw = loadSample (path, error, 600.0);
    if (raw == nullptr)
        return 1;
    const auto levels = [] (const SampleData& s)
    {
        std::vector<float> all;
        const auto size = (int) (0.05 * s.rate);
        for (int at = 0; at + size <= s.audio.getNumSamples(); at += size)
            if (const auto level = s.audio.getRMSLevel (0, at, size); level > 0.0f || at > 0)
                all.push_back (juce::Decibels::gainToDecibels (level, -140.0f));
        std::sort (all.begin(), all.end());
        juce::String text;
        for (const auto part : { 0.05, 0.2, 0.5, 0.8, 0.95 })
            text << juce::String (all[(size_t) (part * (double) (all.size() - 1))], 1) << "  ";
        return text;
    };
    std::cout << raw->getSeconds() << " s. Levels, quietest to loudest: " << levels (*raw) << std::endl;
    auto start = juce::Time::getMillisecondCounterHiRes();
    const auto took = [&] { const auto now = juce::Time::getMillisecondCounterHiRes(); return juce::String (now - std::exchange (start, now), 0) + " ms"; };
    const auto cleaned = removeNoise (*raw, 0.7, 0.0, 0.0);
    std::cout << "  cleaned in " << took() << ": " << levels (*cleaned) << std::endl;
    start = juce::Time::getMillisecondCounterHiRes();
    const auto slower = stretch (*raw, 0.85);
    std::cout << "  stretched in " << took() << ": " << levels (*slower) << std::endl;
    return 0;
}

// How close pitching gets to the same thing played at that pitch, or for a recording to its own spectrum moved up or down: --pitch out.txt "take.wav" ...
struct PitchCheck
{
    static constexpr double rate = 48000.0;
    static std::shared_ptr<SampleData> make (double seconds, const std::function<float (double)>& f)
    {
        auto s = std::make_shared<SampleData>();
        s->rate = rate;
        s->audio.setSize (1, (int) (seconds * rate));
        for (int i = 0; i < s->audio.getNumSamples(); ++i)
            s->audio.setSample (0, i, f (i / rate));
        return s;
    }

    // Notes that ring, each a stack of harmonics
    static std::shared_ptr<SampleData> chords (double ratio)
    {
        return make (4.0, [=] (double t)
        {
            const auto into = std::fmod (t, 1.0);
            auto sum = 0.0;
            for (const auto f : { 110.0, 220.0 * 1.1892, 329.63, 440.0 })
                for (int h = 1; h <= 12; ++h)
                    sum += std::sin (2.0 * juce::MathConstants<double>::pi * f * h * ratio * into) / h * std::exp (-into * (1.0 + 0.3 * h));
            return (float) (0.12 * sum * juce::jmin (1.0, into / 0.002));
        });
    }

    // Pulses through three formants, with vibrato and a gap between words
    static std::shared_ptr<SampleData> voice (double ratio)
    {
        auto s = make (4.0, [] (double) { return 0.0f; });
        auto phase = 0.0;
        std::array<std::array<double, 2>, 3> state {};
        const std::array<double, 3> f { 600.0, 1300.0, 2700.0 }, w { 80.0, 110.0, 160.0 };
        for (int i = 0; i < s->audio.getNumSamples(); ++i)
        {
            const auto t = i / rate, word = std::fmod (t, 0.8);
            phase += ratio * 160.0 * (1.0 + 0.02 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * t) + 0.12 * std::sin (1.7 * t)) / rate;
            phase -= std::floor (phase);
            const auto open = phase < 0.6 ? std::pow (std::sin (juce::MathConstants<double>::pi * phase / 0.6), 2.0) * (phase < 0.4 ? 1.0 : (0.6 - phase) / 0.2) : 0.0;
            auto x = 0.0;
            for (size_t k = 0; k < 3; ++k)
            {
                const auto r = std::exp (-juce::MathConstants<double>::pi * w[k] * ratio / rate), c = 2.0 * r * std::cos (2.0 * juce::MathConstants<double>::pi * f[k] * ratio / rate);
                const auto y = (1.0 - r) * open + c * state[k][0] - r * r * state[k][1];
                state[k] = { y, state[k][0] };
                x += y;
            }
            s->audio.setSample (0, i, (float) (0.5 * x * juce::jlimit (0.0, 1.0, juce::jmin (word / 0.01, (0.65 - word) / 0.05))));
        }
        return s;
    }

    // How unlike two spectra are, in dB, over every moment that's loud enough. The first one's can be read at frequencies divided by the ratio.
    static double compare (const SampleData& a, const SampleData& b, int order, double ratio, int smooth)
    {
        const auto size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> x ((size_t) size * 2), y ((size_t) size * 2), w ((size_t) size);
        for (int i = 0; i < size; ++i)
            w[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        const auto read = [&] (const SampleData& s, int at, std::vector<float>& to)
        {
            std::fill (to.begin(), to.end(), 0.0f);
            for (int i = 0; i < size; ++i)
                if (juce::isPositiveAndBelow (at + i, s.audio.getNumSamples()))
                    to[(size_t) i] = s.audio.getSample (0, at + i) * w[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (to.data(), true);
        };
        auto sum = 0.0, count = 0.0;
        const auto length = juce::jmin (a.audio.getNumSamples(), b.audio.getNumSamples());
        const auto step = juce::jmax (size / 2, length / 1500);
        auto loudest = 0.0f;
        for (int at = 0; at < length - size; at += step)
            loudest = juce::jmax (loudest, a.audio.getRMSLevel (0, at, size));
        for (int at = 0; at < length - size; at += step)
        {
            if (a.audio.getRMSLevel (0, at, size) < loudest * 0.05f)
                continue;
            read (a, at, x);
            read (b, at, y);
            const auto top = *std::max_element (x.begin(), x.begin() + size / 2) * 0.002f;
            const auto last = (int) (juce::jmin (1.0, 10000.0 / (0.5 * a.rate), ratio * 0.95) * size / 2);
            for (int k = 2; k + smooth < last; k += juce::jmax (1, smooth))
            {
                auto p = 0.0f, q = 0.0f;
                for (int j = 0; j < juce::jmax (1, smooth); ++j)
                {
                    const auto place = (k + j) / ratio;
                    p += juce::square (juce::jmax (top, interpolate (x.data(), size / 2, juce::jmin (place, size * 0.5 - 1.0))));
                    q += juce::square (juce::jmax (top, y[(size_t) (k + j)]));
                }
                sum += std::abs (10.0 * std::log10 (p / q));
                ++count;
            }
        }
        return sum / juce::jmax (1.0, count);
    }

    static int run (int argc, char** argv)
    {
        const auto shift = [] (const SampleData& s, double ratio, int how)
        {
            const auto longer = stretch (s, 1.0 / ratio, {}, how == 1 ? Material::voice : how == 2 ? Material::music : Material::unknown);
            return resample (*longer, ratio);
        };
        const char* ways[] { nullptr, "voice ", "music ", "chosen" };
        for (const auto semitones : { -7.0, -3.0, 3.0, 7.0, 12.0 })
        {
            const auto ratio = std::exp2 (semitones / 12.0);
            for (const auto isVoice : { true, false })
            {
                const auto from = isVoice ? voice (1.0) : chords (1.0), truth = isVoice ? voice (ratio) : chords (ratio);
                for (int how = 1; how < 4; ++how)
                {
                    const auto made = shift (*from, ratio, how);
                    std::cout << (isVoice ? "voice  " : "chords ") << semitones << " st, " << ways[how] << ": tone " << juce::String (compare (*truth, *made, 12, 1.0, 0), 2)
                              << " dB off, texture " << juce::String (compare (*truth, *made, 8, 1.0, 3), 2) << " dB off" << std::endl;
                }
            }
        }
        for (int i = 2; i < argc; ++i)
        {
            juce::String error;
            const auto raw = loadSample (juce::String::fromUTF8 (argv[i]), error, 15.0);
            if (raw == nullptr || raw->audio.getMagnitude (0, raw->audio.getNumSamples()) < 0.01f)
                continue;
            std::cout << raw->name << ", " << raw->getSeconds() << " s" << std::endl;
            for (const auto semitones : { -4.0, 4.0 })
                for (int how = 1; how < 4; ++how)
                {
                    const auto ratio = std::exp2 (semitones / 12.0), start = juce::Time::getMillisecondCounterHiRes();
                    const auto made = shift (*raw, ratio, how);
                    const auto took = juce::Time::getMillisecondCounterHiRes() - start;
                    std::cout << "  " << semitones << " st, " << ways[how] << ": tone " << juce::String (compare (*raw, *made, 11, ratio, 0), 2) << ", texture " << juce::String (compare (*raw, *made, 9, ratio, 4), 2) << ", " << juce::roundToInt (took) << " ms" << std::endl;
                }
        }
        return 0;
    }
};

// Plays a raw stereo float file through one effect: --play ott in.raw out.raw 48000 depth=50 time=20
static int playThrough (int argc, char** argv)
{
    using namespace deadbeat;
    const auto type = EffectInfo::fromKey (argv[2]);
    juce::MemoryBlock data;
    if (! type || ! juce::File (juce::String (argv[3])).loadFileAsData (data))
        return 1;
    EffectSettings settings (*type);
    for (int i = 6; i < argc; ++i)
    {
        const juce::String change (argv[i]);
        const auto& params = EffectInfo::get (*type).params;
        for (size_t p = 0; p < params.size(); ++p)
            if (change.upToFirstOccurrenceOf ("=", false, false) == params[p].key)
                settings.values[p] = change.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
    }
    auto effect = Effect::create (*type, juce::String (argv[5]).getDoubleValue());
    auto* x = static_cast<float*> (data.getData());
    const auto n = (int) (data.getSize() / 8);
    std::array<float, 256> l, r;
    for (int at = 0; at + 256 <= n; at += 256)
    {
        for (int i = 0; i < 256; ++i) { l[(size_t) i] = x[2 * (at + i)]; r[(size_t) i] = x[2 * (at + i) + 1]; }
        effect->process (l.data(), r.data(), 256, settings.values, true, 120.0);
        for (int i = 0; i < 256; ++i) { x[2 * (at + i)] = l[(size_t) i]; x[2 * (at + i) + 1] = r[(size_t) i]; }
    }
    return juce::File (juce::String (argv[4])).replaceWithData (data.getData(), data.getSize()) ? 0 : 1;
}

int main (int argc, char** argv)
{
    if (argc > 1 && juce::String (argv[1]) == "--pitch")
        return PitchCheck::run (argc, argv);
    if (argc > 5 && juce::String (argv[1]) == "--play")
        return playThrough (argc, argv);

    if (argc > 2 && juce::String (argv[1]) == "--treat")
        return tryTreatments (juce::String::fromUTF8 (argv[2]));

    if (argc > 1 && juce::String (argv[1]) == "--drums")
    {
        const std::atomic<bool> never { false };
        const auto library = SampleLibrary::scan (juce::File (DEADBEAT_ASSETS).getSiblingFile (SampleLibrary::bundledName), never);
        for (const auto* name : { "Kick 2", "Snare 3", "Clap 4", "Hat 5", "Open hat 2", "Perc 1" })
        {
            const auto found = std::find_if (library->sounds.begin(), library->sounds.end(), [&] (const SampleLibrary::Sound& s) { return s.title.equalsIgnoreCase (name); });
            std::cout << name << ": " << (found != library->sounds.end() ? juce::File (found->path).getFileName() : juce::String ("NOT THERE")) << std::endl;
        }
        return 0;
    }

    if (argc > 1 && juce::String (argv[1]) == "--bench")
        return bench() + benchSynth();
    if (argc > 3 && juce::String (argv[1]) == "--shapers")
        return measureShaperPresets (juce::String (argv[2]).getIntValue(), juce::String (argv[3]).getIntValue());
    if (argc > 2 && juce::String (argv[1]) == "--train")
        return assistant::Trainer().run (juce::File (juce::String (argv[2])), argc > 3 ? juce::String (argv[3]).getIntValue() : 500000);
    if (argc > 1 && juce::String (argv[1]) == "--presets")
        return measurePresets();

    if (argc > 3 && juce::String (argv[1]) == "--decode")
        return decode (argv[2], juce::File (argv[3]));

    if (argc > 5 && juce::String (argv[1]) == "--latency")
        return measureLatency (argv[2], argv[3], argv[4], juce::String (argv[5]).getIntValue());

    if (argc > 3 && juce::String (argv[1]) == "--load")
        return measureLoad (juce::File (argv[2]), juce::String (argv[3]).getIntValue(), argc > 4 ? juce::String (argv[4]).getDoubleValue() : 48000.0,
                            argc > 5 ? juce::File (argv[5]) : juce::File(), argc > 6 ? juce::File (argv[6]) : juce::File(), argc <= 7);

    if (argc > 3 && juce::String (argv[1]) == "--modes")
        return tryModes (argv[2], argv[3], argc > 4);

    if (argc > 3 && juce::String (argv[1]) == "--names")
        return listNames (juce::File (juce::String (argv[2])), juce::File (juce::String (argv[3])));

    if (argc > 2 && juce::String (argv[1]) == "--library")
        return checkLibrary (juce::File (argv[2]));

    // Brings wavetables in just as the app does: --tables folder files...
    if (argc > 3 && juce::String (argv[1]) == "--tables")
    {
        juce::Array<juce::File> files;
        for (int i = 3; i < argc; ++i)
            files.add (juce::File (juce::String::fromUTF8 (argv[i])));
        auto& store = TableStore::get();
        store.setFolder (juce::File (argv[2]));
        const auto added = store.add (files);
        std::cout << added.names.size() << " added, " << added.alreadyHere << " already there" << std::endl;
        for (const auto& p : added.problems)
            std::cout << "  " << p << std::endl;
        for (const auto& name : store.findNames())
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto table = store.load (name);
            std::cout << name << ": " << (table != nullptr ? juce::String (table->getNumFrames()) + " frames, read in " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms" : juce::String ("WON'T LOAD")) << std::endl;
        }
        return 0;
    }

    if (argc > 1 && juce::String (argv[1]) == "--probe")
        return probe (argc > 2 ? argv[2] : "");

    ConsoleRunner runner;
    runner.setAssertOnFailure (false);
    // --only "Synth" runs one group, so several can run at once
    if (argc > 2 && juce::String (argv[1]) == "--only")
    {
        juce::Array<juce::UnitTest*> chosen;
        for (auto* test : juce::UnitTest::getAllTests())
            if (test->getName() == argv[2])
                chosen.add (test);
        runner.runTests (chosen);
    }
    else
        runner.runAllTests();

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "All tests passed" : "FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
