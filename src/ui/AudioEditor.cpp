#include "AudioEditor.h"

namespace deadbeat
{

AudioEditor::AudioEditor()
{
    setTitle ("Audio editor");
    setUpButton (*this, deviceButton, "Choose your ASIO driver, inputs and buffer size", [this] { onAudioSettings(); });
    setUpButton (*this, recordButton, "Records your mic onto this track (R)", [this] { onRecord(); });
    setUpButton (*this, bringInButton, "Put a WAV, MP3 or other sound file on this track", [this] { onBringIn(); });
    setUpButton (*this, showButton, "Show the sound's file in Explorer", [this] { onShowFile(); });
    setUpButton (*this, findButton, "Use a different file for this sound, or one that has moved", [this] { onFindFile(); });
    setUpButton (*this, revertButton, "Puts back the whole recording as it was: its own speed, no noise removal, and nothing cut off or turned up or down", [this] { onRevert(); });
    setUpButton (*this, halfButton, "Plays it twice as fast, at the same pitch", [this] { onStretch (sound.audio.stretch * 0.5); });
    setUpButton (*this, doubleButton, "Plays it half as fast, at the same pitch", [this] { onStretch (sound.audio.stretch * 2.0); });
    setUpButton (*this, plainButton, "Takes the stretch off, so it plays at the speed it was recorded", [this] { onStretch (1.0); });
    recordButton.setTitle ("Record onto this track");
    recordButton.setColour (juce::TextButton::buttonColourId, theme::blood);

    mics.setTitle ("Microphone");
    mics.onChange = [this] { onMic (mics.getText()); };
    sides.addItemList ({ "Both, as stereo", "Input 1 only, for one mic", "Input 2 only, for one mic" }, 1);
    sides.setTitle ("Inputs");
    sides.onChange = [this] { onSide (sides.getSelectedId() - 1); };
    use.addItemList ({ "Both sides", "Left only", "Right only" }, 1);
    use.setTitle ("Which side of the sound to use");
    use.onChange = [this] { onEdit ([side = use.getSelectedId() - 1] (AudioFile& a) { a.side = side; }); };
    out.setTitle ("Mixer channel for this sound");
    out.setTooltip ("Which mixer channel this clip plays through, with that channel's effects");
    out.onChange = [this]
    {
        const auto at = (size_t) (out.getSelectedId() - 2);
        onEdit ([channel = at < channels.size() ? channels[at].first : -1] (AudioFile& a) { a.channel = channel; });
    };
    for (auto* box : { &mics, &sides, &use, &out })
    {
        box->setWantsKeyboardFocus (false);
        addAndMakeVisible (box);
    }

    hear.setTooltip ("Plays your mic back to you, with this track's effects. Use headphones, or it will howl");
    countIn.setTooltip ("Counts four beats before recording starts");
    hear.onClick = [this] { onHear (hear.getToggleState()); };
    countIn.onClick = [this] { onCountIn (countIn.getToggleState()); };
    for (auto* b : { &hear, &countIn })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    volume.setTitle ("Sound volume");
    volume.setRange (AudioFile::minGainDb, AudioFile::maxGainDb, 0.5);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setWantsKeyboardFocus (false);
    volume.setColour (juce::Slider::thumbColourId, theme::bone);
    volume.setColour (juce::Slider::trackColourId, theme::red);
    volume.setColour (juce::Slider::backgroundColourId, theme::edge);
    volume.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
    volume.onValueChange = [this] { onEdit ([db = volume.getValue()] (AudioFile& a) { a.gainDb = db; }); };
    addAndMakeVisible (volume);

    stretch.setTitle ("Stretch");
    stretch.setTooltip ("Makes it longer or shorter without changing its pitch. Double-click for its own length");
    stretch.setRange (0.25, 4.0);
    stretch.setSkewFactorFromMidPoint (1.0);
    stretch.setDoubleClickReturnValue (true, 1.0);
    stretch.setWantsKeyboardFocus (false);
    stretch.setColour (juce::Slider::thumbColourId, theme::bone);
    stretch.setColour (juce::Slider::trackColourId, theme::red);
    stretch.setColour (juce::Slider::backgroundColourId, theme::edge);
    stretch.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    stretch.onValueChange = [this] { onStretch (std::abs (stretch.getValue() - 1.0) < 0.015 ? 1.0 : stretch.getValue()); };
    addAndMakeVisible (stretch);

    lock.setTooltip ("Stretches this sound to stay in time when you change the tempo, without changing its pitch");
    lock.onClick = [this] { onEdit ([bpm = look.bpm, on = lock.getToggleState()] (AudioFile& a) { a.tempo = on ? bpm : 0.0; }); };
    clean.setTooltip ("Takes out steady noise like hiss, hum or a fan. Drag over a part of the picture with only noise in it for a better result. Your recording isn't changed");
    clean.onClick = [this] { onEdit ([to = clean.getToggleState() ? lastAmount : 0.0] (AudioFile& a) { a.clean = to; }); };
    for (auto* b : { &lock, &clean })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
    amount.setTitle ("Noise removal amount");
    amount.setTooltip ("Turn it up to take out more noise, or down to keep more of the voice's detail. All the way down is off, and double-click goes back to 70%");
    amount.setRange (0.0, 1.0, 0.01);
    amount.setMouseDragSensitivity (160);
    amount.setDoubleClickReturnValue (true, 0.7);
    amount.setWantsKeyboardFocus (false);
    amount.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    amount.onValueChange = [this] { lastAmount = amount.getValue() > 0.0 ? amount.getValue() : 0.7; onEdit ([to = amount.getValue()] (AudioFile& a) { a.clean = to; }); };
    addAndMakeVisible (amount);
}

void AudioEditor::setBusy (bool now)
{
    if (std::exchange (busy, now) != now)
        repaint();
}

double AudioEditor::toSeconds (float x) const
{
    const auto wave = getWave();
    const auto steps = sound.getLength (look.bpm) * juce::jlimit (0.0, 1.0, (double) ((x - wave.getX()) / wave.getWidth()));
    return juce::jlimit (0.0, sound.audio.seconds, sound.audio.skip + sound.audio.toSeconds (steps, look.bpm));
}

void AudioEditor::mouseDown (const juce::MouseEvent& e)
{
    picking = hasSound && picture.contains (e.getPosition()) && ! e.mods.isPopupMenu();
    if (picking)
        pickedFrom = pickedTo = toSeconds (e.position.x);
}

void AudioEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! picking)
        return;
    pickedTo = toSeconds (e.position.x);
    repaint (picture);
}

