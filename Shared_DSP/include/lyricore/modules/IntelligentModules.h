// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Adaptive ("intelligent") processing: every module here analyses the signal and reacts to it.
// None of them use machine learning, and they are never described as AI.
//
//   InputLeveler  measures the active vocal and sets input gain toward -18 dBFS RMS (Auto Input)
//   Cleanup       hum notches + STFT noise / room-noise reduction + STFT de-reverb + gate
//   DeHarsher     finds resonances that stand out of the spectral tilt and dips them dynamically
//   VocalRider    rides the phrase level toward a target within a set range
#pragma once

#include "lyricore/dsp/Dynamics.h"
#include "lyricore/dsp/Fft.h"
#include "lyricore/dsp/Smoothing.h"
#include "lyricore/dsp/Svf.h"
#include "lyricore/engine/Module.h"

#include <atomic>
#include <vector>

namespace lyricore::modules {

using engine::Module;
using engine::ParamCache;
using engine::PrepareInfo;

class InputLeveler {
public:
    static constexpr float kTargetDb = -18.f;
    void prepare(double sr) noexcept;
    void reset() noexcept;
    // Analyses the raw (pre-gain) input; returns the trim in dB to apply (0 when disabled).
    float process(const float* L, const float* R, int n, bool enabled) noexcept;
    float trimDb() const noexcept { return trim_; }

private:
    double sr_ = 44100.0;
    int winLen_ = 4410, winCount_ = 0;
    double winSum_ = 0.0;
    float noiseFloorDb_ = -60.f, estEnergy_ = 0.f, activeSeconds_ = 0.f, trim_ = 0.f;
    bool haveEstimate_ = false;
};

class Cleanup final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    int latency() const noexcept override { return spectral_ ? n_ : 0; }
    // Spectral processing (and its latency) is switched only while the engine has the output muted.
    void selectConfig(const ParamCache& c) noexcept;
    int maxLatency() const noexcept { return nMix_; }
    float gateGainDb() const noexcept { return gateGr_; }

private:
    void processFrame() noexcept;

    double sr_ = 44100.0;
    // STFT
    int nMix_ = 1024, nTrk_ = 256, n_ = 1024, hop_ = 256, bins_ = 513, rover_ = 0;
    bool spectral_ = false;
    dsp::Fft fftMix_, fftTrk_;
    const dsp::Fft* fft_ = nullptr;
    std::vector<float> win_, inFifo_[2], outFifo_[2], outAcc_[2], re_[2], im_[2];
    std::vector<float> ps_, noise_, minCur_, minRing_, gNr_, gDrv_, gTmp_, hist_, prevA2_;
    int ringU_ = 8, ringV_ = 10, frameCount_ = 0, ringPos_ = 0, histFrames_ = 10, histPos_ = 0;
    bool ringFilled_ = false;
    float wNr_ = 0.f, wDrv_ = 0.f, wNrTarget_ = 0.f, wDrvTarget_ = 0.f;
    float beta_ = 2.5f, gMin_ = 0.3f, room_ = 0.f, artifact_ = 0.5f;
    float drvFloor_ = 0.3f, drvSens_ = 1.f, drvDecay_ = 0.f;
    int roomBins_ = 0;
    // hum
    int hum_ = 0;
    float humMix_ = 0.f;
    dsp::SvfCoeffs humC_[6];
    dsp::Svf humS_[2][6];
    dsp::LinearSmoother nrOn_;
    // gate
    dsp::EnvelopeFollower gateEnv_;
    float gateThresh_ = -60.f, gateRange_ = 12.f, gateGr_ = 0.f, gateOpenA_ = 0.f, gateCloseA_ = 0.f;
    int gateHold_ = 0, gateHoldLeft_ = 0;
};

class DeHarsher final : public Module {
public:
    static constexpr int kBands = 12;   // 1/5.5-octave spacing across focus/2 .. focus*2
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    float gainReductionDb() const noexcept override { return deepest_; }
    float bandCutDb(int b) const noexcept { return cut_[b]; }

private:
    double sr_ = 44100.0;
    float freq_[kBands] = {}, cut_[kBands] = {}, thresh_ = 7.f, amount_ = 0.3f, deepest_ = 0.f;
    dsp::SvfCoeffs detC_[kBands], eqC_[kBands];
    dsp::Svf det_[kBands], eq_[kBands][2];
    dsp::EnvelopeFollower env_[kBands];
};

class VocalRider final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override { mode_ = c.idx(params::RiderMode); }
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    float gainDb() const noexcept { return gainDb_.load(std::memory_order_relaxed); }

private:
    double sr_ = 44100.0;
    int mode_ = 0;
    float target_ = -18.f, range_ = 6.f, activity_ = -38.f, manual_ = 0.f;
    float msA_ = 0.f, gainA_ = 0.f, manualA_ = 0.f, ms_ = 0.f, g_ = 0.f, desired_ = 0.f;
    std::atomic<float> gainDb_{0.f};
};

} // namespace lyricore::modules
