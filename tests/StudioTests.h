#pragma once

#include "engine/Export.h"
#include "engine/FastAudio.h"
#include "engine/StreamMirror.h"

namespace deadbeat
{

// Recording, sound files, automation, keyboards, the stream mirror and exporting.
struct StudioTests final : juce::UnitTest
{
    StudioTests() : UnitTest ("Studio") {}

    static SamplePtr makeSound (int length, double rate = 48000.0, int channels = 1)
    {
        auto s = std::make_shared<SampleData>();
        s->path = "made";
        s->rate = rate;
        s->audio.setSize (channels, length);
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < length; ++i)
                s->audio.setSample (c, i, (c == 0 ? 0.4f : 0.2f) * (float) std::sin (0.05 * i * (c + 1)));
        return s;
    }

    // 120 bpm at 48 kHz, so a step is 6000 samples. No effects.
    struct Rig
    {
        Engine engine;
        Song song;
        SamplePtr sound;
        std::vector<float> l, r;

        Rig()
        {
            song.add (*song.addTrack (Pattern::Kind::notes));
            engine.metronomeOn = false;
            engine.transport.setTempo (120.0);
            engine.setMixer ({});
            engine.prepare (48000.0);
        }

        Pattern& addSound (SamplePtr s, int start, int length, int offset = 0)
        {
            sound = s;
            auto& p = song.add (*song.addTrack (Pattern::Kind::audio));
            p.audio.path = "made";
            p.audio.seconds = s->getSeconds();
            place (p.id, start, length, offset);
            return p;
        }

        void place (std::uint32_t pattern, int start, int length, int offset = 0)
        {
            const auto kind = song.find (pattern)->kind;
            const auto track = std::find_if (song.tracks.rbegin(), song.tracks.rend(), [=] (const Track& t) { return t.kind == kind; });
            song.place (pattern, track->id, start, length).offset = offset;
        }

        void update()    { engine.setSong (SongPlan::forSong (song, [this] (const AudioFile&) { return sound; })); }

        void run (int samples, int block = 480, const float* const* inputs = nullptr, int numInputs = 0)
        {
            l.assign ((size_t) samples, 0.0f);
            r = l;
            for (int at = 0; at < samples; at += block)
            {
                float* outs[] { l.data() + at, r.data() + at };
                const float* ins[2] {};
                for (int c = 0; c < numInputs; ++c)
                    ins[c] = inputs[c] + at;
                engine.render (ins, numInputs, outs, 2, juce::jmin (block, samples - at));
            }
        }
    };

