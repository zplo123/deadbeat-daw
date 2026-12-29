#include "ShapeKnobs.h"
#include "PatternArt.h"

namespace deadbeat
{

std::vector<ShapeKnobs::Knob> ShapeKnobs::shapes (std::initializer_list<int> params)
{
    std::vector<Knob> all;
    for (const auto p : params)
        all.push_back (shape (p));
    return all;
}

ShapeKnobs::ShapeKnobs (std::vector<Group> groups)
{
    for (const auto& group : groups)
    {
        auto& box = boxes.emplace_back();
        box.name = group.name;
        for (const auto& k : group.knobs)
        {
            auto slider = std::make_unique<ParamSlider> (k.param, k.param.initial);
            slider->isKnob = true;
            slider->onValueChange = [this, id = k.id, s = slider.get()] { onChange (id, (float) s->getValue()); };
            if (k.id == SoundShape::decay)
                slider->say = [p = k.param] (float v) { return v >= p.high ? juce::String ("Off") : p.format (v); };
            addAndMakeVisible (*slider);
            box.sliders.emplace_back (k.id, std::move (slider));
        }
    }
}

void ShapeKnobs::show (const SoundShape& shape)
{
    for (auto& box : boxes)
        for (auto& [id, slider] : box.sliders)
            if (id < own)
                slider->setValue (shape[id], juce::dontSendNotification);
}

void ShapeKnobs::set (int wanted, float value)
{
    for (auto& box : boxes)
        for (auto& [id, slider] : box.sliders)
            if (id == wanted)
                slider->setValue (value, juce::dontSendNotification);
}

std::vector<juce::Rectangle<int>> ShapeKnobs::arrange (int width, int knobWidth) const
{
    const auto rowHeight = getRowHeight (knobWidth);
    std::vector<juce::Rectangle<int>> all;
    int x = 0, y = 0;
    for (const auto& box : boxes)
    {
        const auto wide = (int) box.sliders.size() * knobWidth + 4;
        if (x > 0 && x + wide > width)
        {
            x = 0;
            y += rowHeight + gap;
        }
        all.push_back ({ x, y, wide, rowHeight });
        x += wide + gap;
    }

    // Each row is spread out to fill the width, though not so far that it falls apart
    for (size_t first = 0; first < all.size();)
    {
        auto last = first;
        while (last + 1 < all.size() && all[last + 1].getY() == all[first].getY())
            ++last;
        const auto used = all[last].getRight() - gap * (int) (last - first);
        const auto room = width - gap * (int) (last - first);
        const auto scale = juce::jlimit (1.0, 1.8, (double) room / juce::jmax (1, used));
        auto at = 0;
        for (auto i = first; i <= last; ++i)
        {
            all[i] = all[i].withX (at).withWidth ((int) (all[i].getWidth() * scale));
            at = all[i].getRight() + gap;
        }
        first = last + 1;
    }
    return all;
}

int ShapeKnobs::getHeightFor (int width) const    { return boxes.empty() ? 0 : arrange (width, least).back().getBottom(); }

void ShapeKnobs::resized()
{
    // As big as there's room for, with what's left over shared between the rows
    auto knobWidth = (int) least;
    while (knobWidth < most && arrange (getWidth(), knobWidth + 2).back().getBottom() <= getHeight())
        knobWidth += 2;
    auto places = arrange (getWidth(), knobWidth);
    if (places.empty())
        return;
    const auto rows = places.back().getY() / (getRowHeight (knobWidth) + gap) + 1;
    const auto extra = juce::jlimit (0, 26, (getHeight() - places.back().getBottom()) / rows);
    for (auto& place : places)
        place = place.withHeight (place.getHeight() + extra).translated (0, place.getY() / (getRowHeight (knobWidth) + gap) * extra);
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        auto& box = boxes[i];
        box.area = places[i];
        auto inside = box.area.reduced (2, 2).withTrimmedTop (14);
        for (auto left = (int) box.sliders.size(); auto& [id, slider] : box.sliders)
            slider->setBounds (inside.removeFromLeft (inside.getWidth() / left--).reduced (1, 0));
    }
}

void ShapeKnobs::paint (juce::Graphics& g)
{
    for (const auto& box : boxes)
    {
        theme::drawTray (g, box.area.toFloat(), false, 6.0f);
        g.setColour (theme::mid);
        g.setFont (theme::heading (14.0f));
        g.drawText (box.name, box.area.reduced (8, 1).withHeight (16), juce::Justification::centredLeft);
    }
}

//==============================================================================
ShapeSwitches::ShapeSwitches (std::vector<std::pair<int, juce::String>> all)
{
    for (const auto& [id, name] : all)
    {
        auto button = std::make_unique<juce::TextButton> (name);
        setUpButton (*this, *button, {}, [this, id = id, b = button.get()] { onChange (id, ! b->getToggleState()); });
        theme::setKind ({ button.get() }, theme::Key::toggle);
        buttons.emplace_back (id, std::move (button));
    }
}

void ShapeSwitches::set (int wanted, bool on)
{
    for (auto& [id, button] : buttons)
        if (id == wanted)
            button->setToggleState (on, juce::dontSendNotification);
}

int ShapeSwitches::getNeededWidth() const
{
    auto width = 0;
    for (const auto& [id, button] : buttons)
        width += getButtonWidth (button->getButtonText()) + 5;
    return width - 5;
}

void ShapeSwitches::resized()
{
    auto area = getLocalBounds();
    for (auto& [id, button] : buttons)
    {
        button->setBounds (area.removeFromLeft (getButtonWidth (button->getButtonText())));
        area.removeFromLeft (5);
    }
}

} // namespace deadbeat
