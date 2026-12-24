// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/modules/IntelligentModules.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Denormals.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace lyricore::modules {

using namespace params;
using dsp::FilterType;
using dsp::SvfCoeffs;

namespace {
inline float clampf(float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
constexpr double kPi = 3.14159265358979323846;
} // namespace

// ============================================================== InputLeveler
void InputLeveler::prepare(double sr) noexcept {
    sr_ = sr;
    winLen_ = int(sr * 0.1);   // 100 ms analysis windows
    reset();
}

void InputLeveler::reset() noexcept {
    winCount_ = 0;
    winSum_ = 0.0;
    noiseFloorDb_ = -60.f;
    estEnergy_ = 0.f;
    activeSeconds_ = 0.f;
    trim_ = 0.f;
    haveEstimate_ = false;
}

float InputLeveler::process(const float* L, const float* R, int n, bool enabled) noexcept {
    for (int i = 0; i < n; ++i) {
        winSum_ += 0.5 * (double(L[i]) * double(L[i]) + double(R[i]) * double(R[i]));
        if (++winCount_ < winLen_) continue;
        const float energy = float(winSum_ / double(winLen_));
        winSum_ = 0.0;
        winCount_ = 0;
        const float lvl = energy > 1e-12f ? 10.f * std::log10(energy) : -120.f;
        // Noise floor: follows drops at once, rises at 0.5 dB/s, so phrases never count as noise.
        noiseFloorDb_ = lvl < noiseFloorDb_ ? lvl : noiseFloorDb_ + 0.05f;
        const bool active = lvl > noiseFloorDb_ + 12.f && lvl > -75.f;
        if (!active) continue;
        activeSeconds_ += 0.1f;
        if (!haveEstimate_) { estEnergy_ = energy; haveEstimate_ = true; }
        // Learn fast during the first 5 s of singing, then follow only slow changes (about 30 s).
        const float a = activeSeconds_ < 5.f ? 0.15f : 0.003f;
        estEnergy_ += a * (energy - estEnergy_);
    }
    if (!enabled || !haveEstimate_) { trim_ = 0.f; return 0.f; }
    trim_ = clampf(kTargetDb - 10.f * std::log10(estEnergy_ + 1e-20f), -20.f, 40.f);
    return trim_;
}

// ============================================================== Cleanup
void Cleanup::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    const int scale = sr_ > 100000.0 ? 4 : (sr_ > 50000.0 ? 2 : 1);
    nMix_ = 1024 * scale;          // ~21 ms at 48 kHz: frequency resolution for noise reduction
    nTrk_ = 256 * scale;           // ~5 ms at 48 kHz: Tracking mode
    fftMix_.prepare(nMix_);
    fftTrk_.prepare(nTrk_);
    const size_t nm = size_t(nMix_), binsMax = size_t(nMix_ / 2 + 1);
    win_.assign(nm, 0.f);
    for (int ch = 0; ch < 2; ++ch) {
        inFifo_[ch].assign(nm, 0.f);
        outFifo_[ch].assign(nm, 0.f);
        outAcc_[ch].assign(2 * nm, 0.f);
        re_[ch].assign(nm, 0.f);
        im_[ch].assign(nm, 0.f);
    }
    ps_.assign(binsMax, 0.f);
    noise_.assign(binsMax, 0.f);
    minCur_.assign(binsMax, FLT_MAX);
    minRing_.assign(binsMax * 8, FLT_MAX);
    gNr_.assign(binsMax, 1.f);
    gDrv_.assign(binsMax, 1.f);
    gTmp_.assign(binsMax, 1.f);
    prevA2_.assign(binsMax, 0.f);
    hist_.assign(binsMax * 16, 0.f);
    nrOn_.prepare(sr_, 20.f);
    gateEnv_.setTimes(sr_, 1.f, 15.f);   // fast detector; the 50 ms hold prevents chatter
    gateOpenA_ = dsp::timeCoeff(sr_, 2.f);
    gateCloseA_ = dsp::timeCoeff(sr_, 80.f);
    gateHold_ = int(sr_ * 0.05);
    n_ = nMix_;
    hop_ = n_ / 4;
    fft_ = &fftMix_;
    spectral_ = false;
    reset();
}

