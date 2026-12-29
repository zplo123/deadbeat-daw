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
    const auto over = isMouseOver() && (onClick || onDrag);
    theme::drawKey (g, theme::Key::screen, getLocalBounds().toFloat(), false, over);

    auto area = getLocalBounds().reduced (9, 3);
    g.setColour (theme::isMachine() ? theme::screenInk.interpolatedWith (theme::screen, 0.3f) : theme::mid);
    g.setFont (theme::heading (13.5f));
    g.drawText (caption, area.removeFromTop (14), juce::Justification::centredLeft);
    g.setColour (theme::screenInk);
    g.setFont (theme::lettered (theme::isMachine() ? 21.0f : 24.0f));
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

    g.setColour (theme::accent);
    g.strokePath (line, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved));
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
    const auto on = state == State::on, over = isMouseOver();
    const auto ink = theme::drawKey (g, theme::Key::action, getLocalBounds().toFloat(), on, over, state == State::lost);
    auto area = getLocalBounds().reduced (10, 0);
    theme::drawIcon (g, "stream", area.removeFromLeft (18).toFloat(), ink);
    g.setColour (ink);
    g.setFont (theme::heading (17.0f));
    g.drawText (state == State::lost ? "Lost" : on ? "Live" : "Stream", area.withTrimmedLeft (6), juce::Justification::centredLeft);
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

    for (auto* child : std::initializer_list<juce::Component*> { &tempo, &key, &position, &device, &heartbeat, &mirrorStamp })
        addAndMakeVisible (child);

    for (auto* readout : { &tempo, &key, &position, &device })
        readout->setRepaintsOnMouseActivity (true);

    theme::setIcon (playButton, "play");
    theme::setIcon (stopButton, "stop");
    theme::setIcon (recordButton, "record");
    theme::setKind ({ &playButton }, theme::Key::play);
    theme::setKind ({ &stopButton }, theme::Key::stop);
    theme::setKind ({ &recordButton }, theme::Key::record);
    theme::setKind ({ &clipMode, &songMode }, theme::Key::toggle);
    recordButton.onClick = [this] { onRecord(); };
    mirrorStamp.setTitle ("Stream mirror");
    mirrorStamp.setRepaintsOnMouseActivity (true);

    fileButton.onClick = [this] { onFile(); };
    playButton.onClick = [this] { onPlay(); };
    stopButton.onClick = [this] { onStop(); };
    device.onClick = [this] { onAudioSettings(); };
    key.onClick = [this] { onKey(); };
    key.setTitle ("Project key");
    tempo.onDragStart = [this] { bpmAtDragStart = bpm; };
    tempo.onDrag = [this] (int up, bool fine) { if (up != 0) onTempo (bpmAtDragStart + up * (fine ? 0.05 : 0.5)); };
    tempo.onDoubleClick = [this] { typeTempo(); };

    playButton.setTooltip ("Play from the start, or from where you clicked on the playlist. Press again to pause (Space)");
    stopButton.setTooltip ("Stop and go back to the start");
    mirrorStamp.setTooltip ("Send your sound to Discord, OBS or Twitch. Click to choose where");
    tempo.setTooltip ("Drag up or down, hold Shift for fine changes, or double-click to type");
    key.setTooltip ("Your song's key. Change it and your melodies, chords and basslines move to the new one. Drums and recordings stay as they are");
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
    theme::setIcon (playButton, playing ? "pause" : "play");
    theme::setLit (playButton, playing);
    isPlaying = playing;
    if (! playing)
        moveJaw (0.0f);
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

void HeaderBar::moveJaw (float to)
{
    if (std::abs (std::exchange (jaw, to) - to) > 0.01f)
        repaint (skull);
}

void HeaderBar::setPosition (double beat)
{
    if (isPlaying)
        moveJaw (juce::jmax (0.0f, 1.0f - 2.5f * (float) (beat - std::floor (beat))));       // it drops on the beat
    if (counting > 0)
        return position.setValue ("In " + juce::String (counting));

    // The small nudge stops 0.99999 beats showing as the step before
    const auto step = (int) std::floor (beat * 4.0 + 1.0e-6);
    position.setValue (juce::String (step / 16 + 1).paddedLeft ('0', 2) + ":" + juce::String (step % 16 + 1).paddedLeft ('0', 2));
}

void HeaderBar::setKey (const juce::String& text)       { key.setValue (text); }
void HeaderBar::setDevice (const juce::String& text)    { device.setValue (text); }

void HeaderBar::paint (juce::Graphics& g)
{
    if (! theme::isMachine())                                 // it's on one plate with the tabs there
        theme::drawPanel (g, getLocalBounds().toFloat(), theme::line, 10.0f);
    theme::drawSkull (g, skull.toFloat(), jaw);
    g.setColour (theme::ink);
    g.setFont (theme::title (logoHeight));
    g.drawText ("Deadbeat", getLocalBounds().withTrimmedLeft (skull.getRight() + 9), juce::Justification::centredLeft, false);
}

void HeaderBar::resized()
{
    auto area = getLocalBounds().reduced (16, 9);
    skull = area.removeFromLeft (36).expanded (0, 2);
    area.removeFromLeft (9 + juce::GlyphArrangement::getStringWidthInt (theme::title (logoHeight), "Deadbeat") + 18);

    const auto place = [&area] (juce::Component& c, int width, int gap)
    {
        c.setBounds (area.removeFromLeft (width));
        area.removeFromLeft (gap);
    };

    place (fileButton, 54, 16);
    place (playButton, 66, 5);
    place (stopButton, 46, 5);
    place (recordButton, 46, 14);
    auto modes = area.removeFromLeft (112);
    area.removeFromLeft (16);
    modes = modes.withSizeKeepingCentre (modes.getWidth(), 32);
    clipMode.setBounds (modes.removeFromLeft (modes.getWidth() / 2 - 1));
    songMode.setBounds (modes.withTrimmedLeft (2));
    place (tempo, 84, 5);
    place (key, 96, 5);
    place (position, 78, 5);
    place (device, 176, 14);
    mirrorStamp.setBounds (area.removeFromRight (98));
    area.removeFromRight (12);
    heartbeat.setBounds (area);
}

} // namespace deadbeat
