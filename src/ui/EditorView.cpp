#include "EditorView.h"

namespace deadbeat
{

namespace { constexpr int rowHeight = 46; }

class EditorView::Row final : public juce::Button
{
public:
    explicit Row (EditorView& v) : Button ({}), view (v)
    {
        setWantsKeyboardFocus (false);
        setTooltip ("Click to work on this sound. Bright ones play in this part of the song, and dim ones don't. Right-click to rename, move or remove it");
        onClick = [this] { view.onChoose (sound.track); };
    }

    void show (const Sound& s)
    {
        if (sound == s)
            return;
        sound = s;
        setTitle ("Edit " + s.name);
        setToggleState (s.chosen, juce::dontSendNotification);
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            view.onMenu (sound.track, *this);
        else
            Button::mouseDown (e);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu())
            view.onRename (sound.track, *this);
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto block = getLocalBounds().toFloat().reduced (4.0f, 2.0f);
        const auto words = theme::drawKey (g, theme::Key::name, block, sound.chosen, over, ! sound.plays);
        auto area = getLocalBounds().withTrimmedLeft (14).withTrimmedRight (4).reduced (0, 5);
        if (sound.what.isNotEmpty())
        {
            g.setColour (sound.chosen ? words : theme::mid);
            g.setFont (theme::typed (11.5f));
            g.drawFittedText (sound.what, area.removeFromBottom (14), juce::Justification::centredLeft, 1, 0.8f);
        }
        g.setColour (sound.plays || sound.chosen ? words : theme::mid);
        g.setFont (theme::heading (17.5f));
        g.drawFittedText (sound.name, area, juce::Justification::centredLeft, 1, 0.6f);
    }

    Sound sound;

private:
    EditorView& view;
};

EditorView::EditorView()
{
    setTitle ("Editor");
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    setUpButton (*this, addButton, "Add a drum machine, a synth, or an audio track for your mic", [this] { onAdd(); });
    addButton.setTitle ("Add a sound here");
    setUpButton (*this, startButton, "Puts an empty clip in the song, ready to fill in", [this] { onStart(); });
    theme::setLit (startButton, true);
    startButton.setVisible (false);
}

EditorView::~EditorView() = default;

void EditorView::setSounds (const std::vector<Sound>& all)
{
    const auto more = all.size() != sounds.size();
    const auto moved = more || ! std::equal (all.begin(), all.end(), sounds.begin(), [] (const Sound& a, const Sound& b) { return a.chosen == b.chosen; });
    sounds = all;

    // Spare ones are hidden rather than deleted, as one may be in the middle of removing its sound
    while (rows.size() < all.size())
        list.addChildComponent (*rows.emplace_back (std::make_unique<Row> (*this)));
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i]->setVisible (i < all.size());
        if (i < all.size())
            rows[i]->show (all[i]);
    }
    if (more)
        resized();

    // Keep the chosen one in sight
    for (int i = 0; moved && i < (int) all.size(); ++i)
        if (all[(size_t) i].chosen)
        {
            const auto top = viewport.getViewPositionY(), lowest = (i + 1) * rowHeight - viewport.getHeight();
            viewport.setViewPosition (0, juce::jmin (i * rowHeight, juce::jmax (top, lowest)));
        }
}

void EditorView::show (juce::Component* newMain, juce::Component* newSide, int width)
{
    const auto same = main == newMain && side == newSide && sideWidth == width;
    startButton.setVisible (false);
    if (std::exchange (nothing, {}).isNotEmpty())
        repaint();
    if (same)
        return;

    for (auto* old : { main, side })
        if (old != nullptr && old != newMain && old != newSide)
            old->setVisible (false);
    main = newMain;
    side = newSide;
    sideWidth = width;
    for (auto* c : { main, side })
        if (c != nullptr)
            addAndMakeVisible (c);
    resized();
    repaint();
}

void EditorView::showNothing (const juce::String& why, const juce::String& start, juce::Component* newSide, int width)
{
    show (nullptr, newSide, width);
    nothing = why;
    startButton.setButtonText (start);
    startButton.setVisible (start.isNotEmpty());
    resized();
    repaint();
}

void EditorView::paint (juce::Graphics& g)
{
    g.fillAll (theme::plate);
    g.setColour (theme::low);
    g.fillRect (listWidth - 1, 0, 1, getHeight());
    if (side != nullptr)
        g.fillRect (side->getX() - 1, 0, 1, getHeight());
    if (nothing.isEmpty())
        return;
    g.setColour (theme::ink);
    g.setFont (theme::heading (22.0f));
    g.drawFittedText (nothing, middle.withSizeKeepingCentre (middle.getWidth() - 20, 40).translated (0, -34), juce::Justification::centred, 1, 0.6f);
}

void EditorView::resized()
{
    auto area = getLocalBounds();
    auto left = area.removeFromLeft (listWidth).withTrimmedRight (1);
    addButton.setBounds (left.removeFromBottom (38).reduced (5, 4));
    viewport.setBounds (left);
    const auto width = left.getWidth() - ((int) sounds.size() * rowHeight > left.getHeight() ? 8 : 0);
    list.setSize (width, (int) sounds.size() * rowHeight);
    for (int i = 0; i < (int) rows.size(); ++i)
        rows[(size_t) i]->setBounds (0, i * rowHeight, width, rowHeight);

    if (side != nullptr)
    {
        side->setBounds (area.removeFromRight (juce::jmax (sideWidth, area.getWidth() * 42 / 100)));
        area.removeFromRight (1);
    }
    middle = area;
    if (main != nullptr)
        main->setBounds (area);
    startButton.setBounds (area.withSizeKeepingCentre (220, 34).translated (0, 12));
}

} // namespace deadbeat
