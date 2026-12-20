// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The Sound Morph Wheel: drag the puck. Direction = destination (Morph Angle), distance from the centre =
// Morph Depth. Double-click returns to the centre (your own sound).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "../LyricoreParameter.h"
#include "Theme.h"

namespace lyricore::desktop {

class MorphWheel final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    MorphWheel(LyricoreParameter& angle, LyricoreParameter& depth, LyricoreParameter& enable);
    ~MorphWheel() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

    // for tests: set the puck from a point in component coordinates
    void dragTo(juce::Point<float> p);

private:
    void timerCallback() override { repaint(); }
    juce::Rectangle<float> wheelBounds() const;

    LyricoreParameter &angle_, &depth_, &enable_;
    juce::ParameterAttachment angleAtt_, depthAtt_;
    bool dragging_ = false;
};

} // namespace lyricore::desktop
