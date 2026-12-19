// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Send effects (delay, reverb), smart FX ducking, stereo stage and output limiter.
// These run after the insert chain and have their own crossfaded enables.
#pragma once

#include "lyricore/dsp/DelayLine.h"
#include "lyricore/dsp/Dynamics.h"
#include "lyricore/dsp/Oversampler.h"
#include "lyricore/dsp/Smoothing.h"
#include "lyricore/dsp/Svf.h"
#include "lyricore/engine/Module.h"

#include <vector>

namespace lyricore::modules {

using engine::ParamCache;

// Produces a 0..1 "vocal is active" amount per sample from the processed lead vocal.
class SmartDucker {
public:
    void prepare(double sr) noexcept { sr_ = sr; reset(); }
    void reset() noexcept { env_.reset(); a_ = 0.f; }
    void update(const ParamCache& c) noexcept;
    void process(const float* vocal, float* activeOut, int n) noexcept;
    float current() const noexcept { return a_; }

private:
    double sr_ = 44100.0;
    dsp::EnvelopeFollower env_;
    float thresh_ = -30.f, knee_ = 6.f, a_ = 0.f;
    int override_ = 0;
    bool enabled_ = true;
};

// Wet-path gain for an effect given the ducker's activity: 100% duck depth = -30 dB while active.
inline float duckGain(float active, float depth01) noexcept {
    return active * depth01 > 0.f ? std::pow(10.f, -1.5f * active * depth01) : 1.f;
}

class VocalDelay {
public:
    void prepare(double sr);
    void reset() noexcept;
    void setTempo(double bpm) noexcept { bpm_ = bpm > 20.0 && bpm < 999.0 ? bpm : 120.0; }
    void update(const ParamCache& c) noexcept;
    // send: mono input; active: ducker output; writes wet into outL/outR (overwrites).
    void process(const float* send, const float* active, float* outL, float* outR, int n) noexcept;
    float currentDelayMs() const noexcept { return float(double(timeL_.current()) / sr_ * 1000.0); }

private:
    double sr_ = 44100.0, bpm_ = 120.0;
    dsp::DelayLine lineL_, lineR_;
    dsp::OnePoleSmoother timeL_, timeR_;
    dsp::LinearSmoother on_, fade_;
    dsp::SvfCoeffs hp_, lp_;
    dsp::Svf hpS_[2], lpS_[2];
    int mode_ = 1, pendingMode_ = 1;
    bool running_ = false;
    float fb_ = 0.25f, mix_ = 0.15f, width_ = 1.f, wow_ = 0.f, duck_ = 0.4f, lfo1_ = 0.f, lfo2_ = 0.f;
    float targetL_ = 0.f, targetR_ = 0.f;
};

class VocalReverb {
public:
    static constexpr int kLines = 8;
    void prepare(double sr);
    void reset() noexcept;
    void update(const ParamCache& c) noexcept;
    void process(const float* send, const float* active, float* outL, float* outR, int n) noexcept;

private:
    struct TypeSpec { float size, er, erSize, diffusion, modMs, darken, shimmer; };
    void configure(int type) noexcept;

    double sr_ = 44100.0;
    dsp::DelayLine pre_, lines_[kLines], diff_[4], shimBuf_;
    float len_[kLines] = {}, gain_[kLines] = {}, lpA_ = 0.f, lpY_[kLines] = {}, lfoPh_[kLines] = {};
    float diffLen_[4] = {};
    TypeSpec spec_{};
    int type_ = 1, pendingType_ = 1;
    bool running_ = false;
    dsp::LinearSmoother on_, fade_, preMs_;
    dsp::SvfCoeffs lo_, hi_, shimHp_;
    dsp::Svf loS_[2], hiS_[2], shimHpS_;
    float decay_ = 1.6f, damping_ = 0.5f, mix_ = 0.12f, duck_ = 0.4f, width_ = 1.f, shimmer_ = 0.f;
    float shimPhase_ = 0.f, shimFb_ = 0.f;
    int shimGrain_ = 2048;
};

// Width / spread / mono-bass / M-S gains / mono check, with centre lock for the lead vocal.
class StereoStage {
public:
    void prepare(double sr);
    void reset() noexcept;
    void applyDiscrete(const ParamCache& c) noexcept { mono_.setTarget(c.on(params::StMonoCheck) ? 1.f : 0.f); }
    void update(const ParamCache& c) noexcept;
    // vocal + fx in, combined stereo out (outL/outR may alias vocal buffers).
    void process(const float* vL, const float* vR, const float* fL, const float* fR, float* outL, float* outR, int n) noexcept;

private:
    double sr_ = 44100.0;
    dsp::DelayLine ap_[3];
    int apLen_[3] = {};
    dsp::ButterworthCascade sideHp_;
    dsp::LinearSmoother on_, mono_;
    float width_ = 1.f, vocalWidth_ = 1.f, spread_ = 0.f, lockSpread_ = 0.f, midG_ = 1.f, sideG_ = 1.f;
};

// Look-ahead peak limiter. Mix mode: 1.5 ms look-ahead with 4x inter-sample (true-peak) detection;
// Tracking mode: 0.5 ms look-ahead, sample-peak detection. Latency is constant per mode,
// also while the limiter is switched off, so host delay compensation never changes with it.
class OutputLimiter {
public:
    void prepare(double sr, bool tracking);
    void setTracking(bool tracking) noexcept;   // real-time safe; resets state
    void reset() noexcept;
    void update(const ParamCache& c) noexcept;
    void process(float* L, float* R, int n) noexcept;
    int latency() const noexcept { return look_ + (truePeak_ ? kTpDelay : 0); }
    float blockGr() const noexcept { return blockGr_; }

private:
    // Detector delay: stage 1 (J = 16, passband to ~18.5 kHz at 44.1 kHz) delays 16 samples;
    // stage 2 (J = 4, at 2x) delays 4 samples at 2x = 2 base samples.
    static constexpr int kTpDelay = 18;
    double sr_ = 44100.0;
    int look_ = 66, maxLook_ = 0;
    bool truePeak_ = true, enabled_ = true;
    float ceiling_ = 0.89f, relA_ = 0.f, env_ = 1.f, blockGr_ = 0.f;
    dsp::DelayLine audio_[2];
    dsp::HalfbandStage tp_, tp2_;
    std::vector<float> dqVal_, box_;
    std::vector<long> dqIdx_;
    int dqHead_ = 0, dqTail_ = 0, boxPos_ = 0;
    double boxSum_ = 0.0;
    long counter_ = 0;
};

} // namespace lyricore::modules
