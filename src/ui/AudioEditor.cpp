#include "AudioEditor.h"

namespace deadbeat
{

AudioEditor::AudioEditor()
    : knobs ([]
      {
          using S = SoundShape;
          using U = EffectParam::Unit;
          constexpr auto semitones = (float) AudioFile::maxPitch, longest = (float) AudioFile::maxFade * 1000.0f;
          std::vector<ShapeKnobs::Group> groups {
              { "Pitch", { { pitch, { "pitch", "Pitch", -semitones, semitones, 0, 0, U::semitones } }, ShapeKnobs::shape (S::fine) } },
              { "Volume", { { gain, { "gain", "Volume", AudioFile::minGainDb, AudioFile::maxGainDb, 0, 0, U::dB } }, { fadeIn, { "in", "Fade in", 0, longest, 0, 1000, U::ms } },
                            { fadeOut, { "out", "Fade out", 0, longest, 0, 1000, U::ms } }, ShapeKnobs::shape (S::pan) } },
              { "Filter", ShapeKnobs::shapes ({ S::filter, S::cutoff, S::reso }) },
              { "Effects", ShapeKnobs::shapes ({ S::boost, S::tone, S::ring, S::ringFreq, S::room, S::roomSize, S::delay }) } };
          return groups;
      }()),
      switches ({ { backwards, "Reverse" }, { SoundShape::normalize, "Normalize" }, { tape, "Tape" } })
{
    addAndMakeVisible (knobs);
    addAndMakeVisible (switches);
    knobs.onChange = [this] (int id, float v)
    {
        onEdit ([=] (AudioFile& a)
        {
            switch (id)
            {
                case pitch:    a.pitch = std::round (v * 10.0) / 10.0; break;
                case gain:     a.gainDb = std::round (v * 10.0) / 10.0; break;
                case fadeIn:   a.fadeIn = std::round (v) * 0.001; break;
                case fadeOut:  a.fadeOut = std::round (v) * 0.001; break;
                default:       a.shape[id] = v; break;
            }
        });
    };
    switches.onChange = [this] (int id, bool on)
    {
        if (id == backwards)
            return onReverse();
        onEdit ([=] (AudioFile& a)
        {
            if (id == tape)
                a.tape = on;
            else
                a.shape[id] = on ? 1.0f : 0.0f;
        });
    };

    setTitle ("Audio editor");
    setUpButton (*this, fasterButton, "Switches to a quicker way of using your mic", [this] { onFaster(); });
    fasterButton.setTitle ("Make the mic faster");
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
    theme::setLit (recordButton, true);

    mics.setTitle ("Microphone");
    mics.onChange = [this] { onMic (mics.getText()); };
    sides.addItemList ({ "Stereo", "Input 1", "Input 2" }, 1);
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

    stretch.setTitle ("Stretch");
    stretch.setTooltip ("Makes it longer or shorter without changing its pitch. Double-click for its own length");
    stretch.setRange (0.25, 4.0);
    stretch.setSkewFactorFromMidPoint (1.0);
    stretch.setDoubleClickReturnValue (true, 1.0);
    stretch.setWantsKeyboardFocus (false);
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
    const auto there = juce::jlimit (0.0, sound.audio.seconds, sound.audio.skip + sound.audio.toSeconds (steps, look.bpm));
    return sound.audio.backwards ? sound.audio.seconds - there : there;      // noise is looked for before it's turned round
}

void AudioEditor::mouseDown (const juce::MouseEvent& e)
{
    picking = ! mic && hasSound && picture.contains (e.getPosition()) && ! e.mods.isPopupMenu();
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
    return busy ? juce::String ("Working on it...") : sound.audio.clean == 0.0 ? juce::String() : juce::String (juce::roundToInt (sound.audio.clean * 100.0)) + "%";
}

void AudioEditor::showMic (bool on)
{
    if (std::exchange (mic, on) == on)
        return;
    showParts();
    repaint();
}

void AudioEditor::showParts()
{
    for (auto* c : std::initializer_list<juce::Component*> { &deviceButton, &recordButton, &mics, &sides, &hear, &countIn })
        c->setVisible (mic);
    for (auto* c : std::initializer_list<juce::Component*> { &showButton, &findButton, &use, &out, &lock, &clean, &amount, &stretch, &halfButton, &doubleButton, &plainButton, &revertButton, &knobs, &switches })
        c->setVisible (! mic && hasSound);
    showFaster();
}

// Only while you're hearing yourself late enough to notice
void AudioEditor::showFaster()    { fasterButton.setVisible (mic && state.hear && state.canGoFaster && ! state.recording && state.delayMs > 20.0); }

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
    showFaster();
    recordButton.setButtonText (s.recording ? juce::String ("Stop recording") : "Record at bar " + juce::String (s.bar));
    repaint();
}