void AudioEditor::mouseUp (const juce::MouseEvent&)
{
    if (! std::exchange (picking, false))
        return;
    const auto from = juce::jmin (pickedFrom, pickedTo), to = juce::jmax (pickedFrom, pickedTo);
    const auto isPart = to - from > 0.03;                 // and a click goes back to finding it by itself
    if (isPart || sound.audio.noiseTo > 0.0)
        onEdit ([=, amountNow = lastAmount] (AudioFile& a)
        {
            a.noiseFrom = isPart ? from : 0.0;
            a.noiseTo = isPart ? to : 0.0;
            if (isPart && a.clean == 0.0)
                a.clean = amountNow;
        });
    repaint (picture);
}

juce::String AudioEditor::getCleanText() const
{
    return busy ? "Working on it..." : sound.audio.clean == 0.0 ? "Off. Turn the knob up, or drag over a part of the picture with only noise"
         : juce::String (juce::roundToInt (sound.audio.clean * 100.0)) + (sound.audio.noiseTo > 0.0 ? "%, from the part you picked" : "%. Drag over only noise to improve it");
}

void AudioEditor::setState (const State& s)
{
    state = s;
    mics.clear (juce::dontSendNotification);
    if (s.mics.isEmpty())
        mics.addItem (s.mic.isEmpty() ? "None" : s.mic, 1);
    else
        mics.addItemList (s.mics, 1);
    mics.setEnabled (! s.mics.isEmpty());
    mics.setTextWhenNothingSelected ("Pick your mic");
    mics.setSelectedId (s.mics.isEmpty() ? 1 : s.mics.indexOf (s.mic) + 1, juce::dontSendNotification);
    sides.setSelectedId (s.side + 1, juce::dontSendNotification);
    hear.setToggleState (s.hear, juce::dontSendNotification);
    countIn.setToggleState (s.countIn, juce::dontSendNotification);
    recordButton.setButtonText (s.recording ? juce::String ("Stop recording") : "Record at bar " + juce::String (s.bar));
    repaint();
}

