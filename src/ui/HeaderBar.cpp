#include "HeaderBar.h"
#include "PatternArt.h"

namespace deadbeat
{

Readout::Readout (const juce::String& text) : caption (text)
{
    setTitle (caption);
}

void Readout::setValue (const juce::String& text)
{
    if (value != text)
    {
        value = text;
        setDescription (value);
        repaint();
    }
}

void Readout::paint (juce::Graphics& g)
{
    g.setColour (isMouseOver() && (onClick || onDrag) ? theme::oxblood : theme::pane);
    g.fillAll();
    g.setColour (theme::edge);
    g.drawRect (getLocalBounds().toFloat(), 1.5f);
    g.setColour (theme::bone);

    auto area = getLocalBounds().reduced (12, 3);
    g.setFont (theme::heading (14.0f));
    g.drawText (caption, area.removeFromTop (16), juce::Justification::centredLeft);
    g.setFont (theme::typed (20.0f));
    g.drawFittedText (value, area, juce::Justification::centredLeft, 1, 0.7f);
}

void Readout::mouseDown (const juce::MouseEvent&)
{
    if (onDragStart)
        onDragStart();
}

void Readout::mouseDrag (const juce::MouseEvent& e)
{
    if (onDrag)
        onDrag (-e.getDistanceFromDragStartY(), e.mods.isShiftDown());
}

void Readout::mouseUp (const juce::MouseEvent& e)
{
    if (onClick && e.mouseWasClicked())
        onClick();
}

void Readout::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onDoubleClick)
        onDoubleClick();
}

void Heartbeat::update (ScopeFeed& feed)
{
    std::array<float, 64> points;
    auto received = 0;

    while (const auto count = feed.pull (points.data(), (int) points.size()))
    {
        received += count;
        for (int i = 0; i < count; ++i)
        {
            newest = (newest + 1) % history.size();
            history[newest] = points[(size_t) i];
            quietFor = std::abs (points[(size_t) i]) > 0.002f ? 0 : quietFor + 1;
        }
    }

    if (received > 0 && quietFor < (int) history.size() + 64)
        repaint();
}

void Heartbeat::paint (juce::Graphics& g)
{
    const auto middle = (float) getHeight() * 0.5f;
    const auto shown = juce::jmin (getWidth() / 2, (int) history.size());
    juce::Path line;

    for (int i = 0; i < shown; ++i)
    {
        // Compressed so quiet sounds still show
        const auto sample = history[(newest + history.size() - (size_t) i) % history.size()];
        const auto height = std::copysign (std::sqrt (std::abs (sample)), sample) * (middle - 3.0f);
        const juce::Point<float> point ((float) getWidth() - 2.0f * (float) i, middle - height);
        i == 0 ? line.startNewSubPath (point) : line.lineTo (point);
    }

    g.setColour (theme::red);
    g.strokePath (line, juce::PathStrokeType (2.5f, juce::PathStrokeType::mitered));
}

void Stamp::setState (State s)
{
    if (std::exchange (state, s) != s)
        repaint();
}

void Stamp::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && onClick)
        onClick();
}

void Stamp::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (8.0f, 9.0f);
    g.addTransform (juce::AffineTransform::rotation (-0.04f, area.getCentreX(), area.getCentreY()));
    g.setColour (state == State::on ? theme::redText : isMouseOver() ? theme::bone : theme::faded);
    g.drawRect (area, 3.5f);
    g.drawRect (area.expanded (4.0f), 1.2f);
    g.setFont (theme::heading (22.0f));
    g.drawText (state == State::on ? "STREAM MIRROR ON" : state == State::lost ? "STREAM MIRROR LOST" : "STREAM MIRROR OFF", area, juce::Justification::centred);
}

HeaderBar::HeaderBar()
{
    for (auto* button : { &fileButton, &playButton, &stopButton, &recordButton })
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    }

    setUpButton (*this, clipMode, "Play loops the part of the song you're working on, with every sound that's in it", [this] { onMode (false); });
    setUpButton (*this, songMode, "Play runs the whole playlist", [this] { onMode (true); });

    for (auto* child : std::initializer_list<juce::Component*> { &tempo, &position, &device, &heartbeat, &mirrorStamp })
        addAndMakeVisible (child);

    for (auto* readout : { &tempo, &position, &device })
        readout->setRepaintsOnMouseActivity (true);

    playButton.setColour (juce::TextButton::buttonColourId, theme::red);
    playButton.setColour (juce::TextButton::textColourOffId, theme::ink);
    recordButton.setColour (juce::TextButton::textColourOffId, theme::redText);
    recordButton.setColour (juce::TextButton::buttonOnColourId, theme::redText);
    recordButton.setColour (juce::TextButton::textColourOnId, theme::ink);
    recordButton.onClick = [this] { onRecord(); };
    mirrorStamp.setTitle ("Stream mirror");
    mirrorStamp.setRepaintsOnMouseActivity (true);

    fileButton.onClick = [this] { onFile(); };
    playButton.onClick = [this] { onPlay(); };
    stopButton.onClick = [this] { onStop(); };
    device.onClick = [this] { onAudioSettings(); };
    tempo.onDragStart = [this] { bpmAtDragStart = bpm; };
    tempo.onDrag = [this] (int up, bool fine) { if (up != 0) onTempo (bpmAtDragStart + up * (fine ? 0.05 : 0.5)); };
    tempo.onDoubleClick = [this] { typeTempo(); };

    playButton.setTooltip ("Play from the start, or from where you clicked on the playlist. Press again to pause (Space)");
    stopButton.setTooltip ("Stop and go back to the start");
    mirrorStamp.setTooltip ("Send your sound to Discord, OBS or Twitch. Click to choose where");
    tempo.setTooltip ("Drag up or down, hold Shift for fine changes, or double-click to type");
    device.setTooltip ("Choose your ASIO driver, inputs and buffer size");
}

