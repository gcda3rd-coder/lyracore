// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "lyricore/modules/EqModules.h"

#include <cmath>
#include <initializer_list>

namespace lyricore::modules {

using namespace params;
using dsp::FilterType;
using dsp::SvfCoeffs;

namespace {
constexpr FilterType kBandTypes[4] = { FilterType::Bell, FilterType::LowShelf, FilterType::HighShelf, FilterType::Notch };
inline float clampf(float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
} // namespace

// ============================================================== SubtractiveEq
void SubtractiveEq::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    lpMix_.prepare(sr_, 15.f);
    reset();
}

void SubtractiveEq::reset() noexcept {
    for (auto& f : hp_) f.reset();
    for (auto& f : lp_) f.reset();
    for (auto& b : bands_) { b.state[0].reset(); b.state[1].reset(); b.active = false; }
}

void SubtractiveEq::applyDiscrete(const ParamCache& c) noexcept {
    const int hp = (c.idx(EqHpfSlope) + 1) * 2, lp = (c.idx(EqLpfSlope) + 1) * 2;
    // A slope change re-uses cascade sections whose state is stale: clear just those filters.
    if (hp != hpOrder_) { hp_[0].reset(); hp_[1].reset(); }
    if (lp != lpOrder_) { lp_[0].reset(); lp_[1].reset(); }
    hpOrder_ = hp;
    lpOrder_ = lp;
    const ParamId types[kBands] = { EqB1Type, EqB2Type, EqB3Type, EqB4Type, EqB5Type, EqB6Type };
    for (int b = 0; b < kBands; ++b) bands_[b].type = kBandTypes[c.idx(types[b]) & 3];
}

void SubtractiveEq::update(const ParamCache& c) noexcept {
    for (int ch = 0; ch < 2; ++ch) {
        hp_[ch].setup(true, hpOrder_, sr_, c[EqHpfFreq]);
        lp_[ch].setup(false, lpOrder_, sr_, c[EqLpfFreq]);
    }
    lpMix_.setTarget(c[EqLpfFreq] < 19900.f ? 1.f : 0.f);

    const ParamId f[kBands] = { EqB1Freq, EqB2Freq, EqB3Freq, EqB4Freq, EqB5Freq, EqB6Freq };
    const ParamId g[kBands] = { EqB1Gain, EqB2Gain, EqB3Gain, EqB4Gain, EqB5Gain, EqB6Gain };
    const ParamId q[kBands] = { EqB1Q, EqB2Q, EqB3Q, EqB4Q, EqB5Q, EqB6Q };
    for (int b = 0; b < kBands; ++b) {
        Band& band = bands_[b];
        const float gain = c[g[b]] * c.amount;
        // A bell or shelf at 0 dB is exactly unity: skip it (saves CPU, matters on the MPC).
        const bool needed = band.type == FilterType::Notch || std::fabs(gain) > 0.005f;
        if (needed && !band.active) { band.state[0].reset(); band.state[1].reset(); }
        band.active = needed;
        if (needed) band.coeffs = SvfCoeffs::make(band.type, sr_, c[f[b]], c[q[b]], gain);
    }
}

void SubtractiveEq::process(float* L, float* R, int n) noexcept {
    float mix[engine::kControlBlock];
    for (int i = 0; i < n; ++i) mix[i] = lpMix_.next();
    const bool lpAny = mix[0] > 0.f || mix[n - 1] > 0.f;
    if (lpAny && !lpActive_) { lp_[0].reset(); lp_[1].reset(); }   // no stale state when the LPF comes back
    lpActive_ = lpAny;
    float* io[2] = { L, R };
    for (int ch = 0; ch < 2; ++ch) {
        float* x = io[ch];
        for (int i = 0; i < n; ++i) {
            float s = hp_[ch].process(x[i]);
            if (lpAny) { const float l = lp_[ch].process(s); s += mix[i] * (l - s); }
            for (auto& b : bands_)
                if (b.active) s = b.state[ch].process(s, b.coeffs);
            x[i] = s;
        }
    }
}

// ============================================================== DynamicEq
void DynamicEq::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    reset();
}

void DynamicEq::reset() noexcept {
    for (auto& b : bands_) { b.det.reset(); b.eq[0].reset(); b.eq[1].reset(); b.env.reset(); b.gainDb = 0.f; }
}