void Cleanup::reset() noexcept {
    for (int ch = 0; ch < 2; ++ch) {
        std::fill(inFifo_[ch].begin(), inFifo_[ch].end(), 0.f);
        std::fill(outFifo_[ch].begin(), outFifo_[ch].end(), 0.f);
        std::fill(outAcc_[ch].begin(), outAcc_[ch].end(), 0.f);
        for (auto& s : humS_[ch]) s.reset();
    }
    std::fill(ps_.begin(), ps_.end(), 0.f);
    std::fill(noise_.begin(), noise_.end(), 0.f);
    std::fill(minCur_.begin(), minCur_.end(), FLT_MAX);
    std::fill(minRing_.begin(), minRing_.end(), FLT_MAX);
    std::fill(gNr_.begin(), gNr_.end(), 1.f);
    std::fill(gDrv_.begin(), gDrv_.end(), 1.f);
    std::fill(hist_.begin(), hist_.end(), 0.f);
    std::fill(prevA2_.begin(), prevA2_.end(), 0.f);
    rover_ = n_ - hop_;
    frameCount_ = ringPos_ = histPos_ = 0;
    ringFilled_ = false;
    gateEnv_.reset();
    gateGr_ = 0.f;
    gateHoldLeft_ = 0;
}

void Cleanup::selectConfig(const ParamCache& c) noexcept {
    const bool drvActive = c.on(DrvEnable) && !c.tracking;
    spectral_ = c.on(NrEnable) || drvActive;
    n_ = c.tracking ? nTrk_ : nMix_;
    hop_ = n_ / 4;
    fft_ = c.tracking ? &fftTrk_ : &fftMix_;
    bins_ = n_ / 2 + 1;
    for (int i = 0; i < n_; ++i) win_[size_t(i)] = float(std::sqrt(0.5 - 0.5 * std::cos(2.0 * kPi * i / n_)));   // sqrt-Hann
    // minimum-statistics noise tracking over ~1.5 s in 8 sub-windows
    ringV_ = std::max(1, int(std::lround(1.5 * sr_ / (double(hop_) * ringU_))));
    histFrames_ = std::clamp(int(std::lround(0.05 * sr_ / hop_)), 1, 15);   // de-reverb looks 50 ms back
    roomBins_ = int(1000.0 * n_ / sr_);
    wNr_ = wNrTarget_ = c.on(NrEnable) ? 1.f : 0.f;
    wDrv_ = wDrvTarget_ = drvActive ? 1.f : 0.f;
    reset();
}

void Cleanup::applyDiscrete(const ParamCache& c) noexcept {
    hum_ = c.idx(NrHum);
    if (hum_ > 0) {
        const float f0 = hum_ == 1 ? 50.f : 60.f;
        for (int k = 0; k < 6; ++k) humC_[k] = SvfCoeffs::make(FilterType::Notch, sr_, f0 * float(k + 1), 25.f);
    }
}

void Cleanup::update(const ParamCache& c) noexcept {
    const bool nrOn = c.on(NrEnable);
    nrOn_.setTarget(nrOn ? 1.f : 0.f);
    wNrTarget_ = nrOn ? 1.f : 0.f;
    wDrvTarget_ = (c.on(DrvEnable) && !c.tracking) ? 1.f : 0.f;

    beta_ = 0.5f + 1.5f * c.pct(NrSensitivity);   // noise-estimate scale: 0.5x .. 2x (1.25x at default)
    gMin_ = dsp::dbToGain(-24.f * c.pct(NrAmount));
    room_ = c.tracking ? 0.f : c.pct(NrRoom);
    artifact_ = c.pct(NrArtifact);
    humMix_ = c.pct(NrHumAmount);
    gateThresh_ = c[NrGateThresh];
    gateRange_ = c[NrGateRange];

    drvFloor_ = dsp::dbToGain(-18.f * c.pct(DrvAmount));
    drvSens_ = 0.5f + 1.5f * c.pct(DrvSensitivity);
    const float t60 = c[DrvRelease] * 0.001f;
    const float dSec = float(histFrames_ * hop_ / sr_);
    drvDecay_ = std::exp(-2.f * (3.f * 2.302585f / t60) * dSec);   // power decay over the look-back
}

