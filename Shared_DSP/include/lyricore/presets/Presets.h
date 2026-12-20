// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Factory presets. The source of truth is Factory_Presets/*.json; Tools/gen_presets.py compiles them
// into FactoryPresets.cpp so every edition (including the MPC, which has no preset files) loads them
// from code.
//
// Loading a preset:
//   * resets every parameter to its default, except the "session" settings listed in preservedOnLoad()
//     (key and scale, Tracking/Mix, input gain, Auto Input, cleanup and de-reverb settings, metering
//     and listen switches) - a preset that lists one of those sets it anyway;
//   * sets the preset's values quietly, so the vocal-character side effect does not overwrite them;
//   * fills in a chosen character's settings for any pitch control the preset does not list itself.
#pragma once

#include "lyricore/params/ParameterState.h"

namespace lyricore::presets {

struct IdValue {
    int id;          // parameter index (from its id string, resolved at compile time)
    float value;     // plain value in the parameter's units (choice index for choices)
};

struct RawPreset {
    const char* name;
    const char* category;
    const char* description;
    const IdValue* values;
    int count;
};

int count() noexcept;
const RawPreset& get(int index) noexcept;
int find(const char* name) noexcept;                 // -1 if not found
bool preservedOnLoad(params::ParamId p) noexcept;
void apply(params::ParameterState& state, int index) noexcept;
// True while the current settings equal what the preset loads (ignoring preserved settings): the UI
// shows the preset name, or the name with "(edited)".
bool matches(const params::ParameterState& state, int index) noexcept;

} // namespace lyricore::presets