void AudioEditor::setSound (const Pattern* p, const ClipLook& l, const Channels& to)
{
    channels = to;
    look = l;
    const auto had = std::exchange (hasSound, p != nullptr);
    if (had != hasSound)
        resized();
    sound = p != nullptr ? *p : Pattern();
    showParts();
    knobs.show (sound.audio.shape);
    knobs.set (pitch, (float) sound.audio.pitch);
    knobs.set (gain, (float) sound.audio.gainDb);
    knobs.set (fadeIn, (float) sound.audio.fadeIn * 1000.0f);
    knobs.set (fadeOut, (float) sound.audio.fadeOut * 1000.0f);
    switches.set (backwards, sound.audio.backwards);
    switches.set (tape, sound.audio.tape);
    switches.set (SoundShape::normalize, sound.audio.shape.isOn (SoundShape::normalize));
    lock.setToggleState (sound.audio.tempo > 0.0, juce::dontSendNotification);
    clean.setToggleState (sound.audio.clean > 0.0, juce::dontSendNotification);
    if (sound.audio.clean > 0.0)
        lastAmount = sound.audio.clean;
    amount.setValue (sound.audio.clean, juce::dontSendNotification);
    stretch.setValue (sound.audio.stretch, juce::dontSendNotification);
    plainButton.setEnabled (sound.audio.stretch != 1.0);
    use.setSelectedId (sound.audio.side + 1, juce::dontSendNotification);
    out.clear (juce::dontSendNotification);
    out.addItem ("This track", 1);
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
    showFaster();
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
    const auto gapAfter = [] (juce::Rectangle<int>& row, int width) { auto part = row.removeFromLeft (width); row.removeFromLeft (8); return part; };

    // Recording
    auto left = area.withWidth (juce::jmin (620, area.getWidth()));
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
    fasterButton.setBounds (row.removeFromRight (getButtonWidth (fasterButton.getButtonText())).withSizeKeepingCentre (getButtonWidth (fasterButton.getButtonText()), 28));
    hearText = row;
    left.removeFromTop (4);
    row = left.removeFromTop (36);
    recordButton.setBounds (row.removeFromLeft (190));
    row.removeFromLeft (14);
    countIn.setBounds (row.removeFromLeft (180));

    // The sound
    row = area.removeFromTop (28);
    bringInButton.setBounds (row.removeFromRight (getButtonWidth (bringInButton.getButtonText())));
    row.removeFromRight (6);
    revertButton.setBounds (row.removeFromRight (getButtonWidth (revertButton.getButtonText())));
    name = row.withTrimmedRight (10);
    area.removeFromTop (6);
    picture = hasSound ? area.removeFromTop (juce::jlimit (64, 92, area.getHeight() / 5)) : area;
    area.removeFromTop (8);

    row = area.removeFromBottom (40);
    clean.setBounds (row.removeFromLeft (136).withSizeKeepingCentre (136, 28));
    amount.setBounds (row.removeFromLeft (42));
    cleanText = row.removeFromLeft (120).withTrimmedLeft (8);
    lock.setBounds (row.removeFromRight (142).withSizeKeepingCentre (142, 28));
    row.removeFromRight (16);
    out.setBounds (row.removeFromRight (juce::jmin (220, row.getWidth() / 2)).withSizeKeepingCentre (juce::jmin (220, row.getWidth() / 2), 28));
    outLabel = row.removeFromRight (104);
    area.removeFromBottom (4);

    row = area.removeFromBottom (28);
    stretchLabel = row.removeFromLeft (110);
    for (auto* b : { &plainButton, &doubleButton, &halfButton })
    {
        b->setBounds (row.removeFromRight (getButtonWidth (b->getButtonText())));
        row.removeFromRight (6);
    }
    stretch.setBounds (row);
    area.removeFromBottom (6);

    row = area.removeFromBottom (28);
    switches.setBounds (gapAfter (row, switches.getNeededWidth()));
    use.setBounds (gapAfter (row, 120));
    findButton.setBounds (row.removeFromRight (getButtonWidth (findButton.getButtonText())));
    row.removeFromRight (6);
    showButton.setBounds (row.removeFromRight (getButtonWidth (showButton.getButtonText())));
    area.removeFromBottom (8);
    knobs.setBounds (area);
}

