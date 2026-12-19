// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Sound Morph Wheel.
//
// Twelve character destinations sit around a wheel, 30 degrees apart. Each one is a short list of
// offsets in normalised (0..1) parameter space. The wheel position blends the two neighbouring
// destinations; depth (distance from the centre) and intensity scale the blend.
//
// The morph is a layer on top of the user's values: it rewrites the per-block effective values the
// modules read, never the user's parameters. Turning it off returns exactly to the user's sound, and
// automation and presets are untouched. Angle and depth glide (shortest way round the wheel), and
// every target parameter still passes through its own smoother, so the wheel never clicks.
#pragma once

#include "lyricore/engine/Module.h"

#include <array>
#include <atomic>

namespace lyricore::morph {

using engine::ParamCache;
using params::ParamId;

struct MorphOffset { ParamId param; float amount; };   // amount in normalised units, at full depth

struct MorphDestination {
    const char* name;
    std::array<MorphOffset, 8> offsets;
    int count;
};

inline constexpr int kDestinations = 12;
const MorphDestination& destination(int index) noexcept;   // 0 = Clean at 0 degrees, 30 degrees apart
inline constexpr int kHardTune = 11;

class MorphEngine {
public:
    static constexpr int kSlots = 8;

    void prepare(double sampleRate) noexcept { sr_ = sampleRate; reset(); }
    void reset() noexcept { angle_ = 0.f; depth_ = 0.f; initialised_ = false; }

    // Applies the morph to `c` for a block of n samples. Returns the Hard Tune weight (0..1).
    float apply(ParamCache& c, int n) noexcept;

    // Saved wheel positions (any thread). Recalled with the morph.slot parameter.
    void storeSlot(int slot, float angleDeg, float depth01) noexcept;
    bool loadSlot(int slot, float& angleDeg, float& depth01) const noexcept;

    float currentAngle() const noexcept { return outAngle_.load(std::memory_order_relaxed); }
    float currentDepth() const noexcept { return outDepth_.load(std::memory_order_relaxed); }

private:
    double sr_ = 44100.0;
    float angle_ = 0.f, depth_ = 0.f;
    bool initialised_ = false;
    std::atomic<float> slotAngle_[kSlots] = {}, slotDepth_[kSlots] = {};
    std::atomic<bool> slotSet_[kSlots] = {};
    std::atomic<float> outAngle_{0.f}, outDepth_{0.f};
};

} // namespace lyricore::morph
