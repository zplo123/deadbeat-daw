#include "PatternPicker.h"

namespace deadbeat
{

namespace { constexpr int cardHeight = 64, titleHeight = 28; }

class PatternPicker::Card final : public juce::Button
{
public:
    explicit Card (PatternPicker& p) : Button ({}), picker (p)
    {
        setWantsKeyboardFocus (false);
        onClick = [this] { picker.pick (isEmpty ? nullptr : &choice); };
    }

    void showEmpty()
    {
        isEmpty = true;
        setTitle ("Pick an empty clip");
        setTooltip ("Clicking a track starts a new, empty clip");
        setToggleState (picker.picked == std::nullopt, juce::dontSendNotification);
        repaint();
    }

    void show (const Choice& c)
    {
        const auto on = picker.picked && picker.picked->pattern.sounds (c.pattern);
        if (choice == c && on == getToggleState() && c.pattern.kind != Pattern::Kind::audio)
            return;
        choice = c;
        setTitle ("Pick " + c.name);
        setTooltip ("Click to pick this, then click a track to paste a copy there. Right-click to rename it");
        setToggleState (on, juce::dontSendNotification);
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu())
            return Button::mouseDown (e);
        if (! isEmpty)
            rename();
    }

    void rename()
    {
        askForText (*this, getLocalBounds().removeFromTop (24), choice.name, [this, was = choice.pattern] (const juce::String& name) { picker.onRename (was, name); });
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto on = getToggleState();
        const auto area = getLocalBounds().reduced (0, 2);
        const auto colours = isEmpty ? PatternColours { theme::ink, theme::bone, theme::edge } : getColours (choice.pattern);
        g.setColour (over && ! on ? colours.fill.brighter (0.08f) : colours.fill);
        g.fillRect (area);
        if (! isEmpty)
        {
            g.setColour (choice.colour);
            g.fillRect (area.withWidth (5));
        }
        g.setColour (on ? juce::Colours::white : colours.edge);
        g.drawRect (area, on ? 3 : 1);

        auto inside = area.reduced (10, 5);
        g.setColour (theme::bone);
        g.setFont (theme::heading (17.0f));
        g.drawFittedText (isEmpty ? "Empty clip" : choice.name, inside.removeFromTop (17), juce::Justification::centredLeft, 1, 0.7f);
        g.setFont (theme::typed (11.0f));
        g.setColour (juce::Colour (0xffcbb8b9));
        g.drawFittedText (isEmpty ? "Click a track to start one" : choice.where, inside.removeFromBottom (12), juce::Justification::centredLeft, 1, 0.7f);
        if (isEmpty)
            return;
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (inside);
        const auto steps = choice.pattern.kind == Pattern::Kind::audio ? choice.length : choice.pattern.getSteps();
        drawPattern (g, inside.toFloat().reduced (0.0f, 1.0f), choice.pattern, juce::jmax (1, steps), colours.ink, 0, picker.look);
    }

private:
    PatternPicker& picker;
    Choice choice;
    bool isEmpty = false;
};

PatternPicker::PatternPicker()
{
    setTitle ("Patterns");
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
    list.addAndMakeVisible (*cards.emplace_back (std::make_unique<Card> (*this)));
    cards[0]->showEmpty();
}

PatternPicker::~PatternPicker() = default;

void PatternPicker::setProject (const Project& p, const ClipLook& l)
{
    look = l;
    const auto& song = p.song;

    // Following the picked one through any changes to it
    if (picked)
        if (const auto* now = song.find (picked->pattern.id))
            picked->pattern = *now;

    auto clips = song.clips;
    std::stable_sort (clips.begin(), clips.end(), [] (const Clip& a, const Clip& b) { return a.start < b.start; });
    std::vector<Choice> found;
    std::vector<int> uses;
    for (const auto& track : song.tracks)
        for (const auto& clip : clips)
        {
            const auto* pattern = clip.track == track.id ? song.find (clip.pattern) : nullptr;
            if (pattern == nullptr || pattern->kind == Pattern::Kind::automation || (pattern->kind != Pattern::Kind::audio && pattern->isEmpty()))
                continue;

            const auto same = std::find_if (found.begin(), found.end(), [&] (const Choice& c) { return c.pattern.sounds (*pattern); });
            if (same != found.end())
            {
                ++uses[(size_t) (same - found.begin())];
                continue;
            }
            found.push_back ({ *pattern, clip.length, pattern->name.isNotEmpty() ? pattern->name : track.name,
                               "Bar " + juce::String (clip.start / stepsPerBar + 1), getTrackColour (tracks::getChannel (track)) });
            uses.push_back (1);
        }

    for (size_t i = 0; i < found.size(); ++i)
        if (uses[i] > 1)
            found[i].where << ", used " << uses[i] << " times";

    if (picked)
    {
        const auto still = std::find_if (found.begin(), found.end(), [this] (const Choice& c) { return c.pattern.sounds (picked->pattern); });
        if (still == found.end())
        {
            picked->where = "Not in the song now";
            found.push_back (*picked);
        }
    }

    // Two that would be called the same get numbers
    std::map<juce::String, int> named;
    for (auto& c : found)
        if (const auto count = ++named[c.name]; count > 1)
            c.name << " (" << count << ")";

    const auto more = found.size() != choices.size();
    choices = std::move (found);

    // Spare ones are hidden rather than deleted, as one may be in the middle of being renamed
    while (cards.size() < choices.size() + 1)
        list.addChildComponent (*cards.emplace_back (std::make_unique<Card> (*this)));
    cards[0]->showEmpty();
    for (size_t i = 1; i < cards.size(); ++i)
    {
        cards[i]->setVisible (i <= choices.size());
        if (i <= choices.size())
            cards[i]->show (choices[i - 1]);
    }
    if (more)
        resized();
}

void PatternPicker::clear()    { picked.reset(); }

void PatternPicker::pick (const Choice* choice)
{
    if (choice == nullptr || (picked && picked->pattern.sounds (choice->pattern)))     // again to let go of it
        picked.reset();
    else
        picked = *choice;
    onPick();
}

void PatternPicker::resized()
{
    viewport.setBounds (getLocalBounds().withTrimmedTop (titleHeight));
    const auto height = ((int) choices.size() + 1) * cardHeight;
    list.setSize (viewport.getWidth() - (height > viewport.getHeight() ? 10 : 0), height);
    for (int i = 0; i < (int) cards.size(); ++i)
        cards[(size_t) i]->setBounds (0, i * cardHeight, list.getWidth(), cardHeight);
}

void PatternPicker::paint (juce::Graphics& g)
{
    g.setColour (theme::bone);
    g.setFont (theme::heading (18.0f));
    g.drawText ("Patterns", getLocalBounds().removeFromTop (titleHeight - 4), juce::Justification::centredLeft);
}

} // namespace deadbeat
