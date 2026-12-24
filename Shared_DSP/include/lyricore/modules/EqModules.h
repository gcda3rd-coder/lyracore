// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Subtractive EQ, dynamic EQ and dual-band de-esser.
#pragma once

#include "lyricore/dsp/Dynamics.h"
#include "lyricore/dsp/Smoothing.h"
#include "lyricore/dsp/Svf.h"
#include "lyricore/engine/Module.h"

namespace lyricore::modules {

using engine::Module;
using engine::ParamCache;
using engine::PrepareInfo;

// HPF + LPF (12-48 dB/oct) + six bands (bell / low shelf / high shelf / notch). Bands 5-6 are desktop only.
class SubtractiveEq final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;

private:
    struct Band {
        dsp::FilterType type = dsp::FilterType::Bell;
        dsp::SvfCoeffs coeffs;
        dsp::Svf state[2];
        bool active = false;
    };
    double sr_ = 44100.0;
    int hpOrder_ = 4, lpOrder_ = 2;
    dsp::ButterworthCascade hp_[2], lp_[2];
    dsp::LinearSmoother lpMix_;
    bool lpActive_ = false;
    static constexpr int kBands = 6;
    Band bands_[kBands];
};

// Two dynamic bells whose gain follows a band-pass sidechain at the same frequency.
class DynamicEq final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    float bandGainDb(int b) const noexcept { return bands_[b].gainDb; }

private:
    struct Band {
        float freq = 300.f, q = 1.f, thresh = -30.f, range = -6.f, gainDb = 0.f;
        dsp::SvfCoeffs detC, eqC;
        dsp::Svf det, eq[2];
        dsp::EnvelopeFollower env;
    };
    double sr_ = 44100.0;
    Band bands_[2];
};

// Two independent split-band de-essers (low "sh" band: bell; high "s" band: high shelf).
class DeEsser final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    float gainReductionDb() const noexcept override { return gr_; }
    float lowReductionDb() const noexcept { return low_.reduction; }    // for the UI
    float highReductionDb() const noexcept { return high_.reduction; }

private:
    struct Band {
        float freq = 5000.f, thresh = -30.f, range = 6.f, reduction = 0.f;
        dsp::SvfCoeffs detC, cutC;
        dsp::Svf det, listen[2], cut[2];
        dsp::EnvelopeFollower env;
    };
    double sr_ = 44100.0;
    int listen_ = 0;
    float gr_ = 0.f;
    Band low_, high_;
};

} // namespace lyricore::modules
