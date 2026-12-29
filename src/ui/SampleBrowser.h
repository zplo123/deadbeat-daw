#pragma once

#include "SampleEditor.h"
#include "SampleLibrary.h"

namespace deadbeat
{

// Beside the beat, for one drum: every sound it could have, by genre and type, or the sampler for the one it has.
// Moving through the sounds plays them.
class SampleBrowser final : public juce::Component
{
public:
    SampleBrowser();

    std::function<void (const juce::String& path)> onAudition, onUse;
    std::function<void()> onChooseFolder, onClose;
    SampleEditor editor;

    void setLibrary (LibraryPtr, const juce::String& statusWhenEmpty);
    void open (SampleLibrary::Type, const juce::String& currentPath);      // at the drum's own sound, or just its type
    void setCurrent (const juce::String& path);                            // without moving the lists
    void showProblem (const juce::String&);

    void showSampler (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row { juce::String left, right; int value = -1; };

    class List final : public juce::ListBox, private juce::ListBoxModel
    {
    public:
        explicit List (const juce::String& name);
        std::function<void()> onSelect, onAccept;
        void setRows (std::vector<Row>, int selected);
        int getValue() const;                                              // -1 for the first row of genres and types

    private:
        int getNumRows() override;
        void paintListBoxItem (int, juce::Graphics&, int width, int height, bool selected) override;
        juce::String getNameForRow (int) override;
        juce::String getTooltipForRow (int) override;
        void selectedRowsChanged (int) override;
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override;
        void returnKeyPressed (int) override;

        std::vector<Row> rows;
        bool quiet = false;
    };

    void refreshGenres();
    void refreshTypes();
    void refreshSounds();
    void accept();

    LibraryPtr library;
    juce::String status, currentPath;
    int genre = -1, type = SampleLibrary::kicks;
    juce::Rectangle<int> words;
    List genres { "Genres" }, types { "Types" }, sounds { "Sounds" };
    juce::TextEditor search;
    bool sampling = false;
    juce::TextButton soundsTab { "Sounds" }, editTab { "Edit" }, folderButton { "Change folder" }, useButton { "Use this sound" }, closeButton { "Close" };
};

} // namespace deadbeat
