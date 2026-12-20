// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "lyricore/engine/Engine.h"
#include "Theme.h"

namespace lyricore::desktop {

// Input and output level, gain reduction per stage, Auto Input and Vocal Rider readouts, pitch readout.
class MeterPanel final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    explicit MeterPanel(engine::Engine& e);
    ~MeterPanel() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;   // click a level meter to clear its clip light

private:
    void timerCallback() override { repaint(); }
    void drawLevel(juce::Graphics&, juce::Rectangle<float> r, const dsp::MeterReading& m, const juce::String& label);
    void drawGr(juce::Graphics&, juce::Rectangle<float> r, float grDb, const juce::String& label);
    engine::Engine& engine_;
};

class PitchReadout final : public juce::Component, private juce::Timer {
public:
    explicit PitchReadout(engine::Engine& e) : engine_(e) { startTimerHz(20); }
    ~PitchReadout() override { stopTimer(); }
    void paint(juce::Graphics&) override;

private:
    void timerCallback() override { repaint(); }
    engine::Engine& engine_;
};

} // namespace lyricore::desktop
