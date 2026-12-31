#include "SettingsPanel.h"

namespace deadbeat
{

namespace
{
    struct Named { const char* name; juce::uint32 colour; };
    const std::array<const char*, 3> rowNames { "Main", "Secondary", "Accent" };
    const std::array<std::array<Named, 8>, 3> choices { {
        { { { "black", 0xff000000 }, { "charcoal", 0xff1c1c1c }, { "navy", 0xff0b1430 }, { "maroon", 0xff2a0a0d }, { "forest", 0xff0a2114 }, { "plum", 0xff1d0d2e }, { "brown", 0xff24150a }, { "white", 0xffffffff } } },
        { { { "white", 0xffffffff }, { "silver", 0xffb8b8b8 }, { "cream", 0xffece6e2 }, { "yellow", 0xffffe14a }, { "green", 0xff4dff7c }, { "blue", 0xff5cc8ff }, { "purple", 0xffb99aff }, { "pink", 0xffff7ad1 } } },
        { { { "dark red", 0xff99141b }, { "red", 0xffff2a36 }, { "orange", 0xffff9130 }, { "yellow", 0xffffe14a }, { "green", 0xff4dff7c }, { "blue", 0xff5cc8ff }, { "purple", 0xffb99aff }, { "pink", 0xffff7ad1 } } } } };

    juce::Colour& getColour (theme::Look& look, int row)    { return row == 0 ? look.main : row == 1 ? look.secondary : look.accent; }

    // Each style has a black and a dark red of its own, which are the first ones to pick from
    juce::Colour getChoice (int style, int row, int index)
    {
        auto usual = theme::Look::usual (style);
        return index == 0 && row != 1 ? getColour (usual, row) : juce::Colour (choices[(size_t) row][(size_t) index].colour);
    }
}

class SettingsPanel::Swatch final : public juce::Button
{
public:
    Swatch (int r, int i) : Button (juce::String (rowNames[(size_t) r]) + " " + choices[(size_t) r][(size_t) i].name), row (r), index (i)
    {
        setTitle (getName());
        setWantsKeyboardFocus (false);
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto area = getLocalBounds().toFloat();
        theme::drawBlock (g, area, colour, over ? theme::accent : theme::line);
        if (getToggleState())
            theme::drawIcon (g, "close", area.withSizeKeepingCentre (13.0f, 13.0f), colour.contrasting (1.0f));
    }

    const int row, index;
    juce::Colour colour;
};

SettingsPanel::SettingsPanel()
{
    setTitle ("Settings");
    setUpButton (*this, closeButton, {}, [this] { onClose(); });
    closeButton.setTitle ("Close settings");
    theme::setKind ({ &closeButton }, theme::Key::name);
    setUpButton (*this, updateButton, {}, [this] { onUpdate(); });
    setUpdate ("Version " DEADBEAT_VERSION, "Check for updates");

    const auto addAll = [this] (auto& into, const auto& all, const juce::String& what, auto&& set)
    {
        for (size_t i = 0; i < all.size(); ++i)
        {
            auto& b = *into.emplace_back (std::make_unique<juce::TextButton> (all[i]));
            setUpButton (*this, b, {}, [this, set, i] { change ([set, i] (theme::Look& look) { set (look, (int) i); }); });
            b.setTitle (juce::String (all[i]) + " " + what);
            theme::setKind ({ &b }, theme::Key::toggle);
        }
    };
    addAll (styles, theme::Look::styles, "style", [this] (theme::Look& look, int i)
    {
        if (look.style == i)
            return;
        const auto font = look.font;                      // which goes with any of them
        look = getLast ? getLast (i) : theme::Look::usual (i);
        look.style = i;
        look.font = font;
    });
    addAll (fonts, theme::Look::fonts, "font", [] (theme::Look& look, int i) { look.font = i; });

    for (int row = 0; row < numRows; ++row)
    {
        for (int i = 0; i < numSwatches; ++i)
        {
            auto& s = *swatches.emplace_back (std::make_unique<Swatch> (row, i));
            s.onClick = [this, row, &s]
            {
                const auto colour = s.colour;
                change ([=] (theme::Look& look) { getColour (look, row) = colour; });
                if (picking == row)
                    any.setCurrentColour (colour, juce::dontSendNotification);
            };
            addAndMakeVisible (s);
        }
        auto& b = *more.emplace_back (std::make_unique<juce::TextButton> ("+"));
        setUpButton (*this, b, {}, [this, row] { pick (picking == row ? -1 : row); });
        b.setTitle ("Any " + juce::String (rowNames[(size_t) row]).toLowerCase() + " colour");
    }
    addChildComponent (any);
    any.setTitle ("Any colour");
    any.addChangeListener (this);
    refresh();
}

SettingsPanel::~SettingsPanel()    { any.removeChangeListener (this); }

void SettingsPanel::setUpdate (const juce::String& says, const juce::String& button, bool enabled)
{
    version = says;
    updateButton.setButtonText (button);
    updateButton.setEnabled (enabled);
    repaint();
}

void SettingsPanel::change (std::function<void (theme::Look&)> how)
{
    auto look = theme::getLook();
    how (look);
    if (look == theme::getLook())
        return;
    onChange (look);
    refresh();
}

void SettingsPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (picking >= 0)
        change ([this] (theme::Look& look) { getColour (look, picking) = any.getCurrentColour().withAlpha (1.0f); });
}