    void runTest() override
    {
        beginTest ("A clip can play through another track's mixer channel, and goes home if that track is removed");
        {
            Rig rig;
            auto& home = rig.addSound (makeSound (48000), 0, 8);
            const auto id = home.id;
            const auto second = rig.song.addTrack (Pattern::Kind::audio)->id;
            const auto channel = tracks::getChannel (*rig.song.findTrack (second));
            auto settings = MixerSettings();
            settings.tracks[(size_t) channel].gainDb = -6.0;
            settings.tracks[(size_t) tracks::firstAudio].mute = true;                    // its own, which no longer matters
            rig.engine.setMixer (settings);
            rig.engine.hearInput = false;
            const auto peak = [&] { rig.update(); rig.engine.transport.stop(); rig.run (4800); rig.engine.transport.play(); rig.run (9600); return juce::FloatVectorOperations::findMaximum (rig.l.data() + 4800, 4800); };
            expectEquals (peak(), 0.0f);
            rig.song.find (id)->audio.channel = channel;
            expectWithinAbsoluteError (peak(), 0.2f, 0.01f);

            // Saved by name
            Project p, loaded;
            p.song = rig.song;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            const auto sounds = [] (const Song& s) { return std::find_if (s.patterns.begin(), s.patterns.end(), [] (const Pattern& each) { return each.kind == Pattern::Kind::audio; })->audio.channel; };
            expectEquals (sounds (loaded.song), channel);
            expect (Project::fromJson (p.toJson().replace ("\"channel\": \"audio2\"", "\"channel\": \"master\""), loaded).wasOk());
            expectEquals (sounds (loaded.song), -1);

            rig.song.removeTrack (second);
            expectEquals (rig.song.find (id)->audio.channel, -1);
        }

        beginTest ("Takes that overlap get a line each, on the same mixer channel");
        {
            Project p;
            const auto vocal = p.addTrack (Pattern::Kind::audio)->id;
            const auto channel = tracks::getChannel (*p.song.findTrack (vocal));
            p.mixer.tracks[(size_t) channel].effects.push_back (EffectSettings (EffectType::autoTune));
            const auto record = [&] (int start)
            {
                const auto line = p.song.getLine (vocal, start, 16)->id;
                auto& take = p.song.add (*p.song.findTrack (line));
                take.audio.path = "take";
                p.song.place (take.id, line, start, 16);
                return line;
            };
            expect (record (0) == vocal && record (16) == vocal);
            const auto second = record (8), third = record (8);
            expect (second != vocal && third != vocal && second != third && record (40) == vocal);
            for (const auto line : { second, third })
                expectEquals (tracks::getChannel (*p.song.findTrack (line)), channel);

            Project loaded;
            expect (Project::fromJson (p.toJson(), loaded).wasOk());
            expectEquals (loaded.toJson(), p.toJson());
            expectEquals ((int) std::count_if (loaded.song.tracks.begin(), loaded.song.tracks.end(), [&] (const Track& t) { return tracks::getChannel (t) == channel; }), 3);

            p.removeTrack (vocal);
            expectEquals ((int) p.mixer.tracks[(size_t) channel].effects.size(), 1);
            p.removeTrack (second);
            p.removeTrack (third);
            expect (p.mixer.tracks[(size_t) channel].effects.empty());
        }

        beginTest ("A sound file plays exactly where its clip is, and stops with it");
        {
            Rig rig;
            const auto sound = makeSound (40000);
            const auto& p = rig.addSound (sound, 4, 4);
            rig.update();
            rig.engine.transport.play();
            rig.run (70000, 479);
            const auto* data = sound->audio.getReadPointer (0);
            float before = 0.0f, worst = 0.0f, after = 0.0f;
            for (int i = 0; i < 24000; ++i)
                before = juce::jmax (before, std::abs (rig.l[(size_t) i]));
            for (int i = 0; i < 23000; ++i)
                worst = juce::jmax (worst, std::abs (rig.l[(size_t) (24000 + i)] - data[i]));
            for (int i = 48300; i < 70000; ++i)
                after = juce::jmax (after, std::abs (rig.l[(size_t) i]));
            expect (before == 0.0f && after == 0.0f && worst < 1.0e-6f, juce::String (worst));

            // Jumping into the middle lands in the right place
            rig.engine.transport.seek (1.5);
            rig.run (6000);
            for (int i = 400; i < 6000; ++i)
                expectWithinAbsoluteError (rig.l[(size_t) i], data[12000 + i], 1.0e-6f);
            expect (rig.song.find (p.id)->getLength (120.0) == 7 && rig.song.find (p.id)->getLength (60.0) == 4);
        }

        beginTest ("Skip, splitting, volume, tracks and one side only");
        {
            Rig rig;
            const auto sound = makeSound (96000, 48000.0, 2);
            auto& p = rig.addSound (sound, 0, 4, 2);
            p.audio.skip = 0.01;
            p.audio.gainDb = -6.0206;
            rig.song.tracks.back().slot = 2;
            p.audio.side = 2;
            rig.update();
            rig.engine.transport.play();
            rig.run (12000);
            const auto* data = sound->audio.getReadPointer (1);
            for (int i = 400; i < 12000; ++i)
            {
                expectWithinAbsoluteError (rig.l[(size_t) i], 0.5f * data[12480 + i], 1.0e-5f);
                expect (rig.l[(size_t) i] == rig.r[(size_t) i]);
            }
            expect (rig.engine.takeTrackPeak (tracks::firstAudio + 2) > 0.05f && rig.engine.takeTrackPeak (tracks::firstAudio) == 0.0f);

            // A different sample rate still plays at the right speed
            Rig other;
            other.addSound (makeSound (44100, 44100.0), 0, 16);
            other.update();
            other.engine.transport.play();
            other.run (48000);
            for (int i = 1000; i < 40000; i += 777)
                expectWithinAbsoluteError (other.l[(size_t) i], 0.4f * (float) std::sin (0.05 * i * 44100.0 / 48000.0), 0.001f);
        }

        beginTest ("Automation moves faders, effects and synths, holds, and lets go");
        {
            Rig rig;
            rig.addSound (makeSound (48000 * 10), 0, 80);
            for (int i = 0; i < 48000 * 10; ++i)
                const_cast<juce::AudioBuffer<float>&> (rig.sound->audio).setSample (0, i, 0.25f);

            auto& fall = rig.song.add (*rig.song.addTrack (Pattern::Kind::automation));
            fall.bars = 1;
            fall.target = { Target::What::volume, tracks::firstAudio };
            fall.curve.smooth = false;
            fall.curve.points = { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
            rig.place (fall.id, 16, 16);
            rig.update();
            rig.engine.transport.play();
            const auto level = [&rig] (int step) { return (double) rig.l[(size_t) (step * 6000 + 5000)]; };
            rig.run (48 * 6000);
            expectWithinAbsoluteError (level (10), 0.25, 1.0e-4);                                  // the fader's own level at first
            expectWithinAbsoluteError (level (17), 0.25 * juce::Decibels::decibelsToGain (TrackSettings::toDb (1.0f - 11.0f / 96.0f)), 0.02);
            expect (level (24) < level (20) && level (20) < level (17));
            expect (level (40) == 0.0, "holds the last value");
            rig.engine.transport.pause();
            rig.run (4800);

            // The effect's own knob comes back when the song stops
            const auto plan = SongPlan::forSong (rig.song);
            const auto& move = plan->moves.front();
            expect (plan->getValue (move, 3.0) == -1.0f && plan->getValue (move, 16.0) == 1.0f && plan->getValue (move, 32.0) == 0.0f && plan->getValue (move, 500.0) == 0.0f);

            MixerSettings mixer;
            mixer.tracks[tracks::firstAudio].effects.push_back (EffectSettings (EffectType::clipper, { { 2, 0.0f } }));
            rig.engine.setMixer (mixer);
            auto& clip = *rig.song.find (fall.id);
            clip.target = { Target::What::effect, tracks::firstAudio, mixer.tracks[tracks::firstAudio].effects[0].id, 1 };   // its ceiling
            rig.update();
            rig.engine.transport.seek (0.0);
            rig.engine.transport.play();
            rig.run (48 * 6000);
            expectWithinAbsoluteError (level (10), 0.25 * 1.9953, 0.01);
            expectWithinAbsoluteError (level (40), juce::Decibels::decibelsToGain (-24.0), 0.01);

            clip.target = { Target::What::synth, 0, 0, param::macros };
            rig.update();
            rig.engine.setSynth (0, SynthPatch());
            rig.engine.transport.seek (4.0);
            rig.engine.holdKey (0, 60, 100);
            rig.run (8 * 6000);
            expectWithinAbsoluteError (rig.engine.getSynthScope (0).values[param::macros].load(), 0.5f, 0.03f);
        }

        beginTest ("Recording counts in a bar, then captures from the exact sample the song starts");
        {
            const auto file = juce::File::createTempFile (".wav");
            Rig rig;
            rig.addSound (makeSound (90000), 8, 14);
            rig.update();
            juce::String error;
            const auto recording = Recording::create (file, 48000.0, 2, error);
            expect (recording != nullptr, error);
            rig.engine.startRecording (recording, 2.0, true);

            std::vector<float> in (240000), silent (240000);
            for (size_t i = 0; i < in.size(); ++i)
                in[i] = (float) i / 300000.0f;
            const float* ins[] { in.data(), silent.data() };
            rig.run (240000, 441, ins, 2);
            expect (rig.engine.isRecording() && rig.engine.getCountIn() == 0);

            // Four clicks a beat apart, though the metronome is off. The song itself starts at beat 2, after 96000 samples.
            for (int beat = 0; beat < 4; ++beat)
            {
                float click = 0.0f, gap = 0.0f;
                for (int i = 0; i < 200; ++i)
                {
                    click = juce::jmax (click, std::abs (rig.l[(size_t) (beat * 24000 + i)]));
                    gap = juce::jmax (gap, std::abs (rig.l[(size_t) (beat * 24000 + 20000 + i)]));
                }
                expect (click > 0.1f && gap < 0.001f);
            }
            for (int i = 0; i < 1000; ++i)
                expectWithinAbsoluteError (rig.l[(size_t) (96000 + i)], rig.sound->audio.getSample (0, i), 0.0005f);

            rig.engine.stopRecording();
            rig.run (480);
            expect (! rig.engine.isRecording() && ! rig.engine.transport.isPlaying());
            recording->finish();
            expect (recording->getOnlySide() == 1 && ! recording->hasLostSound());
            const auto saved = loadSample (file.getFullPathName(), error);
            expect (saved != nullptr && saved->audio.getNumChannels() == 2, error);
            if (saved != nullptr)
            {
                expectEquals (saved->audio.getNumSamples(), 240000 - 96000);
                expectWithinAbsoluteError (saved->audio.getSample (0, 0), in[96000], 1.0e-5f);
                expectWithinAbsoluteError (saved->audio.getSample (0, 50000), in[146000], 1.0e-5f);
            }
            file.deleteFile();
        }

        beginTest ("Measuring latency finds the true delay, through noise and echoes, and says so when it can't");
        {
            struct Room { double rate; int delay; float level, noise, echo; int side; bool found; };
            for (const auto& room : { Room { 48000.0, 1123, 1.0f, 0.0f, 0.0f, 0, true }, Room { 44100.0, 257, 0.05f, 0.004f, 0.8f, 1, true }, Room { 48000.0, 9000, -0.3f, 0.01f, 1.2f, 2, true },
                                      Room { 96000.0, 40000, 0.2f, 0.01f, 0.5f, 0, true }, Room { 48000.0, 34000, 1.0f, 0.001f, 0.0f, 0, false }, Room { 48000.0, 1000, 0.0f, 0.05f, 0.0f, 0, false } })
            {
                Engine engine;
                engine.prepare (room.rate);
                engine.inputSide = room.side;
                engine.hearInput = true;                                       // which would howl if the test let it through
                const auto test = std::make_shared<LatencyTest> (room.rate);
                engine.setLatencyTest (test);

                juce::Random random (7);
                std::vector<float> line ((size_t) (room.rate * 8.0));          // everything that comes out, as the mic will hear it
                size_t at = 0;
                auto loudest = 0.0f;
                for (int block = 0; ! test->isDone() && block < 5000; ++block)
                {
                    const auto size = (size_t) std::array<int, 3> { 480, 64, 1024 }[(size_t) block % 3];
                    if (at + size > line.size())
                        break;
                    std::vector<float> in (size), silent (size), l (size), r (size);
                    for (size_t i = 0; i < size; ++i)
                    {
                        const auto heard = [&] (size_t late) { return at + i >= late ? line[at + i - late] : 0.0f; };
                        in[i] = room.level * (heard ((size_t) room.delay) + room.echo * heard ((size_t) (room.delay + (int) (0.004 * room.rate)))) + room.noise * (random.nextFloat() * 2.0f - 1.0f);
                    }
                    const float* ins[] { room.side == 2 ? silent.data() : in.data(), room.side == 1 ? silent.data() : in.data() };
                    float* outs[] { l.data(), r.data() };
                    engine.render (ins, 2, outs, 2, (int) size);
                    std::copy (l.begin(), l.end(), line.begin() + (std::ptrdiff_t) at);
                    expect (l == r);
                    loudest = juce::jmax (loudest, juce::FloatVectorOperations::findMaximum (l.data(), (int) size));
                    at += size;
                }
                const auto delay = test->findDelay();
                expect (test->isDone() && loudest > 0.2f && loudest < 0.4f);
                expect (delay.has_value() == room.found, "at " + juce::String (room.delay));
                if (delay && room.found)
                    expect (std::abs (*delay - room.delay) <= 3, juce::String (*delay) + " instead of " + juce::String (room.delay));
                logMessage ("    " + juce::String (room.delay) + " samples late: measured " + (delay ? juce::String (*delay) : juce::String ("nothing")));
            }

            // It stops whatever was playing, and everything works again afterwards
            Engine engine;
            engine.prepare (48000.0);
            engine.setLatencyTest (std::make_shared<LatencyTest> (48000.0));
            std::vector<float> l (480), r (480);
            float* outs[] { l.data(), r.data() };
            for (int i = 0; i < 20; ++i)
                engine.render (nullptr, 0, outs, 2, 480);
            engine.setLatencyTest (nullptr);
            engine.transport.play();
            auto peak = 0.0f;
            for (int i = 0; i < 20; ++i)
            {
                engine.render (nullptr, 0, outs, 2, 480);
                peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (l.data(), 480));
            }
            expect (peak > 0.05f, "the metronome plays again");
            engine.collectGarbage();
        }

        beginTest ("A mic on its own clock comes through whole, and close behind");
        {
            struct Mic { double in, true_, out; int packet, block; };
            for (const auto& mic : { Mic { 44100.0, 44100.0 * 1.0002, 48000.0, 132, 128 }, Mic { 48000.0, 48000.0 * 0.9998, 48000.0, 480, 128 },
                                     Mic { 48000.0, 48000.0, 48000.0, 144, 480 }, Mic { 96000.0, 96010.0, 48000.0, 288, 160 } })
            {
                ClockBridge bridge;
                bridge.prepare (1, mic.in, mic.out);
                const auto hz = 1000.0;
                std::int64_t sung = 0;
                std::vector<float> packet ((size_t) mic.packet), block ((size_t) mic.block), heard;
                auto oldest = 0.0;
                const auto blocks = (int) (20.0 * mic.out / mic.block);
                for (int b = 0; b < blocks; ++b)
                {
                    const auto now = b * mic.block / mic.out;                       // by the headphones' clock
                    while ((double) (sung + mic.packet) / mic.true_ <= now)
                    {
                        for (auto& x : packet)
                            x = (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * hz / mic.true_ * (double) sung++));
                        const float* from[] { packet.data() };
                        bridge.write (from, mic.packet);
                    }
                    const auto age = now - bridge.getPlace() / mic.true_;
                    float* to[] { block.data() };
                    bridge.read (to, mic.block);
                    if (now > 10.0)
                    {
                        oldest = juce::jmax (oldest, age);
                        heard.insert (heard.end(), block.begin(), block.end());
                    }
                }
                // How far it is from a pure tone: a sine is always the same multiple of its neighbours
                const auto turn = 2.0 * std::cos (juce::MathConstants<double>::twoPi * hz / mic.out);
                auto wrong = 0.0;
                for (size_t i = 1; i + 1 < heard.size(); ++i)
                    wrong = juce::jmax (wrong, std::abs (heard[i - 1] + heard[i + 1] - turn * heard[i]));
                const auto limit = mic.packet / mic.in + mic.block / mic.out + 0.004;
                logMessage ("    " + juce::String (mic.in) + " in lumps of " + juce::String (mic.packet) + ": " + juce::String (oldest * 1000.0, 1) + " ms behind, " + juce::String (wrong, 5) + " off");
                expectEquals (bridge.getDropouts(), 0);
                expect (oldest < limit, juce::String (oldest * 1000.0) + " ms");
                expect (wrong < 0.002, juce::String (wrong));
            }

            // The devices FlexASIO was told to use
            const juce::String flex ("backend = \"Windows WASAPI\"\nbufferSizeSamples = 32\n[input]\ndevice = \"Microphone (Blue Snowball)\"\r\n[output]\n  device='Headphones (High Definition Audio Device)'  # mine\n");
            expectEquals (findFlexAsioDevice (flex, true), juce::String ("Microphone (Blue Snowball)"));
            expectEquals (findFlexAsioDevice (flex, false), juce::String ("Headphones (High Definition Audio Device)"));
            expect (findFlexAsioDevice ("[output]\nchannels = 2\n", false).isEmpty() && findFlexAsioDevice ({}, true).isEmpty());

            // An interface's own driver is found by its name, but not one left behind by something that isn't plugged in
            const juce::StringArray drivers { "ASIO4ALL v2", "BEHRINGER USB AUDIO", "FL Studio ASIO", "FlexASIO", "Focusrite USB ASIO", "Komplete Audio ASIO Driver", "M-Audio AIR 192 6 ASIO", "MOTU M Series", "Realtek ASIO",
                                              "SSL USB Audio ASIO Driver", "Traktor Audio 2 MK2", "UMC ASIO Driver", "Voicemeeter Virtual ASIO", "Yamaha Steinberg USB ASIO" };
            for (const auto& [mic, speakers, driver] : std::vector<std::array<const char*, 3>> {
                     { "Analogue 1 + 2 (Focusrite USB Audio)", "Speakers (Focusrite USB Audio)", "Focusrite USB ASIO" }, { "Microphone (Scarlett 2i2 USB)", "Speakers (Realtek(R) Audio)", "Focusrite USB ASIO" },
                     { "IN 1-2 (UMC204HD 192k)", "OUT 1-2 (UMC204HD 192k)", "UMC ASIO Driver" }, { "Line In (Komplete Audio 6)", "Speakers (Komplete Audio 6)", "Komplete Audio ASIO Driver" }, { "Line (M-Audio AIR 192 6)", "", "M-Audio AIR 192 6 ASIO" },
                     { "Line (Steinberg UR22mkII)", "", "Yamaha Steinberg USB ASIO" }, { "SSL 2 USB Audio Device", "", "SSL USB Audio ASIO Driver" }, { "In 1-2 (MOTU M Series)", "", "MOTU M Series" }, { "Microphone (BEHRINGER USB AUDIO)", "", "BEHRINGER USB AUDIO" },
                     { "Microphone (Blue Snowball)", "Headphones (High Definition Audio Device)", "" }, { "Microphone (USB Audio Device)", "Speakers (USB Audio Device)", "" }, { "Microphone Array (Realtek(R) Audio)", "Speakers (Realtek(R) Audio)", "" },
                     { "CABLE Output (VB-Audio Virtual Cable)", "CABLE Input (VB-Audio Virtual Cable)", "" }, { "", "", "" } })
                expectEquals (findInterfaceDriver (drivers, { mic, speakers }), juce::String (driver), mic);
            expect (findInterfaceDriver ({}, { "Focusrite USB Audio" }).isEmpty());
            for (const auto& [sizes, quick] : std::vector<std::pair<juce::Array<int>, int>> { { { 32, 64, 128, 256, 512, 1024 }, 128 }, { { 1024, 512, 256, 192, 64 }, 192 }, { { 16, 32, 48, 64, 96 }, 96 }, { { 512 }, 512 }, { {}, 0 } })
                expectEquals (findQuickBuffer (sizes), quick);

            // When the mic stalls it goes quiet, then picks up again
            ClockBridge bridge;
            bridge.prepare (1, 48000.0, 48000.0);
            std::vector<float> one (480, 0.5f), out (128);
            const float* from[] { one.data() };
            float* to[] { out.data() };
            const auto run = [&] (int packets) { for (int i = 0; i < packets; ++i) { bridge.write (from, 480); for (int b = 0; b < (i % 4 == 3 ? 3 : 4); ++b) bridge.read (to, 128); } };
            run (200);
            expectWithinAbsoluteError (out[127], 0.5f, 0.001f);
            for (int i = 0; i < 100; ++i)
                bridge.read (to, 128);
            expectEquals (out[127], 0.0f);
            run (400);
            expectWithinAbsoluteError (out[127], 0.5f, 0.001f);
        }

