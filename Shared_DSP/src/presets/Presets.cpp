// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/presets/Presets.h"

#include "lyricore/modules/PitchModule.h"

#include <array>
#include <cmath>
#include <cstring>

namespace lyricore::presets {

extern const RawPreset kFactory[];
extern const int kFactoryCount;

using namespace params;

int count() noexcept { return kFactoryCount; }

const RawPreset& get(int index) noexcept {
    if (index < 0) index = 0;
    if (index >= kFactoryCount) index = kFactoryCount - 1;
    return kFactory[index];
}

int find(const char* name) noexcept {
    for (int i = 0; i < kFactoryCount; ++i)
        if (std::strcmp(kFactory[i].name, name) == 0) return i;
    return -1;
}

bool preservedOnLoad(ParamId p) noexcept {
    switch (p) {
    case MeterView: case Mode: case InputGain: case AutoInput: case Bypass: case GainMatch: case Oversample:
    case PitchKey: case PitchScale: case PitchMidi: case PitchRangeLow: case PitchRangeHigh:
    case DssListen: case StMonoCheck: case MorphSlot:
        return true;
    default:
        break;
    }
    const char* id = kParams[p].id;
    return std::strncmp(id, "nr.", 3) == 0 || std::strncmp(id, "drv.", 4) == 0;   // recording cleanup
}

namespace {
// What the preset loads, as a full parameter array (preserved settings taken from `state`).
std::array<float, kNumParams> target(const ParameterState& state, int index) noexcept {
    const RawPreset& pr = get(index);
    std::array<float, kNumParams> v{};
    std::array<bool, kNumParams> listed{};
    for (int i = 0; i < kNumParams; ++i) {
        const auto id = static_cast<ParamId>(i);
        v[size_t(i)] = preservedOnLoad(id) ? state.get(id) : kParams[i].defaultValue;
    }
    for (int k = 0; k < pr.count; ++k) {
        v[size_t(pr.values[k].id)] = clampPlain(kParams[pr.values[k].id], pr.values[k].value);
        listed[size_t(pr.values[k].id)] = true;
    }
    // a chosen vocal character supplies the pitch settings the preset does not list itself
    const auto& ch = modules::characterProfile(int(v[PitchCharacter] + 0.5f));
    const std::pair<ParamId, float> fill[] = {
        { PitchSpeed, ch.speed }, { PitchHumanize, ch.humanize }, { PitchTransition, ch.transition },
        { PitchStrength, ch.strength }, { PitchMode, float(ch.mode) }, { PitchFormantKeep, ch.keepFormant ? 1.f : 0.f },
        { FmtEnable, ch.formantOn ? 1.f : 0.f }, { FmtShift, ch.formantShift } };
    for (const auto& [id, val] : fill)
        if (!listed[id]) v[id] = val;
    if (ch.sound >= 0 && !listed[PitchSound]) v[PitchSound] = float(ch.sound);
    if (ch.scale >= 0 && !listed[PitchScale]) v[PitchScale] = float(ch.scale);
    return v;
}
} // namespace

void apply(ParameterState& state, int index) noexcept {
    const auto v = target(state, index);
    for (int i = 0; i < kNumParams; ++i) state.setQuiet(static_cast<ParamId>(i), v[size_t(i)]);
}

bool matches(const ParameterState& state, int index) noexcept {
    const auto v = target(state, index);
    for (int i = 0; i < kNumParams; ++i) {
        const float a = state.get(static_cast<ParamId>(i)), b = clampPlain(kParams[i], v[size_t(i)]);
        if (std::fabs(a - b) > 1e-4f * std::max(1.f, std::fabs(b))) return false;
    }
    return true;
}

} // namespace lyricore::presets
