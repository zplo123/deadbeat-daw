#include "SampleBrowser.h"

namespace deadbeat
{

SampleBrowser::List::List (const juce::String& name) : ListBox (name)
{
    setModel (this);
    setRowHeight (25);
    setTitle (name);
    getViewport()->setScrollBarThickness (10);
}

void SampleBrowser::List::setRows (std::vector<Row> newRows, int rowToSelect)
{
    const juce::ScopedValueSetter<bool> scope (quiet, true);   // only the user's own moves should play sounds
    deselectAllRows();
    rows = std::move (newRows);
    updateContent();

    if (rowToSelect >= 0)
        selectRow (rowToSelect);
    else
        setVerticalPosition (0.0);

    repaint();
}

int SampleBrowser::List::getValue() const
{
    const auto row = getSelectedRow();
    return juce::isPositiveAndBelow (row, (int) rows.size()) ? rows[(size_t) row].value : -1;
}

int SampleBrowser::List::getNumRows()                          { return (int) rows.size(); }
juce::String SampleBrowser::List::getNameForRow (int row)      { return juce::isPositiveAndBelow (row, (int) rows.size()) ? rows[(size_t) row].left : juce::String(); }
juce::String SampleBrowser::List::getTooltipForRow (int)       { return onAccept != nullptr ? "Click to hear it, double-click to use it" : ""; }
void SampleBrowser::List::selectedRowsChanged (int row)        { if (! quiet && row >= 0) onSelect(); }
void SampleBrowser::List::listBoxItemDoubleClicked (int, const juce::MouseEvent&)    { if (onAccept) onAccept(); }
void SampleBrowser::List::returnKeyPressed (int)               { if (onAccept) onAccept(); }

void SampleBrowser::List::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool isSelected)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    if (isSelected)
        theme::drawKey (g, theme::Key::action, juce::Rectangle<int> (width, height).toFloat().reduced (3.0f, 1.0f), true, false, false, 4.0f);

    const auto& item = rows[(size_t) row];
    auto area = juce::Rectangle<int> (width, height).reduced (10, 0);
    const auto font = theme::typed (13.0f);
    g.setColour (isSelected ? theme::onAccent : theme::mid);
    g.setFont (font);
    g.drawText (item.right, area.removeFromRight (juce::GlyphArrangement::getStringWidthInt (font, item.right) + 4), juce::Justification::centredRight);
    g.setColour (isSelected ? theme::onAccent : theme::ink);
    g.setFont (theme::heading (16.0f));
    g.drawText (item.left, area, juce::Justification::centredLeft);
}

//==============================================================================
SampleBrowser::SampleBrowser()
{
    setTitle ("Drum sounds");
    for (auto* child : std::initializer_list<juce::Component*> { &genres, &types, &sounds, &search, &editor })
        addAndMakeVisible (child);
    setUpButton (*this, folderButton, "Choose the folder your samples are in", [this] { onChooseFolder(); });
    setUpButton (*this, useButton, "Put the chosen sound on this drum", [this] { accept(); });
    theme::setLit (useButton, true);
    setUpButton (*this, soundsTab, {}, [this] { showSampler (false); });
    setUpButton (*this, editTab, {}, [this] { showSampler (true); });
    setUpButton (*this, closeButton, {}, [this] { onClose(); });
    theme::setKind ({ &soundsTab, &editTab }, theme::Key::toggle);
    theme::setKind ({ &closeButton }, theme::Key::name);
    theme::setIcon (closeButton, "close");
    closeButton.setTitle ("Close drum sounds");
    soundsTab.setTitle ("Drum sounds list");
    editTab.setTitle ("Edit drum sound");
    showSampler (false);

    search.setFont (theme::typed (15.0f));
    search.setIndents (8, 5);
    search.setTitle ("Search");
    search.setTextToShowWhenEmpty ("Search", theme::mid);
    search.onTextChange = [this] { refreshSounds(); };
    search.onEscapeKey = [this] { search.clear(); };
    search.onReturnKey = [this] { sounds.grabKeyboardFocus(); sounds.selectRow (0); };

    genres.onSelect = [this] { genre = genres.getValue(); refreshTypes(); refreshSounds(); };
    types.onSelect = [this] { type = types.getValue(); refreshSounds(); };
    sounds.onSelect = [this] { showProblem ({}); onAudition (library->sounds[(size_t) sounds.getValue()].path); };
    sounds.onAccept = [this] { accept(); };
    setLibrary (nullptr, {});
}

void SampleBrowser::showSampler (bool on)
{
    sampling = on;
    soundsTab.setToggleState (! on, juce::dontSendNotification);
    editTab.setToggleState (on, juce::dontSendNotification);
    editor.setVisible (on);
    for (auto* child : std::initializer_list<juce::Component*> { &genres, &types, &sounds, &search, &folderButton, &useButton })
        child->setVisible (! on);
    repaint();
}