        beginTest ("You hear yourself without waiting for the song's effects, at the track's volume");
        {
            Engine engine;
            engine.prepare (48000.0);
            engine.metronomeOn = false;
            engine.hearInput = true;
            engine.inputTrack = tracks::firstAudio + 1;
            auto settings = MixerSettings::starter();
            settings.tracks[tracks::firstAudio].effects.push_back (EffectSettings (EffectType::autoTune));      // on another track
            settings.tracks[tracks::firstAudio + 1].effects.push_back (EffectSettings (EffectType::eq));
            settings.tracks[tracks::firstAudio + 1].gainDb = -6.0;
            engine.setMixer (settings);

            std::vector<float> in (128), l (128), r (128), all;
            const float* ins[] { in.data() };
            float* outs[] { l.data(), r.data() };
            const auto run = [&] (int blocks, std::function<float (int)> sing)
            {
                all.clear();
                for (int b = 0; b < blocks; ++b)
                {
                    for (int i = 0; i < 128; ++i)
                        in[(size_t) i] = sing (b * 128 + i);
                    engine.render (ins, 1, outs, 2, 128);
                    all.insert (all.end(), l.begin(), l.end());
                }
            };
            run (40, [] (int) { return 0.0f; });
            run (20, [] (int i) { return i == 300 ? 0.5f : 0.0f; });
            const auto loudest = (int) (std::max_element (all.begin(), all.end()) - all.begin());
            expect (engine.getLatency() > 960, "the song waits for Auto-tune");
            expectEquals (engine.getLiveLatency(), 0);
            expectEquals (loudest, 300);
            expectWithinAbsoluteError (all[300], 0.25f, 0.01f);

            // Its own Auto-tune is the quick kind
            settings.tracks[tracks::firstAudio + 1].effects.push_back (EffectSettings (EffectType::autoTune));
            engine.setMixer (settings);
            run (10, [] (int) { return 0.0f; });
            expect (engine.getLiveLatency() > 0 && engine.getLiveLatency() <= 240);

            // Off, it takes no time. Muted, there's nothing.
            settings.tracks[tracks::firstAudio + 1].effects.back().on = false;
            engine.setMixer (settings);
            run (100, [] (int) { return 0.0f; });
            expectEquals (engine.getLiveLatency(), 0);
            settings.tracks[tracks::firstAudio + 1].mute = true;
            engine.setMixer (settings);
            run (100, [] (int) { return 0.5f; });
            expectEquals (all.back(), 0.0f);

            // Too loud is turned down, not clipped flat
            settings.tracks[tracks::firstAudio + 1].mute = false;
            settings.tracks[tracks::firstAudio + 1].gainDb = 6.0;
            engine.setMixer (settings);
            run (300, [] (int i) { return 0.9f * (float) std::sin (0.02 * i); });
            const auto top = juce::FloatVectorOperations::findMaximum (all.data() + 19200, (int) all.size() - 19200);
            expect (top > 0.7f && top <= 0.981f, juce::String (top));
            auto flat = 0;
            for (size_t i = 19201; i < all.size(); ++i)
                flat += std::abs (all[i]) > 0.95f && all[i] == all[i - 1];
            expect (flat < ((int) all.size() - 19200) / 20, juce::String (flat));       // clipping would leave most of it flat

            // Stop hearing yourself, and the song isn't left turned down
            engine.hearInput = false;
            run (400, [] (int) { return 0.9f; });
            expectEquals (all.back(), 0.0f);
            engine.collectGarbage();
        }