void SettingsPanel::pick (int row)
{
    picking = row;
    if (row >= 0)
    {
        auto look = theme::getLook();
        any.setCurrentColour (getColour (look, row), juce::dontSendNotification);
    }
    any.setVisible (row >= 0);
    for (auto& f : fonts)
        f->setVisible (row < 0);
    refresh();
    repaint();
}

void SettingsPanel::refresh()
{
    auto look = theme::getLook();
    for (size_t i = 0; i < styles.size(); ++i)
        styles[i]->setToggleState (look.style == (int) i, juce::dontSendNotification);
    for (size_t i = 0; i < fonts.size(); ++i)
        fonts[i]->setToggleState (look.font == (int) i, juce::dontSendNotification);
    for (int row = 0; row < numRows; ++row)
    {
        auto isOne = false;
        for (auto& s : swatches)
            if (s->row == row)
            {
                s->colour = getChoice (look.style, row, s->index);
                s->repaint();
                s->setToggleState (s->colour == getColour (look, row), juce::dontSendNotification);
                isOne = isOne || s->getToggleState();
            }
        more[(size_t) row]->setToggleState (picking == row || ! isOne, juce::dontSendNotification);
    }
}

void SettingsPanel::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds().toFloat(), theme::line);
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (1, 1, getWidth() - 2, 45);
        const auto inside = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (theme::getBar (true));
        g.fillRoundedRectangle (inside, theme::round (inside, 8.0f) - 1.0f);
    }
    g.setColour (theme::back);
    g.fillRect (1.0f, 46.0f, (float) getWidth() - 2.0f, 1.5f);
    g.setColour (theme::ink);
    g.setFont (theme::title (27.0f));
    g.drawText ("Settings", 16, 0, 260, 46, juce::Justification::centredLeft);
    g.setFont (theme::heading (18.0f));
    g.drawText ("Style", headings[0], juce::Justification::centredLeft);
    g.drawText ("Colors", headings[1], juce::Justification::centredLeft);
    g.drawText (picking >= 0 ? juce::String (rowNames[(size_t) picking]) : juce::String ("Font"), headings[2], juce::Justification::centredLeft);
    for (size_t i = 0; i < names.size(); ++i)
        g.drawText (rowNames[i], names[i], juce::Justification::centredLeft);
    g.setFont (theme::typed (15.0f));
    g.drawText (version, versionPlace, juce::Justification::centredLeft);
}

void SettingsPanel::resized()
{
    auto area = getLocalBounds();
    closeButton.setBounds (area.removeFromTop (46).removeFromRight (46).reduced (8));
    area.reduce (16, 12);

    versionPlace = area.removeFromBottom (34);
    updateButton.setBounds (versionPlace.removeFromRight (versionPlace.getWidth() / 2 - 4));
    area.removeFromBottom (16);

    const auto place = [&area] (auto& all)
    {
        for (size_t i = 0; i < all.size(); i += 2)
        {
            auto row = area.removeFromTop (34);
            all[i]->setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
            all[i + 1]->setBounds (row.withTrimmedLeft (8));
            area.removeFromTop (8);
        }
    };
    headings[0] = area.removeFromTop (28);
    place (styles);

    area.removeFromTop (8);
    headings[1] = area.removeFromTop (28);
    for (int r = 0; r < numRows; ++r)
    {
        auto row = area.removeFromTop (28);
        area.removeFromTop (8);
        names[(size_t) r] = row.removeFromLeft (row.getWidth() - 34 * (numSwatches + 1) + 6);
        for (int i = 0; i < numSwatches; ++i)
        {
            swatches[(size_t) (r * numSwatches + i)]->setBounds (row.removeFromLeft (28));
            row.removeFromLeft (6);
        }
        more[(size_t) r]->setBounds (row.removeFromLeft (28));
    }

    area.removeFromTop (8);
    headings[2] = area.removeFromTop (28);
    any.setBounds (area);
    place (fonts);
}

//==============================================================================
void takeNewLook (juce::Component& c, bool layOut)
{
    if (auto* text = dynamic_cast<juce::TextEditor*> (&c))
    {
        text->applyFontToAllText (theme::typed (15.0f));
        text->applyColourToAllText (theme::ink);
        text->setTextToShowWhenEmpty (text->getTextToShowWhenEmpty(), theme::mid);
    }
    if (layOut)
        c.resized();

    // Laying something out may replace what's in it, so each one is looked up again before it's touched
    std::vector<juce::Component::SafePointer<juce::Component>> children (c.getChildren().begin(), c.getChildren().end());
    for (const auto& child : children)
        if (child != nullptr)
            takeNewLook (*child, layOut);
}

} // namespace deadbeat