void AudioEditor::setSound (const Pattern* p, const ClipLook& l, const Channels& to)
{
    channels = to;
    look = l;
    hasSound = p != nullptr;
    sound = p != nullptr ? *p : Pattern();
    for (auto* c : std::initializer_list<juce::Component*> { &showButton, &findButton, &use, &volume, &out, &lock, &clean, &amount, &stretch, &halfButton, &doubleButton, &plainButton, &revertButton })
        c->setVisible (hasSound);
    lock.setToggleState (sound.audio.tempo > 0.0, juce::dontSendNotification);
    clean.setToggleState (sound.audio.clean > 0.0, juce::dontSendNotification);
    if (sound.audio.clean > 0.0)
        lastAmount = sound.audio.clean;
    amount.setValue (sound.audio.clean, juce::dontSendNotification);
    stretch.setValue (sound.audio.stretch, juce::dontSendNotification);
    plainButton.setEnabled (sound.audio.stretch != 1.0);
    volume.setValue (sound.audio.gainDb, juce::dontSendNotification);
    use.setSelectedId (sound.audio.side + 1, juce::dontSendNotification);
    out.clear (juce::dontSendNotification);
    out.addItem ("Its own track's", 1);
    auto chosen = 1;
    for (size_t i = 0; i < channels.size(); ++i)
    {
        out.addItem (channels[i].second, (int) i + 2);
        if (channels[i].first == sound.audio.channel)
            chosen = (int) i + 2;
    }
    out.setSelectedId (chosen, juce::dontSendNotification);
    showButton.setEnabled (hasSound && ! look.isMissing (sound.audio.path));
    repaint();
}

void AudioEditor::setDelay (double ms)
{
    if (std::abs (std::exchange (state.delayMs, ms) - ms) > 0.04)
        repaint (hearText);
}

void AudioEditor::setLevel (float peak)
{
    const auto was = std::exchange (level, juce::jmax (peak, level * 0.88f));
    const auto wasQuiet = quietFor > 120;
    quietFor = peak > 0.003f ? 0 : quietFor + 1;
    if (std::abs (was - level) > 0.0005f || wasQuiet != (quietFor > 120))
        repaint (meter.getUnion (meterText));
}

void AudioEditor::resized()
{
    auto area = getLocalBounds().reduced (14, 8);
    auto left = area.removeFromLeft (juce::jmin (520, area.getWidth() * 45 / 100));
    area.removeFromLeft (28);

    auto row = left.removeFromTop (28);
    micLabel = row.removeFromLeft (64);
    deviceButton.setBounds (row.removeFromRight (getButtonWidth (deviceButton.getButtonText())));
    row.removeFromRight (8);
    mics.setBounds (row);
    left.removeFromTop (5);
    row = left.removeFromTop (28);
    sideLabel = row.removeFromLeft (64);
    sides.setBounds (row);
    left.removeFromTop (8);
    meter = left.removeFromTop (14);
    meterText = left.removeFromTop (22);
    row = left.removeFromTop (34);
    hear.setBounds (row.removeFromLeft (130));
    hearText = row;
    left.removeFromTop (4);
    row = left.removeFromTop (36);
    recordButton.setBounds (row.removeFromLeft (190));
    row.removeFromLeft (14);
    countIn.setBounds (row.removeFromLeft (180));

    row = area.removeFromTop (28);
    bringInButton.setBounds (row.removeFromRight (getButtonWidth (bringInButton.getButtonText())));
    row.removeFromRight (6);
    revertButton.setBounds (row.removeFromRight (getButtonWidth (revertButton.getButtonText())));
    name = row.withTrimmedRight (10);
    area.removeFromTop (6);
    row = area.removeFromBottom (28);
    outLabel = row.removeFromLeft (140);
    out.setBounds (row.removeFromLeft (juce::jmin (260, row.getWidth() - 150)));
    lock.setBounds (row.removeFromRight (142));
    area.removeFromBottom (6);
    row = area.removeFromBottom (40);
    clean.setBounds (row.removeFromLeft (140).withSizeKeepingCentre (140, 28));
    amount.setBounds (row.removeFromLeft (42));
    cleanText = row.withTrimmedLeft (8);
    area.removeFromBottom (4);
    row = area.removeFromBottom (28);
    stretchLabel = row.removeFromLeft (140);
    for (auto* b : { &plainButton, &doubleButton, &halfButton })
    {
        b->setBounds (row.removeFromRight (getButtonWidth (b->getButtonText())));
        row.removeFromRight (6);
    }
    stretch.setBounds (row);
    area.removeFromBottom (6);
    row = area.removeFromBottom (30);
    area.removeFromBottom (8);
    picture = area;
    volumeLabel = row.removeFromLeft (140);
    findButton.setBounds (row.removeFromRight (getButtonWidth (findButton.getButtonText())));
    row.removeFromRight (6);
    showButton.setBounds (row.removeFromRight (getButtonWidth (showButton.getButtonText())));
    row.removeFromRight (10);
    use.setBounds (row.removeFromRight (120));
    row.removeFromRight (10);
    volume.setBounds (row);
}