        beginTest ("A song doesn't loop while recording");
        {
            Rig rig;
            rig.place (rig.song.patterns[0].id, 0, 16);
            rig.update();
            juce::String error;
            const auto file = juce::File::createTempFile (".wav");
            const auto recording = Recording::create (file, 48000.0, 1, error);
            rig.engine.startRecording (recording, 0.0, false);
            rig.run (48000 * 3);
            expectWithinAbsoluteError (rig.engine.transport.getBeat(), 6.0, 0.001);
            rig.engine.stopRecording();
            recording->finish();
            file.deleteFile();
        }

        beginTest ("MIDI keys: chords, taps, the pedal and the wheels");
        {
            Rig rig;
            rig.engine.setSynth (3, SynthPatch());
            using T = KeyEvent::Type;
            const auto held = [&rig] (int pitch) { return ((rig.engine.getSynthScope (3).held[(size_t) (pitch / 64)] >> (pitch % 64)) & 1) != 0; };
            rig.engine.press ({ T::down, 3, 60, 100.0f });
            rig.engine.press ({ T::down, 3, 64, 80.0f });
            rig.run (4800);
            expect (held (60) && held (64) && rig.engine.takeTrackPeak (tracks::firstSynth + 3) > 0.02f);
            rig.engine.press ({ T::up, 3, 60 });
            rig.run (480);
            expect (! held (60) && held (64));
            rig.engine.press ({ T::pedal, 3, 0, 1.0f });
            rig.engine.press ({ T::up, 3, 64 });
            rig.run (480);
            expect (held (64), "the pedal holds it");
            rig.engine.press ({ T::pedal, 3, 0, 0.0f });
            rig.run (480);
            expect (! held (64));
            rig.run (96000);
            rig.engine.takeTrackPeak (tracks::firstSynth + 3);

            rig.engine.press ({ T::down, 3, 67, 100.0f });
            rig.engine.press ({ T::up, 3, 67 });
            rig.run (4800);
            expect (rig.engine.takeTrackPeak (tracks::firstSynth + 3) > 0.02f && ! held (67), "a quick tap still sounds");

            rig.engine.press ({ T::wheel, 3, 0, 0.7f });
            rig.engine.press ({ T::down, 3, 60, 100.0f });
            rig.run (4800);
            expectWithinAbsoluteError (rig.engine.getSynthScope (3).values[param::wheel].load(), 0.7f, 0.01f);
        }