void Cleanup::processFrame() noexcept {
    const int n = n_, bins = bins_;
    for (int ch = 0; ch < 2; ++ch) {
        for (int i = 0; i < n; ++i) { re_[ch][size_t(i)] = inFifo_[ch][size_t(i)] * win_[size_t(i)]; im_[ch][size_t(i)] = 0.f; }
        fft_->forward(re_[ch].data(), im_[ch].data());
    }
    wNr_ += 0.25f * (wNrTarget_ - wNr_);
    wDrv_ += 0.25f * (wDrvTarget_ - wDrv_);

    ++frameCount_;
    const bool rotate = frameCount_ % ringV_ == 0;
    float* hp = &hist_[size_t(histPos_) * size_t(bins)];   // oldest frame = the one from histFrames_ ago
    for (int k = 0; k < bins; ++k) {
        const size_t kk = size_t(k);
        const float p = 0.5f * (re_[0][kk] * re_[0][kk] + im_[0][kk] * im_[0][kk] + re_[1][kk] * re_[1][kk] + im_[1][kk] * im_[1][kk]);
        ps_[kk] = 0.7f * ps_[kk] + 0.3f * p;
        const float ps = ps_[kk] + 1e-20f;

        // noise floor: minimum statistics (minimum of the smoothed power over ~1.5 s, bias-corrected)
        minCur_[kk] = std::fmin(minCur_[kk], ps);
        if (rotate) {
            minRing_[size_t(ringPos_) * size_t(bins_) + kk] = minCur_[kk];
            minCur_[kk] = ps;
        }
        if (ringFilled_ || rotate) {
            float m = FLT_MAX;
            for (int u = 0; u < ringU_; ++u) m = std::fmin(m, minRing_[size_t(u) * size_t(bins_) + kk]);
            if (m < FLT_MAX) noise_[kk] = 2.5f * m;   // the minimum sits ~0.4x below the mean power
        }
        if (noise_[kk] > ps) noise_[kk] = ps;   // never above the current power

        // noise reduction gain: Wiener filter with decision-directed a-priori SNR (Ephraim & Malah, 1984).
        // Sensitivity scales the noise estimate; Room Noise adds more below 1 kHz.
        float nEff = noise_[kk] * beta_ + 1e-20f, floorG = gMin_;
        if (k < roomBins_ && room_ > 0.f) { nEff *= 1.f + 2.f * room_; floorG *= dsp::dbToGain(-12.f * room_); }
        const float gamma = p / nEff;                                          // a-posteriori SNR
        const float xi = 0.98f * prevA2_[kk] / nEff + 0.02f * std::fmax(gamma - 1.f, 0.f);   // a-priori SNR
        const float gw = std::fmax(floorG, xi / (1.f + xi));
        prevA2_[kk] = gw * gw * p;
        gTmp_[kk] = gw;

        // de-reverb gain: late reverberation predicted from the (smoothed) power 50 ms ago, decayed by the room's T60
        const float late = drvDecay_ * hp[k];
        const float gd = std::sqrt(std::fmax(drvFloor_ * drvFloor_, 1.f - drvSens_ * late / ps));
        gDrv_[kk] += (gd > gDrv_[kk] ? 0.8f : 0.4f) * (gd - gDrv_[kk]);
        hp[k] = ps_[kk];   // store the smoothed power: the late estimate and ps then lag equally
    }
    if (rotate) { ringPos_ = (ringPos_ + 1) % ringU_; if (ringPos_ == 0) ringFilled_ = true; }
    histPos_ = (histPos_ + 1) % histFrames_;

    // artifact control: smooth the noise gain across frequency and time (fewer "musical noise" chirps)
    const int w = 1 + int(2.f * artifact_ + 0.5f);
    const float closeA = 0.6f - 0.5f * artifact_;
    for (int k = 0; k < bins; ++k) {
        float s = 0.f;
        int cnt = 0;
        for (int j = k - w; j <= k + w; ++j) if (j >= 0 && j < bins) { s += gTmp_[size_t(j)]; ++cnt; }
        const float g = s / float(cnt);
        gNr_[size_t(k)] += (g > gNr_[size_t(k)] ? 0.7f : closeA) * (g - gNr_[size_t(k)]);
    }

    const float norm = 1.f / (2.f * float(n));   // sqrt-Hann in and out, 75% overlap: windows sum to 2
    for (int ch = 0; ch < 2; ++ch) {
        float* r = re_[ch].data();
        float* im = im_[ch].data();
        for (int k = 0; k < bins; ++k) {
            const float g = (1.f + wNr_ * (gNr_[size_t(k)] - 1.f)) * (1.f + wDrv_ * (gDrv_[size_t(k)] - 1.f));
            r[k] *= g; im[k] *= g;
            if (k > 0 && k < n / 2) { r[n - k] *= g; im[n - k] *= g; }
        }
        fft_->inverse(r, im);
        float* acc = outAcc_[ch].data();
        for (int i = 0; i < n; ++i) acc[i] += r[i] * win_[size_t(i)] * norm;
        for (int i = 0; i < hop_; ++i) outFifo_[ch][size_t(i)] = acc[i];
        std::copy(acc + hop_, acc + n + hop_, acc);   // outAcc_ is 2n long: tail beyond n stays zero
        for (int i = n; i < n + hop_; ++i) acc[i] = 0.f;
        std::copy(inFifo_[ch].begin() + hop_, inFifo_[ch].begin() + n, inFifo_[ch].begin());
    }
}

