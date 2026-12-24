// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "Controls.h"

namespace lyricore::desktop {

using namespace params;

ParamControl::ParamControl(LyricoreParameter& p) : param_(p) {
    const ParamDef& d = p.def();
    name_.setText(d.name, juce::dontSendNotification);
    name_.setJustificationType(juce::Justification::centred);
    name_.setFont(juce::FontOptions(12.f));
    name_.setColour(juce::Label::textColourId, theme::muted);
    name_.setTooltip(d.help);
    addAndMakeVisible(name_);
    if (d.scale == Scale::Bool) {
        name_.setVisible(false);
        toggle_ = std::make_unique<juce::ToggleButton>(d.name);
        toggle_->setTooltip(d.help);
        addAndMakeVisible(*toggle_);
        toggleAtt_ = std::make_unique<juce::ButtonParameterAttachment>(p, *toggle_);
    } else if (d.scale == Scale::Choice) {
        combo_ = std::make_unique<juce::ComboBox>();
        combo_->addItemList(p.getAllValueStrings(), 1);
        combo_->setTooltip(d.help);
        addAndMakeVisible(*combo_);
        comboAtt_ = std::make_unique<juce::ComboBoxParameterAttachment>(p, *combo_);
    } else {
        slider_ = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
        slider_->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
        slider_->setTooltip(d.help);
        slider_->getProperties().set("bipolar", d.has(kBipolar));
        slider_->setDoubleClickReturnValue(true, double(d.defaultValue));
        addAndMakeVisible(*slider_);
        sliderAtt_ = std::make_unique<juce::SliderParameterAttachment>(p, *slider_);
        // the attachment sets the range; show our own value text (units, "1/8D", "Off"...)
        slider_->textFromValueFunction = [&p](double v) {
            char buf[32];
            formatValue(p.def(), float(v), buf, sizeof(buf));
            return juce::String(buf);
        };
        slider_->valueFromTextFunction = [&p](const juce::String& t) {
            float v = p.def().defaultValue;
            return parseValue(p.def(), t.toRawUTF8(), v) ? double(v) : double(p.def().defaultValue);
        };
        slider_->updateText();
    }
}

juce::Point<int> ParamControl::preferredSize(const LyricoreParameter& p) {
    const ParamDef& d = p.def();
    if (d.scale == Scale::Bool) return { 150, 26 };
    if (d.scale == Scale::Choice) return { 150, 46 };
    return { 78, 96 };
}

void ParamControl::resized() {
    auto r = getLocalBounds();
    if (toggle_) { toggle_->setBounds(r); return; }
    name_.setBounds(r.removeFromTop(16));
    if (combo_) combo_->setBounds(r.reduced(2, 3));
    if (slider_) slider_->setBounds(r);
}

SectionPanel::SectionPanel(const juce::String& title, std::vector<LyricoreParameter*> params, LyricoreParameter* enable)
    : title_(title) {
    if (enable) {
        power_ = std::make_unique<juce::ToggleButton>("");
        power_->setTooltip("Turn " + title + " on or off");
        addAndMakeVisible(*power_);
        powerAtt_ = std::make_unique<juce::ButtonParameterAttachment>(*enable, *power_);
    }
    // continuous knobs first, then menus, then switches (reads like a hardware panel)
    std::stable_sort(params.begin(), params.end(), [](LyricoreParameter* a, LyricoreParameter* b) {
        auto rank = [](const ParamDef& d) { return d.scale == Scale::Bool ? 2 : d.scale == Scale::Choice ? 1 : 0; };
        return rank(a->def()) < rank(b->def());
    });
    for (auto* p : params) {
        controls_.push_back(std::make_unique<ParamControl>(*p));
        sizes_.push_back(ParamControl::preferredSize(*p));
        addAndMakeVisible(*controls_.back());
    }
}

void SectionPanel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 8.f);
    g.setColour(theme::panelEdge);
    g.drawRoundedRectangle(r.reduced(0.5f), 8.f, 1.f);
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(14.f, juce::Font::bold));
    g.drawText(title_, getLocalBounds().removeFromTop(30).withTrimmedLeft(power_ ? 46 : 12), juce::Justification::centredLeft);
}

int SectionPanel::heightForWidth(int width) const {
    int x = 10, y = 34, rowH = 0;
    for (const auto& s : sizes_) {
        if (x + s.x > width - 10 && x > 10) { x = 10; y += rowH + 6; rowH = 0; }
        x += s.x + 6;
        rowH = std::max(rowH, s.y);
    }
    return y + rowH + 10;
}

void SectionPanel::resized() {
    if (power_) power_->setBounds(10, 7, 34, 18);
    const int width = getWidth();
    int x = 10, y = 34, rowH = 0;
    for (size_t i = 0; i < controls_.size(); ++i) {
        const auto s = sizes_[i];
        if (x + s.x > width - 10 && x > 10) { x = 10; y += rowH + 6; rowH = 0; }
        controls_[i]->setBounds(x, y, s.x, s.y);
        x += s.x + 6;
        rowH = std::max(rowH, s.y);
    }
}

} // namespace lyricore::desktop
