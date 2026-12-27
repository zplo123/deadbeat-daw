// Races Deadbeat's synth against another one, playing similar sounds: DeadbeatRace "path to Vital.vst3" [--list]
// Not part of the usual build. Build it with .\build.ps1 -Target DeadbeatRace
#include "engine/Synth.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>

using namespace deadbeat;

namespace
{
    constexpr int blockSize = 480;
    constexpr double raceRate = 48000.0;

    struct Sound { const char* name; int unison, oscs, notes; bool filter; };
    constexpr Sound sounds[] { { "One plain voice, filtered", 1, 1, 1, true }, { "A chord, filtered", 1, 2, 4, true },
                               { "A chord, 7 unison voices, filtered", 7, 1, 4, true }, { "8 notes, 2 oscillators of 16 unison voices", 16, 2, 8, true } };

    // Seconds of work for each second of sound, as a percentage. The best of a few goes, as other programs only ever slow it down.
    double time (const std::function<void()>& render)
    {
        for (int i = 0; i < 50; ++i)
            render();
        double best = 1.0e9;
        for (int go = 0; go < 5; ++go)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 100; ++i)
                render();
            best = juce::jmin (best, juce::Time::getMillisecondCounterHiRes() - start);
        }
        return best / 10.0;
    }

    double timeOurs (const Sound& s)
    {
        SynthPatch p;
        p.on[SynthPatch::osc2] = s.oscs == 2;
        p.on[SynthPatch::filter1] = s.filter;
        for (int i = 0; i < 2; ++i)
        {
            p.values[(size_t) param::osc (i, param::pos)] = 0.5f;
            p.values[(size_t) param::osc (i, param::unison)] = (float) (s.unison - 1) / 15.0f;
        }
        p.values[param::filter (0, param::cutoff)] = 0.6f;
        p.values[param::env (0, param::sustain)] = 1.0f;

        Synth synth;
        synth.setPlan (std::make_shared<SynthPlan> (p));
        synth.prepare (raceRate);
        for (int i = 0; i < s.notes; ++i)
            synth.start (40 + i * 5, 100, 0, 0);
        std::vector<float> l (blockSize), r (blockSize);
        return time ([&]
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            synth.render (l.data(), r.data(), blockSize, 120.0);
        });
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::ScopedNoDenormals noDenormals;
    if (argc < 2)
        return 1;

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, argv[1]);
    if (found.isEmpty())
    {
        std::cout << "Couldn't open " << argv[1] << std::endl;
        return 1;
    }

    juce::String error;
    const auto open = [&]
    {
        auto plugin = format.createInstanceFromDescription (*found[0], raceRate, blockSize, error);
        plugin->setNonRealtime (false);
        plugin->prepareToPlay (raceRate, blockSize);
        return plugin;
    };
    const auto set = [] (juce::AudioPluginInstance& plugin, const juce::String& name, const juce::String& text)
    {
        for (auto* p : plugin.getParameters())
            if (p->getName (100) == name)
            {
                // Finds the setting that reads as the wanted text or is the closest number
                float best = 0.0f;
                auto closest = 1.0e9;
                for (int i = 0; i <= 1000; ++i)
                {
                    const auto shown = p->getText ((float) i / 1000.0f, 100).trim();
                    const auto far = shown.equalsIgnoreCase (text) ? -1.0 : text.containsOnly ("0123456789.-") ? std::abs (shown.getDoubleValue() - text.getDoubleValue()) : 1.0e8;
                    if (far < closest)
                    {
                        closest = far;
                        best = (float) i / 1000.0f;
                    }
                }
                p->setValue (best);
                return p->getText (best, 100);
            }
        return juce::String ("missing");
    };

    if (argc > 2)
    {
        const auto plugin = open();
        for (auto* p : plugin->getParameters())
            if (const auto n = p->getName (100); n.contains ("Oscillator 1") || n.contains ("Oscillator 2") || n.startsWith ("Filter 1") || n.contains ("versampling") || n.startsWith ("Envelope 1") || n.contains ("Polyphony"))
                std::cout << n << " = " << p->getCurrentValueAsText() << "  (" << p->getText (0.0f, 50) << " to " << p->getText (1.0f, 50) << ")\n";
        return 0;
    }

    for (const auto& s : sounds)
    {
        std::cout << s.name << "\n  Deadbeat: " << juce::String (timeOurs (s), 2) << "% of one core\n";
        for (const auto* over : { "2x", "1x" })
        {
            const auto plugin = open();
            juce::StringArray read;
            read.add (set (*plugin, "Oversampling", over));
            read.add (set (*plugin, "Polyphony", "16"));
            for (int i = 1; i <= 2; ++i)
            {
                const auto osc = "Oscillator " + juce::String (i) + " ";
                read.add (set (*plugin, osc + "Switch", i <= s.oscs ? "On" : "Off"));
                read.add (set (*plugin, osc + "Unison Voices", juce::String (s.unison)));
                read.add (set (*plugin, osc + "Destination", "FILTER 1"));
            }
            read.add (set (*plugin, "Filter 1 Switch", s.filter ? "On" : "Off"));
            read.add (set (*plugin, "Filter 1 Style", "24dB"));
            read.add (set (*plugin, "Envelope 1 Sustain", "1.0"));

            juce::AudioBuffer<float> audio (juce::jmax (2, plugin->getTotalNumOutputChannels()), blockSize);
            juce::MidiBuffer midi;
            for (int i = 0; i < s.notes; ++i)
                midi.addEvent (juce::MidiMessage::noteOn (1, 40 + i * 5, (juce::uint8) 127), 0);
            float peak = 0.0f;
            const auto used = time ([&]
            {
                audio.clear();
                plugin->processBlock (audio, midi);
                midi.clear();
                peak = juce::jmax (peak, audio.getMagnitude (0, blockSize));
            });
            std::cout << "  " << found[0]->name << " at " << over << ": " << juce::String (used, 2) << "% of one core (peak " << juce::String (peak, 2) << "; " << read.joinIntoString (", ") << ")" << std::endl;
        }
    }
    return 0;
}
