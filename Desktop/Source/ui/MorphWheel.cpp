// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "MorphWheel.h"

#include "lyricore/morph/MorphEngine.h"

namespace lyricore::desktop {

MorphWheel::MorphWheel(LyricoreParameter& angle, LyricoreParameter& depth, LyricoreParameter& enable)
    : angle_(angle), depth_(depth), enable_(enable),
      angleAtt_(angle, [this](float) { repaint(); }), depthAtt_(depth, [this](float) { repaint(); }) {
    angleAtt_.sendInitialUpdate();
    depthAtt_.sendInitialUpdate();
    setTooltip("Drag to morph the whole sound. Direction picks the character, distance from the centre sets how far. "
               "Double-click to return to your own sound.");
    startTimerHz(20);   // follows automation and the enable switch
}

MorphWheel::~MorphWheel() { stopTimer(); }

juce::Rectangle<float> MorphWheel::wheelBounds() const {
    auto r = getLocalBounds().toFloat().reduced(46.f);
    const float s = std::min(r.getWidth(), r.getHeight());
    return r.withSizeKeepingCentre(s, s);
}

void MorphWheel::paint(juce::Graphics& g) {
    const auto wb = wheelBounds();
    const auto c = wb.getCentre();
    const float R = wb.getWidth() / 2.f;
    const bool on = enable_.getValue() > 0.5f;
    // rings
    for (int i = 4; i >= 1; --i) {
        g.setColour(theme::panel.brighter(0.03f * float(i)));
        const float r = R * float(i) / 4.f;
        g.fillEllipse(c.x - r, c.y - r, r * 2, r * 2);
    }
    g.setColour(theme::panelEdge);
    g.drawEllipse(wb, 1.5f);
    // spokes and destination names (0 deg at the top, clockwise)
    g.setFont(juce::FontOptions(12.5f));
    for (int i = 0; i < morph::kDestinations; ++i) {
        const float a = juce::degreesToRadians(float(i) * 30.f);
        const juce::Point<float> dir(std::sin(a), -std::cos(a));
        g.setColour(theme::panelEdge);
        g.drawLine(c.x, c.y, c.x + dir.x * R, c.y + dir.y * R, 1.f);
        const auto lp = c + dir * (R + 24.f);
        g.setColour(i == morph::kHardTune ? theme::accent2 : theme::muted);
        g.drawText(morph::destination(i).name, juce::Rectangle<float>(86.f, 18.f).withCentre(lp),
                   juce::Justification::centred);
    }
    // puck
    const float a = juce::degreesToRadians(params::fromNormalised(angle_.def(), angle_.getValue()));
    const float d = params::fromNormalised(depth_.def(), depth_.getValue()) / 100.f;
    const juce::Point<float> p(c.x + std::sin(a) * d * R, c.y - std::cos(a) * d * R);
    const auto col = on ? theme::accent : theme::muted;
    g.setColour(col.withAlpha(0.25f));
    g.drawLine(c.x, c.y, p.x, p.y, 3.f);
    g.setColour(col.withAlpha(0.3f));
    g.fillEllipse(p.x - 16.f, p.y - 16.f, 32.f, 32.f);
    g.setColour(col);
    g.fillEllipse(p.x - 9.f, p.y - 9.f, 18.f, 18.f);
    g.setColour(theme::text);
    g.fillEllipse(c.x - 3.f, c.y - 3.f, 6.f, 6.f);
    if (!on) {
        g.setColour(theme::muted);
        g.setFont(juce::FontOptions(13.f));
        g.drawText("Morph is off", wb.withTrimmedTop(wb.getHeight() * 0.62f).withHeight(20.f), juce::Justification::centred);
    }
}

void MorphWheel::dragTo(juce::Point<float> p) {
    const auto wb = wheelBounds();
    const auto v = p - wb.getCentre();
    float deg = juce::radiansToDegrees(std::atan2(v.x, -v.y));
    if (deg < 0.f) deg += 360.f;
    const float depth = juce::jlimit(0.f, 1.f, v.getDistanceFromOrigin() / (wb.getWidth() / 2.f)) * 100.f;
    angleAtt_.setValueAsPartOfGesture(deg >= 359.95f ? 0.f : deg);
    depthAtt_.setValueAsPartOfGesture(depth);
}

void MorphWheel::mouseDown(const juce::MouseEvent& e) {
    dragging_ = true;
    angleAtt_.beginGesture();
    depthAtt_.beginGesture();
    if (enable_.getValue() < 0.5f) {   // grabbing the wheel turns it on
        enable_.beginChangeGesture();
        enable_.setValueNotifyingHost(1.f);
        enable_.endChangeGesture();
    }
    dragTo(e.position);
}

void MorphWheel::mouseDrag(const juce::MouseEvent& e) { if (dragging_) dragTo(e.position); }

void MorphWheel::mouseUp(const juce::MouseEvent&) {
    if (!dragging_) return;
    dragging_ = false;
    angleAtt_.endGesture();
    depthAtt_.endGesture();
}

void MorphWheel::mouseDoubleClick(const juce::MouseEvent&) { depthAtt_.setValueAsCompleteGesture(0.f); }

} // namespace lyricore::desktop
