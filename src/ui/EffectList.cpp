#include "EffectList.h"

namespace deadbeat
{

struct EffectList::Row final : juce::Component
{
    Row (EffectList& o, int i) : owner (o), index (i)
    {
        addAndMakeVisible (power);
        power.setClickingTogglesState (false);
        power.setWantsKeyboardFocus (false);
        power.onClick = [this] { owner.onSwitch (get().id); };
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setRepaintsOnMouseActivity (true);
    }

    const EffectSettings& get() const    { return owner.effects[(size_t) index]; }

    void refresh()
    {
        setTitle (juce::String (EffectInfo::get (get().type).name) + " " + juce::String (index + 1));
        power.setTitle (getTitle() + " on");
        power.setToggleState (get().on, juce::dontSendNotification);
        const std::tuple now (get().type, get().on, get().id == owner.chosen, owner.allOn);
        if (std::exchange (drawn, now) != now)
            repaint();
    }

    void resized() override    { power.setBounds (getLocalBounds().removeFromLeft (36)); }

    void paint (juce::Graphics& g) override
    {
        const auto lit = get().id == owner.chosen, over = isMouseOver (true);
        const auto words = theme::drawKey (g, theme::Key::name, getLocalBounds().toFloat().reduced (0.5f, 1.0f), lit, over).withMultipliedAlpha (get().on && owner.allOn ? 1.0f : 0.5f);
        auto area = getLocalBounds().withTrimmedLeft (38).withTrimmedRight (8);
        g.setColour (words);
        if (over && owner.effects.size() > 1)                     // something to take hold of
        {
            const auto grip = area.removeFromRight (14).toFloat().withSizeKeepingCentre (12.0f, 9.0f);
            for (int i = 0; i < 3; ++i)
                g.fillRect (grip.getX(), grip.getY() + 3.7f * (float) i, grip.getWidth(), 1.5f);
        }
        g.setFont (theme::heading (17.0f));
        g.drawFittedText (EffectInfo::get (get().type).name, area, juce::Justification::centredLeft, 1, 0.75f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto id = owner.held = get().id;
        owner.onChoose (id);
        if (e.mods.isPopupMenu() && owner.onMenu != nullptr)
            owner.onMenu (id, *this);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! e.mouseWasDraggedSinceMouseDown())
            return;
        const auto to = juce::jlimit (0, (int) owner.effects.size() - 1, (int) std::floor ((float) (getY() + e.y - owner.rows[0]->getY()) / (float) juce::jmax (1, getHeight() + 4)));
        const auto from = (int) (std::find_if (owner.effects.begin(), owner.effects.end(), [&] (const EffectSettings& x) { return x.id == owner.held; }) - owner.effects.begin());
        if (to != from)
            owner.onMove (owner.held, to);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown() && owner.onOpen != nullptr)
            owner.onOpen (get().id);
    }

    EffectList& owner;
    const int index;
    std::tuple<EffectType, bool, bool, bool> drawn {};
    juce::ToggleButton power;
};

EffectList::EffectList (int most)
{
    setInterceptsMouseClicks (false, true);
    for (int i = 0; i < most; ++i)
        addChildComponent (rows.add (new Row (*this, i)));
}

EffectList::~EffectList() = default;

void EffectList::show (const std::vector<EffectSettings>& all, std::uint32_t id, bool on)
{
    effects = all;
    chosen = id;
    allOn = on;
    for (int i = 0; i < rows.size(); ++i)
    {
        rows[i]->setVisible (i < (int) effects.size());
        if (i < (int) effects.size())
            rows[i]->refresh();
    }
}

void EffectList::resized()
{
    auto area = getLocalBounds();
    const auto height = juce::jlimit (22, 36, area.getHeight() / juce::jmax (1, rows.size()) - 4);
    for (auto* row : rows)
        row->setBounds (area.removeFromTop (height + 4).withTrimmedBottom (4));
}

//==============================================================================
EffectPicker::EffectPicker (const std::vector<EffectGroup>& all) : groups (all)
{
    setTitle ("Effects to add");
    for (const auto& group : groups)
        for (const auto type : group.types)
            setUpButton (*this, *buttons.add (new juce::TextButton (EffectInfo::get (type).name)), {}, [this, type] { onPick (type); });
    setUpButton (*this, closeButton, {}, [this] { onClose(); });
    closeButton.setTitle ("Close effects to add");
    theme::setKind ({ &closeButton }, theme::Key::name);
}

void EffectPicker::setCanClose (bool can)    { closeButton.setVisible (can); }

void EffectPicker::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds().toFloat());
    g.setColour (theme::ink);
    g.setFont (theme::heading (20.0f));
    g.drawText ("Add an effect", getLocalBounds().reduced (16, 10).removeFromTop (28), juce::Justification::centredLeft);
    g.setColour (theme::mid);
    g.setFont (theme::heading (15.0f));
    for (const auto& [name, area] : names)
        g.drawText (name, area, juce::Justification::centredLeft);
}

// In columns, each group under whichever column is shortest so far, longest groups first
void EffectPicker::resized()
{
    auto area = getLocalBounds().reduced (16, 10);
    closeButton.setBounds (area.removeFromTop (28).removeFromRight (30));
    area.removeFromTop (4);
    names.clear();

    constexpr int gap = 8, heading = 22, least = 104;
    const auto numColumns = juce::jlimit (1, (int) groups.size(), (area.getWidth() + gap) / (least + gap));
    std::vector<size_t> order (groups.size()), firsts (groups.size());
    for (size_t i = 0, n = 0; i < groups.size(); n += groups[i++].types.size())
    {
        order[i] = i;
        firsts[i] = n;
    }
    std::stable_sort (order.begin(), order.end(), [this] (size_t a, size_t b) { return groups[a].types.size() > groups[b].types.size(); });
    std::vector<std::vector<size_t>> columns ((size_t) numColumns);
    std::vector<int> lengths ((size_t) numColumns), headings ((size_t) numColumns);
    for (const auto i : order)
    {
        const auto shortest = (size_t) (std::min_element (lengths.begin(), lengths.end()) - lengths.begin());
        columns[shortest].push_back (i);
        lengths[shortest] += (int) groups[i].types.size() + 1;
        ++headings[shortest];
    }
    auto height = 34;
    for (size_t c = 0; c < columns.size(); ++c)
        height = juce::jmin (height, (area.getHeight() - headings[c] * heading) / juce::jmax (1, lengths[c] - headings[c]));

    std::sort (columns.begin(), columns.end(), [] (const auto& a, const auto& b) { return a.front() < b.front(); });      // the usual order again
    const auto width = juce::jmin (170, (area.getWidth() + gap) / numColumns - gap);
    for (const auto& column : columns)
    {
        auto place = area.removeFromLeft (width);
        area.removeFromLeft (gap);
        for (const auto i : column)
        {
            names.emplace_back (groups[i].name, place.removeFromTop (heading).withTrimmedLeft (2));
            for (size_t n = 0; n < groups[i].types.size(); ++n)
                buttons[(int) (firsts[i] + n)]->setBounds (place.removeFromTop (height).withTrimmedBottom (4));
        }
    }
}

} // namespace deadbeat
