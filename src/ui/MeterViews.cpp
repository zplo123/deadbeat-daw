#include "MeterViews.h"

namespace deadbeat
{

namespace
{
    void place (juce::Rectangle<int>& row, juce::Component& c, int width, bool fromRight = false)
    {
        c.setBounds (fromRight ? row.removeFromRight (width) : row.removeFromLeft (width));
        fromRight ? row.removeFromRight (6) : row.removeFromLeft (6);
    }

    void light (juce::Button& b, bool on)                  { b.setToggleState (on, juce::dontSendNotification); }

    void setUpPower (juce::Component& parent, juce::ToggleButton& b, const juce::String& title, std::function<void()> onClick)
    {
        b.setTitle (title);
        b.setClickingTogglesState (false);
        b.setWantsKeyboardFocus (false);
        b.onClick = std::move (onClick);
        parent.addAndMakeVisible (b);
    }

    void showChoices (juce::Button& near, const EffectParam& p, float now, std::function<void (float)> pick)
    {
        juce::PopupMenu menu;
        for (int i = 0; i < p.choices.size(); ++i)
            menu.addItem (p.choices[i], true, juce::roundToInt (now) == i, [pick, i] { pick ((float) i); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (near));
    }

    const auto tonalParams = [] { return EffectInfo::get (EffectType::tonal).params; };
    const auto loudParams = [] { return EffectInfo::get (EffectType::loudness).params; };
}

//==============================================================================
TonalView::TonalView()
{
    setUpPower (*this, power, "Tonal Balance on", [this] { onSwitch(); });
    setUpButton (*this, targetButton, {}, [this] { showTargets(); });
    targetButton.setTitle ("Tonal target");
    setUpButton (*this, broad, {}, [this] { set (tonal::view, 0.0f); });
    setUpButton (*this, fine, {}, [this] { set (tonal::view, 1.0f); });
    setUpButton (*this, average, {}, [this] { showChoices (average, tonalParams()[tonal::average], values[tonal::average], [this] (float v) { set (tonal::average, v); }); });
    average.setTitle ("Average over");
    setUpButton (*this, restart, {}, [this] { meter.reset(); repaint(); });
    for (int b = 0; b < TonalMeter::numBands; ++b)
    {
        auto& s = solo[(size_t) b];
        s.setButtonText ("Solo");
        setUpButton (*this, s, {}, [this, b] { set (tonal::listen, juce::roundToInt (values[tonal::listen]) == b + 1 ? 0.0f : (float) (b + 1)); });
        s.setTitle (juce::String ("Solo ") + TonalMeter::bandNames[(size_t) b]);
        theme::setKind ({ &s }, theme::Key::toggle);
    }
    theme::setKind ({ &broad, &fine }, theme::Key::toggle);
    theme::setKind ({ &targetButton, &average }, theme::Key::screen);
}

TonalView::~TonalView()    { pool.removeAllJobs (true, 10000); }

void TonalView::show (const EffectSettings& e)
{
    if (std::exchange (effect, e.id) != e.id)
    {
        meter.reset();
        seen = 0;
        rate = 0.0;
    }
    if (target.name != e.text)
        target = TonalTarget::find (e.text);
    values = e.values;
    light (power, e.on);
    const auto isFine = values[tonal::view] > 0.5f;
    light (broad, ! isFine);
    light (fine, isFine);
    targetButton.setButtonText (learning ? juce::String ("Listening...") : target.name);
    average.setButtonText (tonalParams()[tonal::average].format (values[tonal::average]));
    for (int b = 0; b < TonalMeter::numBands; ++b)
        light (solo[(size_t) b], juce::roundToInt (values[tonal::listen]) == b + 1);
    repaint();
}

void TonalView::update (const SoundScope* scope)
{
    if (scope == nullptr)
        return;
    if (std::exchange (rate, scope->rate.load()) != rate)
    {
        meter.prepare (rate);
        seen = scope->position.load();
    }
    const auto now = scope->position.load();
    const auto count = (int) juce::jmin (now - seen, (std::uint32_t) SoundScope::size / 2);
    if (count < 1024)
        return;
    seen = now;
    fresh.resize ((size_t) count);
    scope->read (scope->out, fresh.data(), count);
    meter.add (fresh.data(), count, tonal::averages[(size_t) juce::jlimit (0, 2, juce::roundToInt (values[tonal::average]))]);
    if (meter.hasHeard())
        curve = TonalMeter::line (meter.getCurve(), target);
    repaint (plot.getUnion (side));
}

void TonalView::showTargets()
{
    juce::PopupMenu menu;
    const auto usual = TonalTarget::usual().size();
    const auto all = TonalTarget::all();
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (i == usual)
            menu.addSectionHeader ("My targets");
        menu.addItem (all[i].name, true, all[i].name == target.name, [this, name = all[i].name] { onEdit ([name] (EffectSettings& e) { e.text = name; }); });
    }
    menu.addSeparator();
    menu.addItem ("From songs...", ! learning, false, [this] { pickSongs (false); });
    menu.addItem ("From a folder...", ! learning, false, [this] { pickSongs (true); });
    if (all.size() > usual)
        menu.addItem ("Show my targets", [] { TonalTarget::getFolder().revealToUser(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (targetButton));
}

void TonalView::pickSongs (bool folder)
{
    using F = juce::FileBrowserComponent;
    const juce::String kinds ("*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.wma;*.m4a");
    chooser = std::make_unique<juce::FileChooser> (folder ? "Pick a folder of songs" : "Pick songs", juce::File::getSpecialLocation (juce::File::userMusicDirectory), kinds);
    chooser->launchAsync (F::openMode | (folder ? F::canSelectDirectories : F::canSelectFiles | F::canSelectMultipleItems), [this, folder, kinds] (const juce::FileChooser& c)
    {
        auto files = c.getResults();
        if (files.isEmpty())
            return;
        auto name = files.size() == 1 ? files[0].getFileNameWithoutExtension() : files[0].getParentDirectory().getFileName();
        if (folder)
        {
            name = files[0].getFileName();
            files = files[0].findChildFiles (juce::File::findFiles, true, kinds);
            files.sort();
            files.removeRange (100, files.size());
        }
        learn (name, files);
    });
}

void TonalView::learn (const juce::String& wanted, const juce::Array<juce::File>& files)
{
    if (std::exchange (learning, true))
        return;
    auto name = juce::File::createLegalFileName (wanted.trim()).substring (0, 60);
    for (const auto& t : TonalTarget::usual())
        if (name.isEmpty() || t.name == name)
            name = "My target";
    targetButton.setButtonText ("Listening...");
    pool.addJob ([view = juce::Component::SafePointer<TonalView> (this), name, files, id = effect]
    {
        const auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
        const auto made = TonalTarget::fromSongs (name, files, [job] { return job != nullptr && job->shouldExit(); });
        const auto saved = made.has_value() && made->save (TonalTarget::getFolder());
        juce::MessageManager::callAsync ([view, name, saved, id]
        {
            if (view == nullptr)
                return;
            view->learning = false;
            if (saved)
            {
                view->target = TonalTarget::find (name);          // even if it replaced one with the same name
                if (view->effect == id)
                    view->onEdit ([name] (EffectSettings& e) { e.text = name; });
            }
            view->targetButton.setButtonText (view->target.name);
            view->repaint();
        });
    });
}

juce::Rectangle<int> TonalView::getColumn (int band) const
{
    const auto width = plot.getWidth() / TonalMeter::numBands;
    return plot.withWidth (width).translated (width * band, 0).reduced (5, 0);
}

void TonalView::drawBroad (juce::Graphics& g, juce::Rectangle<float>)
{
    constexpr auto reach = 12.0f;                                 // dB from the middle to an edge
    for (int b = 0; b < TonalMeter::numBands; ++b)
    {
        const auto column = getColumn (b).toFloat();
        theme::drawWell (g, column);
        const auto toY = [&] (float db) { return column.getCentreY() - juce::jlimit (-reach, reach, db) / reach * (column.getHeight() * 0.5f - 8.0f); };

        // As far as the curve can go either way in this band
        auto low = target.middle, high = target.middle;
        for (size_t i = 0; i < TonalCurve::size; ++i)
        {
            low.db[i] -= target.reach.db[i];
            high.db[i] += target.reach.db[i];
        }
        const auto middle = TonalMeter::getBand (target.middle, b), bottom = TonalMeter::getBand (low, b) - middle, top = TonalMeter::getBand (high, b) - middle;
        const auto here = TonalMeter::getBand (curve, b) - middle;
        const auto heard = meter.hasHeard(), fits = heard && here >= bottom && here <= top;
        const auto box = juce::Rectangle<float>::leftTopRightBottom (column.getX() + 14.0f, toY (top), column.getRight() - 14.0f, toY (bottom));
        g.setColour (theme::accent.withAlpha (fits ? 0.75f : 0.32f));
        g.fillRoundedRectangle (box, theme::round (box, 6.0f));
        g.setColour (theme::ink.withAlpha (0.35f));
        g.fillRect (box.getX(), column.getCentreY() - 0.5f, box.getWidth(), 1.0f);
        if (heard)
        {
            g.setColour (theme::ink);
            g.fillRoundedRectangle (juce::Rectangle<float> (box.getWidth() + 14.0f, 5.0f).withCentre ({ box.getCentreX(), toY (here) }), 2.0f);
            g.setFont (theme::typed (13.0f));
            g.setColour (theme::mid);
            if (! fits)
                g.drawText ((here > 0.0f ? "+" : "") + juce::String (here > top ? here - top : here - bottom, 1), column.reduced (8.0f, 5.0f), here > 0.0f ? juce::Justification::centredBottom : juce::Justification::centredTop);
        }
        theme::frameWell (g, column);
    }
}

void TonalView::drawFine (juce::Graphics& g, juce::Rectangle<float> area)
{
    theme::drawWell (g, area);
    constexpr auto top = 12.0f, bottom = -42.0f;
    const auto toX = [&] (double hz) { return area.getX() + (float) (std::log (hz / 20.0) / std::log (1000.0)) * area.getWidth(); };
    const auto toY = [&] (float db) { return juce::jmap (juce::jlimit (bottom, top, db), bottom, top, area.getBottom(), area.getY()); };
    const juce::Graphics::ScopedSaveState inside (g);
    g.reduceClipRegion (area.toNearestInt());

    g.setFont (theme::typed (12.0f));
    for (const auto& [hz, name] : { std::pair (50.0, "50"), { 100.0, "100" }, { 500.0, "500" }, { 1000.0, "1k" }, { 5000.0, "5k" }, { 10000.0, "10k" } })
    {
        g.setColour (theme::dim);
        g.fillRect (toX (hz), area.getY(), 1.0f, area.getHeight());
        g.setColour (theme::mid);
        g.drawText (name, (int) toX (hz) + 3, (int) area.getBottom() - 16, 40, 14, juce::Justification::centredLeft);
    }
    g.setColour (theme::low);
    for (size_t b = 1; b < TonalMeter::edges.size() - 1; ++b)
        g.fillRect (toX (TonalMeter::edges[b]), area.getY(), 1.0f, area.getHeight());

    juce::Path band, line;
    for (int i = 0; i < TonalCurve::size; ++i)
    {
        const auto x = toX (TonalCurve::getFrequency (i)), y = toY (target.middle.db[(size_t) i] + target.reach.db[(size_t) i]);
        i == 0 ? band.startNewSubPath (x, y) : band.lineTo (x, y);
        i == 0 ? line.startNewSubPath (x, toY (curve.db[0])) : line.lineTo (x, toY (curve.db[(size_t) i]));
    }
    for (int i = TonalCurve::size; --i >= 0;)
        band.lineTo (toX (TonalCurve::getFrequency (i)), toY (target.middle.db[(size_t) i] - target.reach.db[(size_t) i]));
    band.closeSubPath();
    g.setColour (theme::accent.withAlpha (0.55f));
    g.fillPath (band);
    if (meter.hasHeard())
    {
        g.setColour (theme::ink);
        g.strokePath (line, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved));
    }
    theme::frameWell (g, area);
}

// Too squashed at one end, and too spiky at the other
void TonalView::drawCrest (juce::Graphics& g, juce::Rectangle<float> area)
{
    theme::drawWell (g, area);
    constexpr auto top = 22.0f;
    const auto toY = [&] (float db) { return juce::jmap (juce::jlimit (0.0f, top, db), 0.0f, top, area.getBottom() - 8.0f, area.getY() + 8.0f); };
    const auto crest = meter.getCrest();
    const auto fits = crest >= target.crestLow && crest <= target.crestHigh;
    const auto box = juce::Rectangle<float>::leftTopRightBottom (area.getX() + 12.0f, toY (target.crestHigh), area.getRight() - 12.0f, toY (target.crestLow));
    g.setColour (theme::accent.withAlpha (fits ? 0.75f : 0.32f));
    g.fillRoundedRectangle (box, theme::round (box, 6.0f));
    if (crest > 0.0f)
    {
        g.setColour (theme::ink);
        g.fillRoundedRectangle (juce::Rectangle<float> (box.getWidth() + 12.0f, 5.0f).withCentre ({ box.getCentreX(), toY (crest) }), 2.0f);
    }
    theme::frameWell (g, area);
}

void TonalView::paint (juce::Graphics& g)
{
    g.fillAll (theme::plate);
    if (plot.isEmpty())
        return;
    const auto isFine = values[tonal::view] > 0.5f;
    isFine ? drawFine (g, plot.toFloat()) : drawBroad (g, plot.toFloat());
    drawCrest (g, side.toFloat());
    g.setColour (theme::ink);
    g.setFont (theme::heading (16.0f));
    for (int b = 0; b < TonalMeter::numBands; ++b)
    {
        // Over its own part of the curve in the fine view
        const auto toX = [&] (double hz) { return plot.getX() + (int) (std::log (hz / 20.0) / std::log (1000.0) * plot.getWidth()); };
        const auto column = isFine ? juce::Rectangle<int>::leftTopRightBottom (toX (TonalMeter::edges[(size_t) b]), plot.getY(), toX (TonalMeter::edges[(size_t) b + 1]), plot.getBottom()) : getColumn (b);
        g.drawFittedText (TonalMeter::bandNames[(size_t) b], column.withY (plot.getY() - 24).withHeight (22), juce::Justification::centred, 1);
    }
    g.drawText ("Punch", side.withY (plot.getY() - 24).withHeight (22), juce::Justification::centred);
}

void TonalView::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    if (area.isEmpty())
        return;
    auto top = area.removeFromTop (28);
    place (top, targetButton, 190);
    place (top, broad, getButtonWidth (broad.getButtonText()));
    place (top, fine, getButtonWidth (fine.getButtonText()));
    place (top, power, 28, true);
    place (top, restart, getButtonWidth (restart.getButtonText()), true);
    place (top, average, 64, true);
    area.removeFromTop (30);
    auto bottom = area.removeFromBottom (28);
    area.removeFromBottom (6);
    side = area.removeFromRight (76);
    area.removeFromRight (10);
    plot = area;
    for (int b = 0; b < TonalMeter::numBands; ++b)
        solo[(size_t) b].setBounds (getColumn (b).withY (bottom.getY()).withHeight (28).withSizeKeepingCentre (62, 28));
}

//==============================================================================
LoudnessView::LoudnessView()
{
    setUpPower (*this, power, "Loudness Meter on", [this] { onSwitch(); });
    setUpButton (*this, targetButton, {}, [this] { showChoices (targetButton, loudParams()[loud::target], values[loud::target], [this] (float v) { set (loud::target, v); }); });
    setUpButton (*this, span, {}, [this] { showChoices (span, loudParams()[loud::span], values[loud::span], [this] (float v) { set (loud::span, v); }); });
    setUpButton (*this, onPlay, {}, [this] { set (loud::restart, values[loud::restart] > 0.5f ? 0.0f : 1.0f); });
    setUpButton (*this, restart, {}, [this] { if (scope != nullptr) scope->wantsReset = true; });
    restart.setTitle ("Reset loudness");
    targetButton.setTitle ("Loudness target");
    span.setTitle ("Time shown");
    theme::setKind ({ &targetButton, &span }, theme::Key::screen);
    theme::setKind ({ &onPlay }, theme::Key::toggle);
    for (const auto& [slider, p, unit] : { std::tuple (&level, (int) loud::level, " LUFS"), { &ceiling, (int) loud::ceiling, " dB" } })
    {
        *slider = std::make_unique<ParamSlider> (loudParams()[(size_t) p], loudParams()[(size_t) p].initial);
        (*slider)->say = [unit = juce::String (unit)] (float v) { return juce::String (v, 1) + unit; };
        (*slider)->onValueChange = [this, p, s = slider->get()] { set (p, (float) s->getValue()); };
        addChildComponent (**slider);
    }
}

LoudnessView::~LoudnessView() = default;

void LoudnessView::show (const EffectSettings& e)
{
    values = e.values;
    light (power, e.on);
    light (onPlay, values[loud::restart] > 0.5f);
    targetButton.setButtonText (loudParams()[loud::target].format (values[loud::target]));
    span.setButtonText (loudParams()[loud::span].format (values[loud::span]));
    const auto isOwn = juce::roundToInt (values[loud::target]) == (int) loud::targets().size() - 1;
    level->setVisible (isOwn);
    ceiling->setVisible (isOwn);
    level->setValue (values[loud::level], juce::dontSendNotification);
    ceiling->setValue (values[loud::ceiling], juce::dontSendNotification);
    repaint();
}

void LoudnessView::update (std::shared_ptr<const LoudnessScope> s)
{
    const auto isOther = scope != s;
    scope = std::move (s);
    if (scope == nullptr)
        return;
    const auto isNew = std::exchange (seen, scope->count.load()) != seen;
    still = isNew ? 0 : juce::jmin (still + 1, 1000);
    if (isNew || isOther || still == 15)
        repaint (numbers.getUnion (history));
}

void LoudnessView::drawNumbers (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto r = scope != nullptr ? scope->get() : LoudnessMeter::Reading();
    const auto target = loud::getTarget (values);
    const auto write = [] (float v) { return v <= -90.0f ? juce::String ("--") : juce::String (v, 1); };
    const auto isLive = still < 15;

    auto big = area.removeFromTop (juce::jlimit (92, 128, area.getHeight() * 36 / 100));
    theme::drawWell (g, big.toFloat());
    big.reduce (12, 7);
    g.setColour (theme::mid);
    g.setFont (theme::heading (16.0f));
    g.drawText ("Integrated", big.removeFromTop (20), juce::Justification::centredLeft);
    auto under = big.removeFromBottom (20);
    g.setColour (theme::ink);
    g.setFont (theme::typed (juce::jmin (48.0f, (float) big.getHeight())));
    g.drawText (write (r.integrated), big, juce::Justification::centredLeft);
    g.setFont (theme::typed (14.0f));
    g.setColour (theme::mid);
    g.drawText ("LUFS", under, juce::Justification::centredLeft);
    if (r.integrated > -90.0f)
    {
        const auto off = r.integrated - target.level;
        g.setColour (theme::ink);
        g.drawText ((off > 0.0f ? "+" : "") + juce::String (off, 1) + " LU", under, juce::Justification::centredRight);
    }

    area.removeFromTop (8);
    struct Line { const char* name; juce::String value; bool over; };
    const std::array<Line, 7> lines { { { "Short-term", write (isLive ? r.shortTerm : -120.0f), false }, { "Momentary", write (isLive ? r.momentary : -120.0f), false },
                                        { "Loudest", write (r.maxShort), false }, { "Range", juce::String (r.range, 1), false }, { "True peak", write (r.maxPeak), r.maxPeak > target.ceiling },
                                        { "Dynamics", juce::String (r.getDynamics(), 1), false }, { "Dynamics now", juce::String (isLive ? r.getDynamicsNow() : 0.0f, 1), false } } };
    const auto height = juce::jmin (30, area.getHeight() / (int) lines.size());
    for (const auto& line : lines)
    {
        auto row = area.removeFromTop (height);
        if (line.over)
        {
            const auto box = row.toFloat().reduced (0.0f, 1.0f);
            g.setColour (theme::accent);
            g.fillRoundedRectangle (box, theme::round (box, 5.0f));
        }
        g.setColour (line.over ? theme::onAccent : theme::mid);
        g.setFont (theme::heading (16.0f));
        g.drawText (line.name, row.reduced (8, 0), juce::Justification::centredLeft);
        g.setColour (line.over ? theme::onAccent : theme::ink);
        g.setFont (theme::typed (16.0f));
        g.drawText (line.value, row.reduced (8, 0), juce::Justification::centredRight);
    }
}

void LoudnessView::drawHistory (juce::Graphics& g, juce::Rectangle<float> area)
{
    theme::drawWell (g, area);
    constexpr auto top = 0.0f, bottom = -42.0f;
    const auto toY = [&] (float v) { return juce::jmap (juce::jlimit (bottom, top, v), bottom, top, area.getBottom(), area.getY()); };
    const auto target = loud::getTarget (values);
    const juce::Graphics::ScopedSaveState inside (g);
    g.reduceClipRegion (area.toNearestInt());
    auto across = area.withTrimmedRight (88.0f);

    if (scope != nullptr)
    {
        constexpr std::array<int, 4> spans { 150, 600, 2400, 6000 };
        const auto shown = spans[(size_t) juce::jlimit (0, 3, juce::roundToInt (values[loud::span]))];
        const auto count = scope->count.load (std::memory_order_acquire);
        const auto n = juce::jmin (shown, (int) count, LoudnessScope::size);
        const auto step = across.getWidth() / (float) shown;
        juce::Path body, line;
        auto lastX = -10.0f, most = LoudnessMeter::nothing, mostMomentary = most, peak = most;
        auto begun = false;
        for (int i = 0; i < n; ++i)
        {
            const auto& m = scope->history[(count - (std::uint32_t) (n - i)) % LoudnessScope::size];
            most = juce::jmax (most, m.shortTerm.load (std::memory_order_relaxed));
            mostMomentary = juce::jmax (mostMomentary, m.momentary.load (std::memory_order_relaxed));
            peak = juce::jmax (peak, m.peak.load (std::memory_order_relaxed));
            const auto x = across.getRight() - (float) (n - i) * step;
            if (x - lastX < 1.5f && i < n - 1)
                continue;
            if (! begun)
                body.startNewSubPath (x, area.getBottom());
            body.lineTo (x, toY (most));
            begun ? line.lineTo (x, toY (mostMomentary)) : line.startNewSubPath (x, toY (mostMomentary));
            begun = true;
            if (peak > target.ceiling)
            {
                g.setColour (theme::accent);
                g.fillRect (x - 1.0f, area.getY(), juce::jmax (2.0f, step), 9.0f);
            }
            lastX = x;
            most = mostMomentary = peak = LoudnessMeter::nothing;
        }
        if (begun)
        {
            body.lineTo (across.getRight(), area.getBottom());
            body.closeSubPath();
            g.setColour (theme::accent.withAlpha (0.62f));
            g.fillPath (body);
            g.setColour (theme::ink.withAlpha (0.55f));
            g.strokePath (line, juce::PathStrokeType (1.2f));
        }

        // How much of the time it has been at each loudness
        const auto spread = area.withTrimmedLeft (area.getWidth() - 52.0f);
        std::array<int, 85> steps {};
        for (size_t i = 0; i < scope->spread.size(); ++i)
            steps[i / 10] += scope->spread[i].load (std::memory_order_relaxed);
        const auto biggest = *std::max_element (steps.begin(), steps.end());
        g.setColour (theme::ink.withAlpha (0.6f));
        for (size_t i = 0; biggest > 0 && i < steps.size(); ++i)
            if (steps[i] > 0)
            {
                const auto low = -70.0f + (float) i;
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (spread.getRight() - spread.getWidth() * (float) steps[i] / (float) biggest, toY (low + 1.0f) + 0.5f, spread.getRight(), toY (low) - 0.5f));
            }
    }