void AudioEditor::paint (juce::Graphics& g)
{
    g.setColour (theme::bone);
    g.setFont (theme::heading (18.0f));
    g.drawText ("Mic", micLabel, juce::Justification::centredLeft);
    g.drawText ("Inputs", sideLabel, juce::Justification::centredLeft);

    // Silence for a while usually means it's the wrong mic
    const auto loud = level >= 0.98f;
    g.setFont (theme::typed (13.5f));
    g.drawFittedText (! state.hasInput ? "No mic is on. Pick one above." : loud ? "Too loud. Turn your mic down a little."
                                       : quietFor > 120 ? "Nothing coming in. Say something, or pick another mic." : "Your mic is working.",
                      meterText, juce::Justification::centredLeft, 1, 0.8f);
    g.drawFittedText (state.hear ? "You'll hear yourself about " + juce::String (state.delayMs, 1) + " ms late."
                                       + (state.delayMs > 25.0 ? " Audio settings has a button to make it faster." : "")
                                 : juce::String ("Use headphones for this, or it will howl."),
                      hearText, juce::Justification::centredLeft, 2, 0.9f);
    g.setColour (theme::ink);
    g.fillRect (meter);
    const auto db = juce::Decibels::gainToDecibels (level, -60.0f);
    g.setColour (loud ? theme::bone : theme::red);
    g.fillRect (meter.withWidth (juce::roundToInt ((float) meter.getWidth() * juce::jlimit (0.0f, 1.0f, 1.0f + db / 60.0f))));
    g.setColour (theme::edge);
    g.drawRect (meter, 1);

    g.setColour (theme::ink);
    g.fillRect (picture);
    g.setColour (theme::edge);
    g.drawRect (picture, 1);
    g.setColour (theme::bone);
    g.setFont (theme::heading (20.0f));
    if (! hasSound)
        return g.drawFittedText ("Nothing here yet. Press Record, or drop a sound file on this track.", picture.reduced (16), juce::Justification::centred, 2, 0.9f);

    g.drawFittedText (sound.name, name, juce::Justification::centredLeft, 1, 0.7f);
    g.setFont (theme::typed (14.0f));
    g.drawText ("Volume " + juce::String (sound.audio.gainDb, 1) + " dB", volumeLabel, juce::Justification::centredLeft);
    g.drawText ("Stretch " + juce::String (juce::roundToInt (sound.audio.stretch * 100.0)) + "%", stretchLabel, juce::Justification::centredLeft);
    g.drawText ("Mixer channel", outLabel, juce::Justification::centredLeft);
    g.drawFittedText (getCleanText(), cleanText, juce::Justification::centredLeft, 1, 0.75f);
    if (look.isMissing (sound.audio.path))
        return g.drawFittedText ("Its file is missing: " + sound.audio.path, picture.reduced (16), juce::Justification::centred, 3, 0.9f);
    const juce::Graphics::ScopedSaveState state2 (g);
    g.reduceClipRegion (picture.reduced (1));

    // Where the noise was learned from
    const auto from = picking ? juce::jmin (pickedFrom, pickedTo) : sound.audio.noiseFrom, to = picking ? juce::jmax (pickedFrom, pickedTo) : sound.audio.noiseTo;
    const auto wave = getWave();
    if (to > from)
    {
        const auto perSecond = wave.getWidth() / (sound.getLength (look.bpm) * sound.audio.toSeconds (1.0, look.bpm));
        const auto part = juce::Rectangle<double> (wave.getX() + (from - sound.audio.skip) * perSecond, picture.getY(), (to - from) * perSecond, picture.getHeight()).toFloat();
        g.setColour (theme::bone.withAlpha (0.18f));
        g.fillRect (part);
        g.setColour (theme::bone);
        g.drawRect (part, 1.0f);
        g.setFont (theme::typed (12.0f));
        g.drawText ("Noise", part.reduced (4.0f, 2.0f), juce::Justification::topLeft, false);
    }
    drawPattern (g, wave, sound, juce::jmax (1, sound.getLength (look.bpm)), theme::redText, 0, look);
}

} // namespace deadbeat