        beginTest ("The stream mirror keeps up with a device whose clock runs differently");
        {
            for (const auto& [deviceRate, drift] : { std::pair (48000.0, 1.0005), { 44100.0, 0.9995 } })
            {
                StreamFeed feed;
                feed.blockSize = 256;
                FeedReader reader (feed);
                std::vector<float> l (480), r (480), heard;
                double owed = 0.0;
                size_t phase = 0;
                int gaps = 0;
                for (int b = 0; b < 6000; ++b)    // about a minute
                {
                    for (owed += 480 * 48000.0 / deviceRate * drift; owed >= 256.0; owed -= 256.0)
                    {
                        std::array<float, 256> in;
                        for (auto& x : in)
                            x = 0.5f * (float) std::sin (0.05 * (double) phase++);
                        feed.push (in.data(), in.data(), 256);
                    }
                    reader.read (l.data(), r.data(), 480, deviceRate);
                    if (b > 50)
                    {
                        heard.insert (heard.end(), l.begin(), l.end());
                        gaps += std::all_of (l.begin(), l.end(), [] (float x) { return x == 0.0f; }) ? 1 : 0;
                    }
                }
                // A clean sine never bends faster than its own frequency allows
                float bend = 0.0f;
                for (size_t i = 1; i + 1 < heard.size(); ++i)
                    bend = juce::jmax (bend, std::abs (heard[i + 1] - 2.0f * heard[i] + heard[i - 1]));
                expect (gaps == 0 && bend < 0.5f * 0.056f * 0.056f, juce::String (gaps) + " gaps, bend " + juce::String (bend, 6));
            }
        }