    g.setFont (theme::typed (12.0f));
    for (int v = -6; v > (int) bottom; v -= 6)
    {
        g.setColour (theme::low.withMultipliedAlpha (0.6f));
        g.fillRect (area.getX(), toY ((float) v), area.getWidth(), 1.0f);
        g.setColour (theme::mid);
        g.drawText (juce::String (v), juce::Rectangle<float> (across.getRight() + 4.0f, toY ((float) v) - 15.0f, 30.0f, 14.0f), juce::Justification::centredLeft);
    }
    g.setColour (theme::ink);
    g.fillRect (area.getX(), toY (target.level) - 1.0f, across.getWidth(), 2.0f);
    theme::frameWell (g, area);
}

void LoudnessView::paint (juce::Graphics& g)
{
    g.fillAll (theme::plate);
    if (numbers.isEmpty())
        return;
    drawNumbers (g, numbers);
    drawHistory (g, history.toFloat());
}

void LoudnessView::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    if (area.isEmpty())
        return;
    auto top = area.removeFromTop (28);
    place (top, targetButton, 140);
    place (top, *level, 150);
    top.removeFromLeft (6);
    place (top, *ceiling, 150);
    place (top, power, 28, true);
    place (top, restart, getButtonWidth (restart.getButtonText()), true);
    place (top, onPlay, getButtonWidth (onPlay.getButtonText()), true);
    place (top, span, 78, true);
    area.removeFromTop (8);
    numbers = area.removeFromLeft (212);
    area.removeFromLeft (10);
    history = area;
}

} // namespace deadbeat
