// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "LyricoreParameter.h"

namespace lyricore::desktop {

using namespace params;

namespace {
juce::String unitLabel(Unit u) {
    switch (u) {
    case Unit::Decibel: return "dB";
    case Unit::Hertz: return "Hz";
    case Unit::Milliseconds: return "ms";
    case Unit::Seconds: return "s";
    case Unit::Percent: return "%";
    case Unit::Semitones: return "st";
    case Unit::Cents: return "ct";
    case Unit::Degrees: return "deg";
    case Unit::None: case Unit::Ratio: return {};
    }
    return {};
}

juce::String groupPrefix(const ParamDef& d) {
    // host automation lists show "EQ: B1 Freq" etc.
    return juce::String(groupName(d.group)) + ": ";
}
} // namespace

LyricoreParameter::LyricoreParameter(ParameterState& state, ParamId id)
    : RangedAudioParameter(juce::ParameterID { kParams[id].id, 1 }, groupPrefix(kParams[id]) + kParams[id].name,
                           juce::AudioProcessorParameterWithIDAttributes().withLabel(unitLabel(kParams[id].unit))),
      state_(state), id_(id) {
    const ParamDef& d = kParams[id];
    range_ = juce::NormalisableRange<float>(
        d.minValue, d.maxValue,
        [id](float, float, float n) { return fromNormalised(kParams[id], n); },
        [id](float, float, float v) { return toNormalised(kParams[id], v); },
        [id](float, float, float v) { return clampPlain(kParams[id], v); });
    if (d.isDiscrete()) range_.interval = 1.f;
    lastNotified_.store(getValue());
}

float LyricoreParameter::getValue() const { return toNormalised(def(), state_.get(id_)); }

void LyricoreParameter::setValue(float n) {
    const float plain = fromNormalised(def(), juce::jlimit(0.f, 1.f, n));
    if (restoring().load()) state_.setQuiet(id_, plain);
    else state_.set(id_, plain);
    // the host made this change and holds exactly n (unsnapped for steps): remember it, so any later difference
    // (a restore, a preset, snapping a step parameter) is reported back to the host
    lastNotified_.store(n, std::memory_order_relaxed);
}

bool LyricoreParameter::syncFromState() {
    const float now = getValue();
    if (std::abs(now - lastNotified_.load(std::memory_order_relaxed)) < 1e-6f) return false;
    lastNotified_.store(now, std::memory_order_relaxed);
    sendValueChangedMessageToListeners(now);
    return true;
}

float LyricoreParameter::getDefaultValue() const { return toNormalised(def(), def().defaultValue); }

juce::String LyricoreParameter::getText(float n, int maximumLength) const {
    char buf[32];
    formatValue(def(), fromNormalised(def(), n), buf, sizeof(buf));
    juce::String s(buf);
    return maximumLength > 0 ? s.substring(0, maximumLength) : s;
}

float LyricoreParameter::getValueForText(const juce::String& text) const {
    float plain = 0.f;
    if (!parseValue(def(), text.toRawUTF8(), plain)) return getValue();
    return toNormalised(def(), plain);
}

int LyricoreParameter::getNumSteps() const {
    const ParamDef& d = def();
    if (d.scale == Scale::Bool) return 2;
    if (d.scale == Scale::Choice) return d.numChoices;
    if (d.scale == Scale::Integer) return int(d.maxValue - d.minValue) + 1;
    return AudioProcessorParameter::getDefaultNumParameterSteps();
}

bool LyricoreParameter::isDiscrete() const { return def().isDiscrete(); }
bool LyricoreParameter::isBoolean() const { return def().scale == Scale::Bool; }
bool LyricoreParameter::isAutomatable() const { return def().has(kAutomatable); }
juce::String LyricoreParameter::getLabel() const { return unitLabel(def().unit); }

juce::StringArray LyricoreParameter::getAllValueStrings() const {
    const ParamDef& d = def();
    if (d.scale == Scale::Choice) {
        juce::StringArray a;
        for (int i = 0; i < d.numChoices; ++i) a.add(d.choices[i]);
        return a;
    }
    return RangedAudioParameter::getAllValueStrings();
}

} // namespace lyricore::desktop