void SampleBrowser::setLibrary (LibraryPtr newLibrary, const juce::String& statusWhenEmpty)
{
    library = std::move (newLibrary);
    status = statusWhenEmpty;
    genre = -1;
    for (auto* child : std::initializer_list<juce::Component*> { &genres, &types, &sounds, &search, &useButton })
        child->setEnabled (library != nullptr);
    open ((SampleLibrary::Type) juce::jmax (0, type), currentPath);
}

void SampleBrowser::open (SampleLibrary::Type wanted, const juce::String& path)
{
    type = wanted;
    currentPath = path;
    search.setText ({}, false);
    if (library != nullptr)
        if (const auto* sound = library->findPath (path))
            genre = sound->genre;
    if (library != nullptr && genre >= 0 && library->genres[(size_t) genre].counts[(size_t) type] == 0)
        genre = -1;
    refreshGenres();
    refreshTypes();
    refreshSounds();
}

void SampleBrowser::setCurrent (const juce::String& path)    { currentPath = path; }

void SampleBrowser::refreshGenres()
{
    std::vector<Row> rows;
    int selected = -1;
    if (library != nullptr)
    {
        // Folders with no drums in them, like FX and Vocals, are left out
        rows.push_back ({ "All genres", juce::String (library->find (-1, -1, {}).size()), -1 });
        selected = 0;
        for (int i = 0; i < (int) library->genres.size(); ++i)
            if (const auto count = library->find (i, -1, {}).size(); count > 0)
            {
                if (i == genre)
                    selected = (int) rows.size();
                rows.push_back ({ library->genres[(size_t) i].name, juce::String (count), i });
            }
    }
    genres.setRows (std::move (rows), selected);
}

void SampleBrowser::refreshTypes()
{
    std::vector<Row> rows;
    int selected = -1;
    if (library != nullptr)
    {
        rows.push_back ({ "All drums", {}, -1 });
        selected = 0;
        for (int t = 0; t < SampleLibrary::numTypes; ++t)
        {
            if (! SampleLibrary::isDrum ((SampleLibrary::Type) t))
                continue;
            int count = 0;
            for (size_t g = 0; g < library->genres.size(); ++g)
                if (genre < 0 || (int) g == genre)
                    count += library->genres[g].counts[(size_t) t];
            if (count == 0)
                continue;
            if (t == type)
                selected = (int) rows.size();
            rows.push_back ({ SampleLibrary::typeNames[(size_t) t], juce::String (count), t });
        }
        if (selected == 0)
            type = -1;                                         // this genre has nothing of that type
    }
    types.setRows (std::move (rows), selected);
}

void SampleBrowser::refreshSounds()
{
    std::vector<Row> rows;
    int selected = -1;
    if (library != nullptr)
    {
        for (const auto index : library->find (genre, type, search.getText()))
        {
            const auto& sound = library->sounds[(size_t) index];
            if (sound.path == currentPath)
                selected = (int) rows.size();
            rows.push_back ({ sound.title, {}, index });
        }
        status = rows.empty() ? "Nothing matches." : juce::String();
    }
    sounds.setRows (std::move (rows), selected);
    repaint (words);
}

void SampleBrowser::showProblem (const juce::String& text)
{
    status = text;
    repaint (words);
}

void SampleBrowser::accept()
{
    if (library != nullptr && sounds.getValue() >= 0)
        onUse (library->sounds[(size_t) sounds.getValue()].path);
}

void SampleBrowser::paint (juce::Graphics& g)
{
    if (sampling)
        return;
    g.setColour (theme::ink);
    g.setFont (theme::typed (13.5f));
    g.drawFittedText (status, words, juce::Justification::centredLeft, 2, 0.9f);
}

void SampleBrowser::resized()
{
    auto area = getLocalBounds().reduced (12, 10);
    auto top = area.removeFromTop (30);
    soundsTab.setBounds (top.removeFromLeft (72));
    top.removeFromLeft (4);
    editTab.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (12);
    closeButton.setBounds (top.removeFromRight (30));
    top.removeFromRight (8);
    folderButton.setBounds (top.removeFromRight (getButtonWidth (folderButton.getButtonText())));
    top.removeFromRight (8);
    search.setBounds (top);
    area.removeFromTop (8);
    editor.setBounds (area);
    auto bottom = area.removeFromBottom (30);
    useButton.setBounds (bottom.removeFromRight (getButtonWidth (useButton.getButtonText()) + 16));
    words = bottom.withTrimmedRight (10);
    area.removeFromBottom (8);
    genres.setBounds (area.removeFromLeft (juce::jmin (190, area.getWidth() * 28 / 100)));
    area.removeFromLeft (8);
    types.setBounds (area.removeFromLeft (juce::jmin (170, area.getWidth() * 36 / 100)));
    area.removeFromLeft (8);
    sounds.setBounds (area);
}

} // namespace deadbeat
