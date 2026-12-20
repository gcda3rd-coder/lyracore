// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace lyricore::desktop::theme {

inline const juce::Colour background { 0xff121417 };
inline const juce::Colour panel      { 0xff1b1f24 };
inline const juce::Colour panelEdge  { 0xff2b3138 };
inline const juce::Colour text       { 0xffe7e9ec };
inline const juce::Colour muted      { 0xff8d96a0 };
inline const juce::Colour accent     { 0xff4ea1ff };
inline const juce::Colour accent2    { 0xffb07cff };
inline const juce::Colour good       { 0xff58c98a };
inline const juce::Colour warn       { 0xffffb84d };
inline const juce::Colour hot        { 0xffff5d5d };

class LookAndFeel final : public juce::LookAndFeel_V4 {
public:
    LookAndFeel() {
        setColour(juce::ResizableWindow::backgroundColourId, background);
        setColour(juce::Label::textColourId, text);
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::rotarySliderFillColourId, accent);
        setColour(juce::Slider::rotarySliderOutlineColourId, panelEdge);
        setColour(juce::ComboBox::backgroundColourId, panel.brighter(0.05f));
        setColour(juce::ComboBox::outlineColourId, panelEdge);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::ComboBox::arrowColourId, muted);
        setColour(juce::PopupMenu::backgroundColourId, panel);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.35f));
        setColour(juce::TextButton::buttonColourId, panel.brighter(0.08f));
        setColour(juce::TextButton::buttonOnColourId, accent.withAlpha(0.8f));
        setColour(juce::TextButton::textColourOffId, text);
        setColour(juce::ToggleButton::textColourId, text);
        setColour(juce::ToggleButton::tickColourId, accent);
        setColour(juce::TabbedButtonBar::tabTextColourId, muted);
        setColour(juce::TabbedButtonBar::frontTextColourId, text);
        setColour(juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
        setColour(juce::TooltipWindow::backgroundColourId, panel.brighter(0.15f));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                          juce::Slider& s) override {
        const auto bounds = juce::Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(4.f);
        const float r = std::min(bounds.getWidth(), bounds.getHeight()) / 2.f;
        const auto c = bounds.getCentre();
        const float line = std::max(2.5f, r * 0.14f);
        const bool bipolar = s.getProperties().getWithDefault("bipolar", false);
        juce::Path track;
        track.addCentredArc(c.x, c.y, r - line, r - line, 0.f, start, end, true);
        g.setColour(panelEdge);
        g.strokePath(track, juce::PathStrokeType(line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float a = start + pos * (end - start);
        const float from = bipolar ? (start + end) / 2.f : start;
        juce::Path fill;
        fill.addCentredArc(c.x, c.y, r - line, r - line, 0.f, std::min(from, a), std::max(from, a), true);
        g.setColour(s.isEnabled() ? accent : muted);
        g.strokePath(fill, juce::PathStrokeType(line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path dot;
        const float dr = line * 0.55f;
        const juce::Point<float> p(c.x + (r - line * 2.4f) * std::sin(a), c.y - (r - line * 2.4f) * std::cos(a));
        g.setColour(text);
        g.fillEllipse(p.x - dr, p.y - dr, dr * 2, dr * 2);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override {
        // a small pill switch with the label to its right
        auto r = b.getLocalBounds().toFloat();
        auto sw = r.removeFromLeft(30.f).withSizeKeepingCentre(28.f, 15.f);
        const bool on = b.getToggleState();
        g.setColour(on ? accent : panelEdge.brighter(over ? 0.2f : 0.f));
        g.fillRoundedRectangle(sw, 7.5f);
        g.setColour(text);
        const float k = sw.getHeight() - 4.f;
        g.fillEllipse(on ? sw.getRight() - k - 2.f : sw.getX() + 2.f, sw.getY() + 2.f, k, k);
        g.setColour(b.isEnabled() ? text : muted);
        g.setFont(juce::FontOptions(13.f));
        g.drawText(b.getButtonText(), r.withTrimmedLeft(4.f), juce::Justification::centredLeft, true);
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::FontOptions(13.f); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions(14.f); }
};

} // namespace lyricore::desktop::theme
