// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - decibel helpers.
#pragma once

#include <cmath>

namespace lyricore::dsp {

inline constexpr float kMinusInfDb = -120.f;

inline float dbToGain(float db) noexcept {
    return db <= kMinusInfDb ? 0.f : std::pow(10.f, db * 0.05f);
}

inline float gainToDb(float gain, float floorDb = kMinusInfDb) noexcept {
    return gain > 0.f ? std::fmax(20.f * std::log10(gain), floorDb) : floorDb;
}

} // namespace lyricore::dsp