void DynamicEq::update(const ParamCache& c) noexcept {
    const ParamId f[2] = { DeqB1Freq, DeqB2Freq }, q[2] = { DeqB1Q, DeqB2Q };
    const ParamId t[2] = { DeqB1Thresh, DeqB2Thresh }, r[2] = { DeqB1Range, DeqB2Range };
    for (int b = 0; b < 2; ++b) {
        Band& band = bands_[b];
        band.freq = c[f[b]];
        band.q = c[q[b]];
        band.thresh = c[t[b]];
        band.range = c[r[b]] * c.amount;
        band.detC = SvfCoeffs::make(FilterType::BandPass, sr_, band.freq, band.q);
        band.env.setTimes(sr_, c[DeqAttack], c[DeqRelease]);
    }
}

void DynamicEq::process(float* L, float* R, int n) noexcept {
    constexpr float kSpanDb = 10.f;   // overshoot over which the full range is reached
    for (auto& b : bands_) {
        // 1. Detector on the mono sum for this block.
        float peak = 0.f;
        for (int i = 0; i < n; ++i) {
            const float bp = b.det.process(0.5f * (L[i] + R[i]), b.detC);
            peak = std::fmax(peak, b.env.process(bp));
        }
        const float over = dsp::fastDb(peak) - b.thresh;
        b.gainDb = b.range * clampf(over / kSpanDb, 0.f, 1.f);
        // 2. Apply the bell (SVF tolerates per-block coefficient changes without zipper noise).
        b.eqC = SvfCoeffs::make(FilterType::Bell, sr_, b.freq, b.q, b.gainDb);
        for (int i = 0; i < n; ++i) {
            L[i] = b.eq[0].process(L[i], b.eqC);
            R[i] = b.eq[1].process(R[i], b.eqC);
        }
    }
}

// ============================================================== DeEsser
void DeEsser::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    reset();
}

void DeEsser::reset() noexcept {
    for (Band* b : { &low_, &high_ }) {
        b->det.reset(); b->env.reset(); b->reduction = 0.f;
        for (int ch = 0; ch < 2; ++ch) { b->listen[ch].reset(); b->cut[ch].reset(); }
    }
    gr_ = 0.f;
}

void DeEsser::applyDiscrete(const ParamCache& c) noexcept { listen_ = c.idx(DssListen); }

void DeEsser::update(const ParamCache& c) noexcept {
    low_.freq = c[DssLowFreq];   low_.thresh = c[DssLowThresh];   low_.range = c[DssLowRange] * c.amount;
    high_.freq = c[DssHighFreq]; high_.thresh = c[DssHighThresh]; high_.range = c[DssHighRange] * c.amount;
    low_.detC  = SvfCoeffs::make(FilterType::BandPass, sr_, low_.freq, 1.5f);
    high_.detC = SvfCoeffs::make(FilterType::BandPass, sr_, high_.freq, 1.0f);
    for (Band* b : { &low_, &high_ }) b->env.setTimes(sr_, c[DssAttack], c[DssRelease]);
}

void DeEsser::process(float* L, float* R, int n) noexcept {
    constexpr float kSlope = 0.75f;   // 4:1 above threshold
    gr_ = 0.f;
    for (Band* b : { &low_, &high_ }) {
        float peak = 0.f;
        for (int i = 0; i < n; ++i) peak = std::fmax(peak, b->env.process(b->det.process(0.5f * (L[i] + R[i]), b->detC)));
        const float over = dsp::fastDb(peak) - b->thresh;
        b->reduction = -clampf(over * kSlope, 0.f, b->range);
        gr_ = std::fmin(gr_, b->reduction);
    }

    if (listen_ != 0) {
        // Listen: solo the band the selected detector hears, so the frequency can be found by ear.
        Band& b = listen_ == 1 ? low_ : high_;
        for (int i = 0; i < n; ++i) {
            L[i] = b.listen[0].process(L[i], b.detC);
            R[i] = b.listen[1].process(R[i], b.detC);
        }
        return;
    }

    low_.cutC  = SvfCoeffs::make(FilterType::Bell, sr_, low_.freq, 1.5f, low_.reduction);
    high_.cutC = SvfCoeffs::make(FilterType::HighShelf, sr_, high_.freq * 0.85f, 0.7f, high_.reduction);
    for (int i = 0; i < n; ++i) {
        L[i] = high_.cut[0].process(low_.cut[0].process(L[i], low_.cutC), high_.cutC);
        R[i] = high_.cut[1].process(low_.cut[1].process(R[i], low_.cutC), high_.cutC);
    }
}

} // namespace lyricore::modules