        beginTest ("The stream copy has the song, but not the metronome");
        {
            Rig rig;
            rig.addSound (makeSound (90000), 0, 16);
            rig.update();
            rig.engine.metronomeOn = true;
            rig.engine.stream.wanted = true;
            rig.engine.transport.play();
            rig.run (9600);
            std::vector<float> l (9600), r (9600);
            expectEquals (rig.engine.stream.getNumReady(), 9600);
            rig.engine.stream.read (l.data(), r.data(), 9600);
            float worst = 0.0f, clicks = 0.0f;
            for (int i = 0; i < 9600; ++i)
            {
                worst = juce::jmax (worst, std::abs (l[(size_t) i] - rig.sound->audio.getSample (0, i)));
                clicks = juce::jmax (clicks, std::abs (l[(size_t) i] - rig.l[(size_t) i]));
            }
            expect (worst < 1.0e-5f && clicks > 0.1f);
        }

        beginTest ("Exporting gives the same sound, in time, with its tail, and cancelling leaves nothing");
        {
            Rig rig;
            rig.addSound (makeSound (90000), 0, 16);
            ExportJob job;
            job.project.bpm = 120.0;
            job.project.mixer = {};
            job.project.mixer.tracks[tracks::master].effects.push_back (EffectSettings (EffectType::limiter));    // adds a delay to take out
            job.project.mixer.tracks[tracks::firstAudio].sendDb[0] = -6.0;
            job.project.mixer.tracks[tracks::firstSend].effects.push_back (EffectSettings (EffectType::delay, { { 0, 6.0f }, { 4, 100.0f } }));
            job.kits[0] = std::make_shared<Kit>();
            job.plan = SongPlan::forSong (rig.song, [&] (const AudioFile&) { return rig.sound; });
            const auto file = juce::File::createTempFile (".wav");
            const auto result = exportSong (job, file, [] (double) { return true; });
            expect (result.wasOk(), result.getErrorMessage());
            juce::String error;
            const auto made = loadSample (file.getFullPathName(), error);
            expect (made != nullptr && made->audio.getNumSamples() > 96000 + 24000, "the echoes carry on past the end");
            if (made != nullptr)
                for (int i = 0; i < 20000; i += 7)
                    expectWithinAbsoluteError (made->audio.getSample (0, i), rig.sound->audio.getSample (0, i), 0.0002f);
            file.deleteFile();
            expect (exportSong (job, file, [] (double) { return false; }).failed() && ! file.exists());
        }

