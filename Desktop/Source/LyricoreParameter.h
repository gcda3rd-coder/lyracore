// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// One host parameter per Lyricore parameter. The value lives in the engine's lock-free ParameterState
// (the single source of truth); this class only translates between the host's 0..1 range, the
// parameter's units and display text.
#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "lyricore/params/ParameterState.h"

namespace lyricore::desktop {

class LyricoreParameter final : public juce::RangedAudioParameter {
public:
    LyricoreParameter(params::ParameterState& state, params::ParamId id);

    params::ParamId paramId() const noexcept { return id_; }
    const params::ParamDef& def() const noexcept { return params::kParams[id_]; }

    // While restoring a session, host writes go to the state "quietly" (no selector side effects).
    static void setRestoring(bool r) noexcept { restoring().store(r); }

    // Message thread: tell the host and the UI about a value the engine changed itself
    // (a vocal character writing its settings). Returns true if it had changed.
    bool syncFromState();

    float getValue() const override;
    void setValue(float newValue) override;
    float getDefaultValue() const override;
    juce::String getText(float normalisedValue, int maximumLength) const override;
    float getValueForText(const juce::String& text) const override;
    int getNumSteps() const override;
    bool isDiscrete() const override;
    bool isBoolean() const override;
    bool isAutomatable() const override;
    juce::String getLabel() const override;
    juce::StringArray getAllValueStrings() const override;
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range_; }

private:
    static std::atomic<bool>& restoring() noexcept { static std::atomic<bool> r { false }; return r; }

    params::ParameterState& state_;
    const params::ParamId id_;
    juce::NormalisableRange<float> range_;
    std::atomic<float> lastNotified_ { 0.f };   // the value the host last knew (host writes record it too)
};

} // namespace lyricore::desktop
