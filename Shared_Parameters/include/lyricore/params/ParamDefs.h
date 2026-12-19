// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - parameter table, generated at compile time from Params.def.
#pragma once

#include "ParamTypes.h"
#include "ParamChoices.h"

#include <cstddef>
#include <cstring>

namespace lyricore::params {

namespace pf {
inline constexpr uint32_t A = kAutomatable;
inline constexpr uint32_t D = kDesktopOnly;
inline constexpr uint32_t X = kMixOnly;
inline constexpr uint32_t M = kMorphable;
inline constexpr uint32_t B = kBipolar;
} // namespace pf

// ---- ParamId enum: one entry per parameter, in host order.
enum ParamId : int {
#define LYR_FLOAT(E, ...)  E,
#define LYR_CHOICE(E, ...) E,
#define LYR_BOOL(E, ...)   E,
#include "Params.def"
#undef LYR_FLOAT
#undef LYR_CHOICE
#undef LYR_BOOL
    kNumParams
};

namespace detail {
template <std::size_t N>
constexpr uint8_t countOf(const char* const (&)[N]) { return static_cast<uint8_t>(N); }
} // namespace detail

// ---- The table.
inline constexpr ParamDef kParams[kNumParams] = {
#define LYR_FLOAT(E, id, name, grp, scale, mn, mx, def, skew, unit, smooth, flags, help) \
    ParamDef{ id, name, Group::grp, Scale::scale, mn, mx, def, skew, Unit::unit, nullptr, 0, smooth, flags, help },
#define LYR_CHOICE(E, id, name, grp, arr, def, flags, help) \
    ParamDef{ id, name, Group::grp, Scale::Choice, 0.f, float(detail::countOf(choices::arr) - 1), float(def), 0.f, \
              Unit::None, choices::arr, detail::countOf(choices::arr), 0.f, flags, help },
#define LYR_BOOL(E, id, name, grp, def, flags, help) \
    ParamDef{ id, name, Group::grp, Scale::Bool, 0.f, 1.f, (def) ? 1.f : 0.f, 0.f, Unit::None, nullptr, 0, 0.f, flags, help },
#include "Params.def"
#undef LYR_FLOAT
#undef LYR_CHOICE
#undef LYR_BOOL
};

constexpr const ParamDef& def(ParamId p) noexcept { return kParams[p]; }

namespace detail {
constexpr bool streq(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
} // namespace detail

// Look up a parameter by its stable id string. Returns -1 if not found.
constexpr int indexOf(const char* id) noexcept {
    for (int i = 0; i < kNumParams; ++i)
        if (detail::streq(kParams[i].id, id)) return i;
    return -1;
}

// ---- Value conversion (plain <-> normalised 0..1). Implemented in ParamMath.cpp.
float toNormalised(const ParamDef& d, float plain) noexcept;
float fromNormalised(const ParamDef& d, float normalised) noexcept;
float clampPlain(const ParamDef& d, float plain) noexcept;   // clamps and snaps discrete values

// Writes display text (<= 8 visible chars for MPC) into buf. Always NUL-terminates.
void formatValue(const ParamDef& d, float plain, char* buf, std::size_t bufSize) noexcept;

// Parses user-typed text ("4.5k", "-3 dB", "Plate") into a plain value. Returns false if unparseable.
bool parseValue(const ParamDef& d, const char* text, float& outPlain) noexcept;

} // namespace lyricore::params
