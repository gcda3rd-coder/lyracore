// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Controls bound to Lyricore parameters, and a panel per processing section built from the parameter
// definitions (so every parameter has a control and new ones appear automatically).
#pragma once

#include <cstddef>
#include <juce_audio_processors/juce_audio_processors.h>

#include "../LyricoreParameter.h"
#include "Theme.h"

#include <memory>
#include <vector>

namespace lyricore::desktop {

// A knob, menu or switch for one parameter, with its name above it and value text below.
class ParamControl final : public juce::Component {
public:
    explicit ParamControl(LyricoreParameter& p);
    void resized() override;
    static juce::Point<int> preferredSize(const LyricoreParameter& p);

private:
    LyricoreParameter& param_;
    juce::Label name_;
    std::unique_ptr<juce::Slider> slider_;
    std::unique_ptr<juce::ComboBox> combo_;
    std::unique_ptr<juce::ToggleButton> toggle_;
    std::unique_ptr<juce::SliderParameterAttachment> sliderAtt_;
    std::unique_ptr<juce::ComboBoxParameterAttachment> comboAtt_;
    std::unique_ptr<juce::ButtonParameterAttachment> toggleAtt_;
};

// One processing section (a parameter group): title bar with its on/off switch, then its controls.
class SectionPanel final : public juce::Component {
public:
    SectionPanel(const juce::String& title, std::vector<LyricoreParameter*> params, LyricoreParameter* enable);
    void paint(juce::Graphics&) override;
    void resized() override;
    int heightForWidth(int width) const;

private:
    juce::String title_;
    std::unique_ptr<juce::ToggleButton> power_;
    std::unique_ptr<juce::ButtonParameterAttachment> powerAtt_;
    std::vector<std::unique_ptr<ParamControl>> controls_;
    std::vector<juce::Point<int>> sizes_;
};

// A scrolling page of section panels.
class SectionsPage final : public juce::Component {
public:
    void addSection(std::unique_ptr<SectionPanel> s) { content_.addSection(std::move(s)); }
    SectionsPage() { addAndMakeVisible(viewport_); viewport_.setViewedComponent(&content_, false); viewport_.setScrollBarsShown(true, false); }
    void resized() override {
        viewport_.setBounds(getLocalBounds());
        content_.layout(getWidth() - viewport_.getScrollBarThickness() - 2);
    }

private:
    struct Content final : juce::Component {
        std::vector<std::unique_ptr<SectionPanel>> sections;
        void addSection(std::unique_ptr<SectionPanel> s) { addAndMakeVisible(*s); sections.push_back(std::move(s)); }
        void layout(int width) {
            // two columns when wide enough
            const int cols = width > 900 ? 2 : 1, gap = 10, colW = (width - gap * (cols + 1)) / cols;
            std::vector<int> y(size_t(cols), gap);
            for (auto& s : sections) {
                const size_t c = size_t(std::min_element(y.begin(), y.end()) - y.begin());
                const int h = s->heightForWidth(colW);
                s->setBounds(gap + int(c) * (colW + gap), y[c], colW, h);
                y[c] += h + gap;
            }
            setSize(width, *std::max_element(y.begin(), y.end()));
        }
    } content_;
    juce::Viewport viewport_;
};

} // namespace lyricore::desktop