void Cleanup::process(float* L, float* R, int n) noexcept {
    float* io[2] = { L, R };
    // 1. hum notches (fundamental + 5 harmonics), crossfaded with the cleanup switch
    if (hum_ > 0 && humMix_ > 0.f) {
        float ramp[engine::kControlBlock];
        for (int i = 0; i < n; ++i) ramp[i] = nrOn_.next() * humMix_;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i) {
                float s = io[ch][i];
                for (int k = 0; k < 6; ++k) s = humS_[ch][k].process(s, humC_[k]);
                io[ch][i] += ramp[i] * (s - io[ch][i]);
            }
    } else {
        for (int i = 0; i < n; ++i) nrOn_.next();
    }

    // 2. spectral noise reduction + de-reverb (latency n_: the FIFO adds n_ - hop_, overlap-add one more hop)
    if (spectral_) {
        const int lat = n_ - hop_;
        for (int i = 0; i < n; ++i) {
            for (int ch = 0; ch < 2; ++ch) {
                inFifo_[ch][size_t(rover_)] = io[ch][i];
                io[ch][i] = outFifo_[ch][size_t(rover_ - lat)];
            }
            if (++rover_ >= n_) { rover_ = lat; processFrame(); }
        }
    }

    // 3. downward expander (gate): 2:1 below threshold, up to Gate Range of attenuation
    if (gateRange_ > 0.f && nrOn_.current() > 0.f) {
        float deepest = 0.f;
        for (int i = 0; i < n; ++i) {
            const float e = gateEnv_.process(std::fmax(std::fabs(L[i]), std::fabs(R[i])));
            const float lvl = dsp::fastDb(e);
            float target = 0.f;
            if (lvl < gateThresh_) {
                if (gateHoldLeft_ > 0) --gateHoldLeft_;
                else target = -std::fmin(gateRange_, (gateThresh_ - lvl) * 2.f);
            } else {
                gateHoldLeft_ = gateHold_;
            }
            gateGr_ += (target > gateGr_ ? gateOpenA_ : gateCloseA_) * (target - gateGr_);
            const float g = 1.f + nrOn_.current() * (dsp::dbToGain(gateGr_) - 1.f);
            L[i] *= g;
            R[i] *= g;
            deepest = std::fmin(deepest, gateGr_);
        }
        (void)deepest;
    }
}

// ============================================================== DeHarsher
void DeHarsher::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    reset();
}

void DeHarsher::reset() noexcept {
    for (int b = 0; b < kBands; ++b) { det_[b].reset(); eq_[b][0].reset(); eq_[b][1].reset(); env_[b].reset(); cut_[b] = 0.f; }
    deepest_ = 0.f;
}

