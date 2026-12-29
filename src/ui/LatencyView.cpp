#include "LatencyView.h"

namespace deadbeat
{

LatencyView::LatencyView()
{
    setTitle ("Latency");
    setUpButton (*this, measure, "Plays five short chirps and listens for them, to find the real delay", [this] { onMeasure(); });
    setUpButton (*this, forget, "Goes back to the number your driver gives", [this] { onForget(); });
    setUpButton (*this, faster, "Switches to Fast Windows Audio", [this] { onFaster(); });
    faster.setTitle ("Make it faster");
    measure.setTitle ("Measure latency");
    forget.setTitle ("Forget the measured latency");
    theme::setLit (measure, true);
    setState ({});
}

void LatencyView::setState (const State& s)
{
    const auto listening = s.test == State::Test::listening;
    measure.setEnabled (s.latency.hasInput && s.canMeasure && ! listening);
    measure.setButtonText (s.latency.measured ? "Measure again" : "Measure it");
    forget.setVisible (s.latency.measured.has_value() && ! listening);
    faster.setVisible (s.canGoFaster && ! listening);
    faster.setEnabled (s.canMeasure);
    if (std::exchange (state, s) != s)
        repaint();
}

void LatencyView::resized()
{
    auto area = getLocalBounds().reduced (20, 10);
    auto row = area.removeFromTop (28);
    measure.setBounds (row.removeFromRight (getButtonWidth ("Measure again")));
    row.removeFromRight (8);
    forget.setBounds (row.removeFromRight (getButtonWidth ("Forget it")));
    row.removeFromRight (8);
    faster.setBounds (row.removeFromRight (getButtonWidth ("Make it faster")));
    title = row;
    area.removeFromTop (8);
    row = area.removeFromTop (44);
    number = row.removeFromLeft (150);
    row.removeFromLeft (12);
    meaning = row;
    area.removeFromTop (4);
    parts = area.removeFromTop (20);
    area.removeFromTop (4);
    bar = area.withHeight (8);
    advice = area;
}

void LatencyView::paint (juce::Graphics& g)
{
    const auto& l = state.latency;
    const auto ms = [&] (int samples) { return juce::String (l.toMs (samples), 1) + " ms"; };

    g.setColour (theme::low);
    g.fillRect (getLocalBounds().removeFromTop (1).reduced (20, 0));
    g.setColour (theme::ink);
    g.setFont (theme::heading (20.0f));
    g.drawText ("Latency", title, juce::Justification::centredLeft);

    // Without an input there's only the way out
    const auto shown = l.hasInput ? l.getRoundTrip() : l.output + l.effects;
    const auto added = l.hasInput ? l.live : l.effects;
    g.setColour (theme::accent);
    g.setFont (theme::heading (38.0f));
    g.drawFittedText (l.rate > 0.0 ? ms (shown) : juce::String ("-"), number, juce::Justification::centredLeft, 1, 0.7f);

    g.setColour (theme::ink);
    g.setFont (theme::typed (13.5f));
    g.drawFittedText (l.rate <= 0.0 ? "No audio device is open. Pick one above."
                      : l.hasInput ? "How late you hear yourself" : "How late you hear what you play",
                      meaning, juce::Justification::centredLeft, 3, 0.85f);

    if (l.rate > 0.0)
    {
        const auto device = l.hasInput ? (l.measured ? "Mic to headphones " + ms (*l.measured) : "Mic in " + ms (l.input) + " + out " + ms (l.output)) : "Out " + ms (l.output);
        g.setColour (theme::mid);
        g.drawFittedText (device + (l.hasInput ? " + your effects " : " + mixer effects ") + ms (added) + "  =  " + juce::String (shown) + " samples", parts, juce::Justification::centredLeft, 1, 0.8f);
    }

    if (state.test == State::Test::listening)
    {
        theme::drawBar (g, bar.toFloat(), 0.0f, (float) state.progress);
        g.setColour (theme::ink);
        return g.drawFittedText ("Listening...", advice.withTrimmedTop (12), juce::Justification::topLeft, 1, 0.85f);
    }
    if (! l.hasInput)
        return;

    g.setColour (state.test == State::Test::none ? theme::mid : theme::ink);
    g.drawFittedText (state.test == State::Test::notHeard ? "Couldn't hear the chirps. Turn up, and hold the mic right against your headphones."
                      : state.test == State::Test::deviceStopped ? "The audio device stopped. Try again."
                      : state.dropouts > 2 ? "The sound broke up " + juce::String (state.dropouts) + " times. Try a bigger buffer size."
                      : l.mayHaveMoved ? "Measured before a restart. Measure again."
                      : l.measured ? "Measured. The driver says " + ms (l.input + l.output) + "."
                                   : juce::String ("The driver's number. To measure the real one, hold your mic against your headphones."),
                      advice, juce::Justification::topLeft, 3, 0.85f);
}

} // namespace deadbeat