void HeaderBar::typeTempo()
{
    tempoEditor = std::make_unique<juce::TextEditor>();
    tempoEditor->setFont (theme::typed (20.0f));
    tempoEditor->setText (juce::String (bpm, 2), false);
    tempoEditor->setInputRestrictions (6, "0123456789.");
    tempoEditor->setBounds (tempo.getBounds());
    addAndMakeVisible (*tempoEditor);
    tempoEditor->grabKeyboardFocus();
    tempoEditor->selectAll();

    const auto finish = [this] (bool keep)
    {
        if (tempoEditor == nullptr)
            return;

        // Taken out first, because hiding the editor makes it report lost focus as well
        const std::shared_ptr<juce::TextEditor> editor = std::move (tempoEditor);
        const auto typed = editor->getText().getDoubleValue();
        editor->setVisible (false);
        juce::MessageManager::callAsync ([editor] {});

        if (keep && typed > 0.0)
            onTempo (typed);
    };

    tempoEditor->onReturnKey = [finish] { finish (true); };
    tempoEditor->onFocusLost = [finish] { finish (true); };
    tempoEditor->onEscapeKey = [finish] { finish (false); };
}

void HeaderBar::setPlaying (bool playing)
{
    playButton.setButtonText (playing ? "Pause" : "Play");
}

void HeaderBar::setMode (bool song)
{
    clipMode.setToggleState (! song, juce::dontSendNotification);
    songMode.setToggleState (song, juce::dontSendNotification);
}

void HeaderBar::setTempo (double newBpm)
{
    bpm = newBpm;
    tempo.setValue (juce::String (bpm, 2));
}

void HeaderBar::setRecording (bool on, int countIn, const juce::String& next)
{
    counting = countIn;
    recordButton.setToggleState (on, juce::dontSendNotification);
    recordButton.setTooltip (on ? "Stop recording (R)" : next + " (R)");
}

void HeaderBar::setPosition (double beat)
{
    if (counting > 0)
        return position.setValue ("In " + juce::String (counting));

    // The small nudge stops 0.99999 beats showing as the step before
    const auto step = (int) std::floor (beat * 4.0 + 1.0e-6);
    position.setValue (juce::String (step / 16 + 1).paddedLeft ('0', 2) + ":" + juce::String (step % 16 + 1).paddedLeft ('0', 2));
}

void HeaderBar::setDevice (const juce::String& text)    { device.setValue (text); }

void HeaderBar::paint (juce::Graphics& g)
{
    g.fillAll (theme::pane);
    g.setColour (theme::rule);
    g.drawRect (getLocalBounds());
    g.setColour (theme::bone);
    g.setFont (theme::heading (48.0f));
    g.drawText ("DEADBEAT", getLocalBounds().withTrimmedLeft (20), juce::Justification::centredLeft);
}

void HeaderBar::resized()
{
    auto area = getLocalBounds().reduced (20, 8);
    area.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (theme::heading (48.0f), "DEADBEAT") + 24);

    const auto place = [&area] (juce::Component& c, int width, int gap)
    {
        c.setBounds (area.removeFromLeft (width));
        area.removeFromLeft (gap);
    };

    place (fileButton, 58, 6);
    place (playButton, 82, 6);
    place (stopButton, 66, 6);
    place (recordButton, 82, 16);
    auto modes = area.removeFromLeft (76);
    area.removeFromLeft (16);
    clipMode.setBounds (modes.removeFromTop (modes.getHeight() / 2 - 1));
    songMode.setBounds (modes.withTrimmedTop (2));
    place (tempo, 92, -1);
    place (position, 92, -1);
    place (device, 186, 16);
    mirrorStamp.setBounds (area.removeFromRight (200).expanded (0, 2));
    area.removeFromRight (12);
    heartbeat.setBounds (area);
}

} // namespace deadbeat
