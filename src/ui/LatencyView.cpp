#include "LatencyView.h"

namespace deadbeat
{

LatencyView::LatencyView()
{
    setTitle ("Latency");
    setUpButton (*this, measure, "Plays five short chirps and listens for them, to find the real delay", [this] { onMeasure(); });
    setUpButton (*this, forget, "Goes back to the number your driver gives", [this] { onForget(); });
    setUpButton (*this, faster, "Uses the quickest Windows audio. Other programs can't use this mic while Deadbeat is open", [this] { onFaster(); });
    faster.setTitle ("Make it faster");
    faster.setColour (juce::TextButton::buttonColourId, theme::blood);
    measure.setTitle ("Measure latency");
    forget.setTitle ("Forget the measured latency");
    measure.setColour (juce::TextButton::buttonColourId, theme::blood);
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

    g.setColour (theme::edge);
    g.fillRect (getLocalBounds().removeFromTop (1).reduced (20, 0));
    g.setColour (theme::bone);
    g.setFont (theme::heading (20.0f));
    g.drawText ("Latency", title, juce::Justification::centredLeft);

    // Without an input there's only the way out
    const auto shown = l.hasInput ? l.getRoundTrip() : l.output + l.effects;
    const auto added = l.hasInput ? l.live : l.effects;
    g.setColour (theme::redText);
    g.setFont (theme::heading (38.0f));
    g.drawFittedText (l.rate > 0.0 ? ms (shown) : juce::String ("-"), number, juce::Justification::centredLeft, 1, 0.7f);

    g.setColour (theme::bone);
    g.setFont (theme::typed (13.5f));
    g.drawFittedText (l.rate <= 0.0 ? "No audio device is open. Pick one above."
                      : l.hasInput ? "How late you hear yourself. Takes are moved into place by themselves, so they line up with the song."
                                   : "How late you hear what you play. Pick an input above to see it for your mic.",
                      meaning, juce::Justification::centredLeft, 3, 0.85f);

    if (l.rate > 0.0)
    {
        const auto device = l.hasInput ? (l.measured ? "Mic to headphones " + ms (*l.measured) : "Mic in " + ms (l.input) + " + out " + ms (l.output)) : "Out " + ms (l.output);
        g.setColour (theme::faded);
        g.drawFittedText (device + (l.hasInput ? " + your effects " : " + mixer effects ") + ms (added) + "  =  " + juce::String (shown) + " samples", parts, juce::Justification::centredLeft, 1, 0.8f);
    }

    if (state.test == State::Test::listening)
    {
        g.setColour (theme::ink);
        g.fillRect (bar);
        g.setColour (theme::red);
        g.fillRect (bar.withWidth (juce::roundToInt (bar.getWidth() * state.progress)));
        g.setColour (theme::bone);
        return g.drawFittedText ("Listening for the chirps. Keep the mic still and stay quiet.", advice.withTrimmedTop (12), juce::Justification::topLeft, 1, 0.85f);
    }
    if (! l.hasInput)
        return;

    g.setColour (state.test == State::Test::none ? theme::faded : theme::bone);
    g.drawFittedText (state.test == State::Test::notHeard ? "Couldn't hear the chirps clearly. Turn your headphones or speakers up, hold the mic right against them and try again."
                      : state.test == State::Test::deviceStopped ? "Your audio device stopped or changed before it finished. Try again."
                      : state.dropouts > 2 ? "The sound has broken up " + juce::String (state.dropouts) + " times. Pick a bigger buffer size above."
                      : ! state.canMeasure ? "Stop recording to measure this."
                      : state.canGoFaster ? "Press Make it faster for the shortest delay. Other programs, like Discord, can't use this mic while Deadbeat is open."
                      : l.mayHaveMoved ? "Measured earlier. Windows audio shifts a little every time it starts, so measure again before you record."
                      : l.measured ? "Measured on this device, rate and buffer size. The driver says " + ms (l.input + l.output) + " without the effects."
                                   : juce::String ("This is what your driver says, and drivers can be wrong. For the real number, hold your mic against your headphones or speaker and press Measure it."),
                      advice, juce::Justification::topLeft, 3, 0.85f);
}

} // namespace deadbeat
