// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Module interface and the per-block parameter snapshot every module reads.
#pragma once

#include "lyricore/params/ParamDefs.h"

namespace lyricore::engine {

using params::ParamId;

// Effective (smoothed) parameter values for the current control block.
struct ParamCache {
    float v[params::kNumParams] = {};
    float amount = 1.f;      // global.amount as 0..1
    bool tracking = false;   // Tracking mode
    float pitchEngage = 0.f; // how much pitch correction applies: 1 with Pitch Corr on, else the Morph Wheel's Hard Tune weight
    double sampleRate = 44100.0;

    float operator[](ParamId p) const noexcept { return v[p]; }
    bool on(ParamId p) const noexcept { return v[p] >= 0.5f; }
    int idx(ParamId p) const noexcept { return static_cast<int>(v[p] + 0.5f); }
    float pct(ParamId p) const noexcept { return v[p] * 0.01f; }
};

struct PrepareInfo {
    double sampleRate = 44100.0;
    int maxBlock = 32;       // the engine always calls modules with <= kControlBlock samples
};

inline constexpr int kControlBlock = 32;

class Module {
public:
    virtual ~Module() = default;
    virtual void prepare(const PrepareInfo& info) = 0;          // may allocate
    virtual void reset() noexcept = 0;                          // clear state
    virtual void applyDiscrete(const ParamCache&) noexcept {}   // choices/switches; called while faded out
    virtual void update(const ParamCache& c) noexcept = 0;      // continuous params, once per control block
    virtual void process(float* L, float* R, int n) noexcept = 0;
    virtual int latency() const noexcept { return 0; }
    virtual float gainReductionDb() const noexcept { return 0.f; }   // deepest reduction in the last block
};

} // namespace lyricore::engine