void AudioEditor::paint (juce::Graphics& g)
{
    mic ? paintMic (g) : paintSound (g);
}

void AudioEditor::paintMic (juce::Graphics& g)
{
    g.setColour (theme::ink);
    g.setFont (theme::heading (18.0f));
    g.drawText ("Mic", micLabel, juce::Justification::centredLeft);
    g.drawText ("Inputs", sideLabel, juce::Justification::centredLeft);

    // Silence for a while usually means it's the wrong mic
    const auto loud = level >= 0.98f;
    g.setFont (theme::typed (13.5f));
    g.drawFittedText (! state.hasInput ? "No mic" : loud ? "Too loud" : quietFor > 120 ? "Silent" : "",
                      meterText, juce::Justification::centredLeft, 1, 0.8f);
    g.drawFittedText (state.hear ? juce::String (state.delayMs, 1) + " ms"
                                 : juce::String ("Use headphones"),
                      hearText, juce::Justification::centredLeft, 2, 0.9f);
    theme::drawWell (g, meter.toFloat(), 3.0f);
    const auto db = juce::Decibels::gainToDecibels (level, -60.0f);
    g.setColour (loud ? theme::ink : theme::accent);
    const auto lit = meter.toFloat().reduced (2.0f);
    g.fillRoundedRectangle (lit.withWidth (lit.getWidth() * juce::jlimit (0.0f, 1.0f, 1.0f + db / 60.0f)), 1.5f);
}

void AudioEditor::paintSound (juce::Graphics& g)
{
    theme::drawWell (g, picture.toFloat());
    g.setColour (theme::ink);
    g.setFont (theme::heading (20.0f));
    if (! hasSound)
        return g.drawFittedText ("Drop a sound here", picture.reduced (16), juce::Justification::centred, 2, 0.9f);

    g.drawFittedText (sound.name, name, juce::Justification::centredLeft, 1, 0.7f);
    g.setFont (theme::typed (14.0f));
    g.drawText ("Stretch " + juce::String (juce::roundToInt (sound.audio.stretch * 100.0)) + "%", stretchLabel, juce::Justification::centredLeft);
    g.drawText ("Mixer channel", outLabel, juce::Justification::centredLeft);
    g.drawFittedText (getCleanText(), cleanText, juce::Justification::centredLeft, 1, 0.75f);
    if (look.isMissing (sound.audio.path))
        return g.drawFittedText ("Its file is missing: " + sound.audio.path, picture.reduced (16), juce::Justification::centred, 3, 0.9f);
    const juce::Graphics::ScopedSaveState state2 (g);
    g.reduceClipRegion (picture.reduced (1));

    // Where the noise was learned from
    auto from = picking ? juce::jmin (pickedFrom, pickedTo) : sound.audio.noiseFrom, to = picking ? juce::jmax (pickedFrom, pickedTo) : sound.audio.noiseTo;
    if (sound.audio.backwards)
        from = sound.audio.seconds - std::exchange (to, sound.audio.seconds - from);
    const auto wave = getWave();
    if (to > from)
    {
        const auto perSecond = wave.getWidth() / (sound.getLength (look.bpm) * sound.audio.toSeconds (1.0, look.bpm));
        const auto part = juce::Rectangle<double> (wave.getX() + (from - sound.audio.skip) * perSecond, picture.getY(), (to - from) * perSecond, picture.getHeight()).toFloat();
        g.setColour (theme::accent.withAlpha (0.25f));
        g.fillRect (part);
        g.setColour (theme::accent);
        g.drawRect (part, 1.0f);
        g.setFont (theme::typed (12.0f));
        g.drawText ("Noise", part.reduced (4.0f, 2.0f), juce::Justification::topLeft, false);
    }
    drawPattern (g, wave, sound, juce::jmax (1, sound.getLength (look.bpm)), theme::ink, 0, look);
}

} // namespace deadbeat