        beginTest ("Sound files, automation and more synths survive a save and load, and damage doesn't hurt");
        {
            Project saved;
            for (int i = 0; i < 4; ++i)
                saved.addTrack (Pattern::Kind::notes);
            saved.synths[6].name = "Seventh";
            const auto voice = *saved.addTrack (Pattern::Kind::audio);
            auto& sound = saved.song.add (voice);
            sound.audio = { "C:\\take 1.wav", 12.5, 0.021, -3.0, 2 };
            saved.song.place (sound.id, voice.id, 0, 100);
            saved.addSend (EffectType::reverb);
            saved.addSend ({});
            const auto& effects = saved.mixer.tracks[tracks::firstSend].effects;
            for (const auto& target : { Target { Target::What::effect, tracks::firstSend, effects[0].id, 2 }, Target { Target::What::synth, 6, 0, param::filter (1, param::cutoff) }, Target { Target::What::sendB, 4 }, Target {} })
            {
                const auto track = *saved.addTrack (Pattern::Kind::automation);
                auto& a = saved.song.add (track);
                saved.song.place (a.id, track.id, 16, 64);
                a.target = target;
                a.curve.points = { { 0.0f, 0.25f }, { 0.5f, 1.0f }, { 1.0f, 0.75f } };
                a.curve.smooth = false;
            }
            Project loaded;
            const auto text = saved.toJson();
            expect (Project::fromJson (text, loaded).wasOk());
            expectEquals (loaded.toJson(), text);
            const auto count = loaded.song.patterns.size();
            expect (loaded.synths.size() == 7 && loaded.song.patterns[count - 5].audio == saved.song.patterns[saved.song.patterns.size() - 5].audio);
            expect (loaded.song.patterns[count - 4].target.effect == loaded.mixer.tracks[tracks::firstSend].effects[0].id);
            expect (Project::fromJson (R"({"app":"Deadbeat","format":6,"song":{"patterns":[{"kind":"automation","target":7,"points":[[0,0],"x"]},{"kind":"audio"},{"kind":"automation","target":{"what":"effect","track":"kick","effect":4}}],"clips":[[0,0,0,4],[1,0,0,4]]}})", loaded).wasOk());
            expect (loaded.song.patterns.size() == 3 && loaded.song.patterns[2].target.what == Target::What::none);
            Rig rig;
            rig.song = loaded.song;
            rig.update();
            rig.engine.transport.play();
            rig.run (48000);
        }
    }
};

} // namespace deadbeat