void DeHarsher::update(const ParamCache& c) noexcept {
    const float focus = c[DhFocus];
    for (int b = 0; b < kBands; ++b) {
        freq_[b] = focus * std::pow(2.f, -1.f + 2.f * float(b) / float(kBands - 1));   // focus/2 .. focus*2
        detC_[b] = SvfCoeffs::make(FilterType::BandPass, sr_, freq_[b], 4.f);
    }
    // sensitivity: how far a band must rise above its neighbours (8 dB at 0%, 1 dB at 100%)
    thresh_ = 8.f - 7.f * c.pct(DhSensitivity);
    amount_ = c.pct(DhAmount) * c.amount;
    const float sp = c.pct(DhSpeed);
    for (auto& e : env_) e.setTimes(sr_, 20.f - 18.f * sp, 300.f - 270.f * sp);
}

void DeHarsher::process(float* L, float* R, int n) noexcept {
    float lvl[kBands];
    for (int b = 0; b < kBands; ++b) {
        float peak = 0.f;
        for (int i = 0; i < n; ++i) peak = std::fmax(peak, env_[b].process(det_[b].process(0.5f * (L[i] + R[i]), detC_[b])));
        lvl[b] = dsp::fastDb(peak);
    }
    deepest_ = 0.f;
    for (int b = 0; b < kBands; ++b) {
        // Reference: the bands about 1/3 octave either side. A resonance is narrower than that, so it
        // stands out; the vocal's overall tilt and broad formants do not.
        float ref = 0.f;
        int cnt = 0;
        for (int d : { -3, -2, 2, 3 }) if (b + d >= 0 && b + d < kBands) { ref += lvl[b + d]; ++cnt; }
        ref /= float(cnt);
        const float excess = lvl[b] - ref - thresh_;
        const float target = lvl[b] < -70.f ? 0.f : -std::fmin(9.f, std::fmax(0.f, excess) * amount_ * 1.5f);
        cut_[b] += 0.3f * (target - cut_[b]);
        deepest_ = std::fmin(deepest_, cut_[b]);
        if (cut_[b] > -0.01f) continue;   // a 0 dB bell is exact unity: skip it
        eqC_[b] = SvfCoeffs::make(FilterType::Bell, sr_, freq_[b], 4.f, cut_[b]);
        for (int i = 0; i < n; ++i) { L[i] = eq_[b][0].process(L[i], eqC_[b]); R[i] = eq_[b][1].process(R[i], eqC_[b]); }
    }
}

// ============================================================== VocalRider
void VocalRider::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    reset();
}

void VocalRider::reset() noexcept {
    ms_ = 0.f;
    g_ = 0.f;
    desired_ = 0.f;
    gainDb_.store(0.f, std::memory_order_relaxed);
}

void VocalRider::update(const ParamCache& c) noexcept {
    target_ = c[RiderTarget];
    range_ = c[RiderRange];
    manual_ = c[RiderManual];
    activity_ = target_ - 40.f + 30.f * c.pct(RiderSensitivity);   // below this the rider holds (breaths, bleed)
    const float sp = c.pct(RiderSpeed);
    msA_ = dsp::timeCoeff(sr_, 400.f - 350.f * sp);    // level window 400 ms .. 50 ms
    gainA_ = dsp::timeCoeff(sr_, 1000.f - 970.f * sp); // gain moves over 1 s .. 30 ms
    manualA_ = dsp::timeCoeff(sr_, 30.f);               // Manual mode follows the fader closely
}

void VocalRider::process(float* L, float* R, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        ms_ += msA_ * (0.5f * (L[i] * L[i] + R[i] * R[i]) - ms_);
        if (mode_ == 0) {
            const float lvl = ms_ > 1e-12f ? 10.f * std::log10(ms_) : -120.f;
            if (lvl > activity_) desired_ = clampf(target_ - lvl, -range_, range_);   // inactive: hold last gain
        } else if (mode_ == 2) {
            desired_ = manual_;
        }   // mode 1 = Hold: desired_ frozen
        g_ += (mode_ == 2 ? manualA_ : gainA_) * (desired_ - g_);
        const float gain = dsp::dbToGain(g_);
        L[i] *= gain;
        R[i] *= gain;
    }
    ms_ = dsp::flushDenormal(ms_);
    gainDb_.store(g_, std::memory_order_relaxed);
}

} // namespace lyricore::modules
