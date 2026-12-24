// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/modules/FxModules.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Denormals.h"

#include <cmath>

namespace lyricore::modules {

using namespace params;
using dsp::FilterType;
using dsp::SvfCoeffs;

namespace {
constexpr double kTwoPi = 6.283185307179586;
inline float clampf(float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
constexpr float kDivisionQuarters[12] = { 0.125f, 0.25f * 2.f / 3.f, 0.25f, 0.375f, 0.5f * 2.f / 3.f, 0.5f, 0.75f,
                                          2.f / 3.f, 1.f, 1.5f, 2.f, 4.f };
} // namespace

// ============================================================== SmartDucker
void SmartDucker::update(const ParamCache& c) noexcept {
    const float sens = c.pct(DuckSensitivity);
    enabled_ = c.on(DuckEnable);
    override_ = c.idx(DuckOverride);
    thresh_ = c[DuckThreshold] - 12.f * sens;   // more sensitive = reacts to quieter phrases
    knee_ = 12.f - 9.f * sens;                  // ...and switches more decisively
    env_.setTimes(sr_, 2.f + 8.f * (1.f - sens), c[DuckRelease]);
}

void SmartDucker::process(const float* vocal, float* out, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        const float e = env_.process(vocal[i]);
        float a = 0.f;
        if (enabled_) {
            if (override_ == 1) a = 1.f;
            else if (override_ == 2) a = 0.f;
            else {
                const float t = clampf((dsp::fastDb(e) - thresh_ + 0.5f * knee_) / knee_, 0.f, 1.f);
                a = t * t * (3.f - 2.f * t);   // smoothstep
            }
        }
        // The envelope already gives attack/release; a short glide removes steps from overrides.
        a_ += 0.01f * (a - a_);
        out[i] = a_;
    }
}

// ============================================================== VocalDelay
void VocalDelay::prepare(double sr) {
    sr_ = sr;
    const int maxSamples = int(sr * 2.6);
    lineL_.prepare(maxSamples);
    lineR_.prepare(maxSamples);
    timeL_.prepare(sr, 80.f);
    timeR_.prepare(sr, 80.f);
    on_.prepare(sr, 20.f);
    fade_.prepare(sr, 20.f);
    fade_.setImmediate(1.f);
    reset();
}

void VocalDelay::reset() noexcept {
    lineL_.reset(); lineR_.reset();
    for (int ch = 0; ch < 2; ++ch) { hpS_[ch].reset(); lpS_[ch].reset(); }
    lfo1_ = lfo2_ = 0.f;
}

void VocalDelay::update(const ParamCache& c) noexcept {
    on_.setTarget(c.on(DlyEnable) ? 1.f : 0.f);
    pendingMode_ = c.idx(DlyMode);
    if (!running_) mode_ = pendingMode_;                 // nothing playing: switch at once
    else if (pendingMode_ != mode_) fade_.setTarget(0.f);   // mode switch: fade out, clear, fade in

    double ms = c[DlyTime];
    if (c.on(DlySync)) ms = double(kDivisionQuarters[c.idx(DlyDivision) % 12]) * 60000.0 / bpm_;
    if (ms > 2000.0) ms = 2000.0;
    const float samples = float(ms * sr_ * 0.001);
    width_ = c.pct(DlyWidth);
    const float offset = mode_ == 1 ? width_ * float(0.012 * sr_) : 0.f;   // stereo mode: up to 12 ms R offset
    if (!running_) { timeL_.setImmediate(samples); timeR_.setImmediate(samples + offset); }
    targetL_ = samples;
    targetR_ = samples + offset;

    fb_ = c.pct(DlyFeedback) * (mode_ == 0 ? 0.3f : 1.f);   // slap: mostly a single repeat
    mix_ = c.pct(DlyMix);
    wow_ = c.pct(DlyWow);
    duck_ = c.pct(DlyDuck) * c.pct(DuckAmount);
    hp_ = SvfCoeffs::make(FilterType::HighPass, sr_, c[DlyHpf], 0.707f);
    lp_ = SvfCoeffs::make(FilterType::LowPass, sr_, c[DlyLpf], 0.707f);
}

void VocalDelay::process(const float* send, const float* active, float* outL, float* outR, int n) noexcept {
    const bool want = on_.target() > 0.f;
    if (!running_ && !want) { for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.f; return; }
    if (!running_) { reset(); timeL_.setImmediate(targetL_); timeR_.setImmediate(targetR_); running_ = true; }

    const float wowDepth = wow_ * float(0.002 * sr_);
    const float w1 = float(kTwoPi * 0.6 / sr_), w2 = float(kTwoPi * 0.13 / sr_);
    for (int i = 0; i < n; ++i) {
        if (fade_.current() <= 0.f && !fade_.isSmoothing() && pendingMode_ != mode_) {
            mode_ = pendingMode_;
            reset();
            fade_.setTarget(1.f);
        }
        const float g = on_.next() * fade_.next();
        lfo1_ += w1; if (lfo1_ > 6.2831853f) lfo1_ -= 6.2831853f;
        lfo2_ += w2; if (lfo2_ > 6.2831853f) lfo2_ -= 6.2831853f;
        const float mod = wowDepth * (0.7f * std::sin(lfo1_) + 0.3f * std::sin(lfo2_));
        const float dl = timeL_.process(targetL_) + mod;
        const float dr = timeR_.process(targetR_) + mod;

        // reads happen before this sample is pushed, so d - 1 gives exactly d samples of delay
        float yl = lineL_.readFrac(dl - 1.f), yr = lineR_.readFrac(dr - 1.f);
        yl = lpS_[0].process(hpS_[0].process(yl, hp_), lp_);
        yr = lpS_[1].process(hpS_[1].process(yr, hp_), lp_);
        const float x = send[i];
        // tanh in the loop keeps runaway feedback bounded and adds analog-style softening.
        if (mode_ == 2) {        // ping-pong: input on the left, repeats cross sides
            lineL_.push(dsp::flushDenormal(std::tanh(x + fb_ * yr)));
            lineR_.push(dsp::flushDenormal(std::tanh(fb_ * yl)));
        } else if (mode_ == 0) { // slap: mono
            lineL_.push(dsp::flushDenormal(std::tanh(x + fb_ * yl)));
            lineR_.push(0.f);
            yr = yl;
        } else {                 // stereo
            lineL_.push(dsp::flushDenormal(std::tanh(x + fb_ * yl)));
            lineR_.push(dsp::flushDenormal(std::tanh(x + fb_ * yr)));
        }
        const float m = 0.5f * (yl + yr), s = 0.5f * (yl - yr) * width_;
        const float level = g * mix_ * duckGain(active[i], duck_);
        outL[i] = (m + s) * level;
        outR[i] = (m - s) * level;
    }
    if (!want && on_.current() <= 0.f) running_ = false;
}

// ============================================================== VocalReverb
namespace {
constexpr float kLineMs[VocalReverb::kLines] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.1f, 59.3f, 67.9f, 73.1f };
constexpr float kDiffMs[4] = { 4.7f, 3.6f, 12.7f, 9.3f };
constexpr float kLfoHz[VocalReverb::kLines] = { 0.31f, 0.43f, 0.57f, 0.71f, 0.37f, 0.53f, 0.67f, 0.83f };
constexpr float kErMs[6] = { 7.f, 11.f, 17.f, 23.f, 31.f, 41.f };
constexpr float kErGain[6] = { 0.8f, -0.7f, 0.6f, -0.5f, 0.42f, -0.35f };
} // namespace

void VocalReverb::prepare(double sr) {
    sr_ = sr;
    pre_.prepare(int(sr * 0.30));
    for (auto& l : lines_) l.prepare(int(sr * 0.13));   // longest line 73 ms x size 1.3 + modulation
    for (auto& d : diff_) d.prepare(int(sr * 0.03));
    shimBuf_.prepare(int(sr * 0.2));
    shimGrain_ = int(sr * 0.05);
    on_.prepare(sr, 30.f);
    fade_.prepare(sr, 30.f);
    fade_.setImmediate(1.f);
    preMs_.prepare(sr, 80.f);
    shimHp_ = SvfCoeffs::make(FilterType::HighPass, sr, 300.f, 0.707f);
    configure(type_);
    reset();
}

void VocalReverb::configure(int type) noexcept {
    static constexpr TypeSpec kSpecs[7] = {
        // size  er    erSize diff  modMs darken shimmer
        { 0.45f, 0.60f, 0.40f, 0.60f, 0.15f, 0.10f, 0.00f },   // Room
        { 0.70f, 0.00f, 0.00f, 0.75f, 0.25f, 0.00f, 0.00f },   // Plate
        { 1.00f, 0.30f, 1.00f, 0.70f, 0.30f, 0.10f, 0.00f },   // Hall
        { 0.60f, 0.45f, 0.60f, 0.65f, 0.20f, 0.15f, 0.00f },   // Chamber
        { 1.30f, 0.10f, 1.00f, 0.75f, 0.50f, 0.05f, 0.00f },   // Ambient
        { 0.75f, 0.20f, 0.70f, 0.50f, 0.10f, 0.45f, 0.00f },   // Vintage (darker, less dense)
        { 1.20f, 0.05f, 1.00f, 0.75f, 0.40f, 0.05f, 0.45f },   // Shimmer
    };
    type_ = type < 0 ? 0 : (type > 6 ? 6 : type);
    spec_ = kSpecs[type_];
    for (int i = 0; i < kLines; ++i) len_[i] = float(double(kLineMs[i] * spec_.size) * 0.001 * sr_);
    const float diffScale = std::sqrt(spec_.size);
    for (int d = 0; d < 4; ++d) diffLen_[d] = float(double(kDiffMs[d] * diffScale) * 0.001 * sr_);
}

void VocalReverb::reset() noexcept {
    pre_.reset();
    for (auto& l : lines_) l.reset();
    for (auto& d : diff_) d.reset();
    shimBuf_.reset();
    for (int i = 0; i < kLines; ++i) { lpY_[i] = 0.f; lfoPh_[i] = float(i) * 0.7f; }
    for (int ch = 0; ch < 2; ++ch) { loS_[ch].reset(); hiS_[ch].reset(); }
    shimHpS_.reset();
    shimPhase_ = 0.f;
    shimFb_ = 0.f;
}

void VocalReverb::update(const ParamCache& c) noexcept {
    on_.setTarget(c.on(RevEnable) ? 1.f : 0.f);
    pendingType_ = c.idx(RevType);
    if (!running_ && pendingType_ != type_) configure(pendingType_);   // nothing playing: switch at once
    else if (pendingType_ != type_) fade_.setTarget(0.f);
    decay_ = c[RevDecay];
    damping_ = clampf(c.pct(RevDamping) + spec_.darken, 0.f, 1.f);
    mix_ = c.pct(RevMix);
    duck_ = c.pct(RevDuck) * c.pct(DuckAmount);
    width_ = c.pct(RevWidth);
    shimmer_ = c.tracking ? 0.f : clampf(c.pct(RevShimmer) + spec_.shimmer, 0.f, 1.f);   // shimmer pauses in Tracking
    preMs_.setTarget(c[RevPredelay]);
    for (int i = 0; i < kLines; ++i)
        gain_[i] = std::pow(10.f, -3.f * (len_[i] / float(sr_)) / decay_);   // RT60 per line
    // In-loop damping: one-pole low-pass, 20 kHz (no damping) down to ~1.5 kHz.
    const float fc = 1500.f + 18500.f * (1.f - damping_) * (1.f - damping_);
    lpA_ = float(std::exp(-kTwoPi * double(fc) / sr_));
    lo_ = SvfCoeffs::make(FilterType::HighPass, sr_, c[RevLowCut], 0.707f);
    hi_ = SvfCoeffs::make(FilterType::LowPass, sr_, c[RevHighCut], 0.707f);
}

void VocalReverb::process(const float* send, const float* active, float* outL, float* outR, int n) noexcept {
    const bool want = on_.target() > 0.f;
    if (!running_ && !want) { for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.f; return; }
    if (!running_) { reset(); running_ = true; }

    const float g = spec_.diffusion;
    const float modDepth = float(double(spec_.modMs) * 0.001 * sr_);
    const float lfoW = float(kTwoPi / sr_);
    for (int i = 0; i < n; ++i) {
        if (fade_.current() <= 0.f && !fade_.isSmoothing() && pendingType_ != type_) {
            configure(pendingType_);
            reset();
            fade_.setTarget(1.f);
        }
        const float level = on_.next() * fade_.next();

        // predelay + shimmer feed
        pre_.push(send[i] + shimFb_);
        const float preSamples = std::fmax(1.f, preMs_.next() * float(sr_ * 0.001));
        float x = pre_.readFrac(preSamples);

        // early reflections from the predelayed signal
        float erL = 0.f, erR = 0.f;
        if (spec_.er > 0.f) {
            for (int k = 0; k < 6; ++k) {
                const float tap = pre_.readFrac(preSamples + kErMs[k] * spec_.erSize * float(sr_ * 0.001) + 1.f);
                if (k & 1) erR += kErGain[k] * tap; else erL += kErGain[k] * tap;
            }
            erL *= spec_.er; erR *= spec_.er;
        }

        // input diffusion: 4 Schroeder all-passes
        for (int d = 0; d < 4; ++d) {
            const float delayed = diff_[d].read(int(diffLen_[d]));
            const float w = x + g * delayed;
            diff_[d].push(dsp::flushDenormal(w));
            x = delayed - g * w;
        }

        // 8-line FDN with Hadamard feedback matrix
        float o[kLines];
        for (int l = 0; l < kLines; ++l) {
            lfoPh_[l] += lfoW * kLfoHz[l];
            if (lfoPh_[l] > 6.2831853f) lfoPh_[l] -= 6.2831853f;
            const float d = len_[l] + (l < 4 ? modDepth * std::sin(lfoPh_[l]) : 0.f);
            float y = lines_[l].readFrac(d);
            lpY_[l] = dsp::flushDenormal((1.f - lpA_) * y + lpA_ * lpY_[l]);
            o[l] = lpY_[l] * gain_[l];
        }
        // fast Walsh-Hadamard transform, normalised by 1/sqrt(8)
        float h[kLines];
        for (int l = 0; l < kLines; ++l) h[l] = o[l];
        for (int len = 1; len < kLines; len <<= 1)
            for (int a = 0; a < kLines; a += len << 1)
                for (int b = a; b < a + len; ++b) { const float u = h[b], v = h[b + len]; h[b] = u + v; h[b + len] = u - v; }
        constexpr float kNorm = 0.35355339f;
        for (int l = 0; l < kLines; ++l)
            lines_[l].push(dsp::flushDenormal(h[l] * kNorm + ((l & 1) ? -x : x) * 0.5f));

        float wl = (o[0] - o[2] + o[4] - o[6]) * 0.5f + erL;
        float wr = (o[1] - o[3] + o[5] - o[7]) * 0.5f + erR;

        // shimmer: octave-up grain shifter fed back into the predelay input
        if (shimmer_ > 0.f) {
            shimBuf_.push(0.5f * (wl + wr));
            shimPhase_ += 1.f / float(shimGrain_);
            if (shimPhase_ >= 1.f) shimPhase_ -= 1.f;
            const float p2 = shimPhase_ + 0.5f >= 1.f ? shimPhase_ - 0.5f : shimPhase_ + 0.5f;
            // reading position closes in at 1 sample per sample -> playback at 2x speed = +1 octave
            const float d1 = 2.f + (1.f - shimPhase_) * float(shimGrain_);
            const float d2 = 2.f + (1.f - p2) * float(shimGrain_);
            const float w1 = 1.f - std::fabs(2.f * shimPhase_ - 1.f), w2 = 1.f - std::fabs(2.f * p2 - 1.f);
            const float shifted = w1 * shimBuf_.readFrac(d1) + w2 * shimBuf_.readFrac(d2);
            shimFb_ = dsp::flushDenormal(shimHpS_.process(shifted, shimHp_) * shimmer_ * 0.5f);
        } else {
            shimFb_ = 0.f;
        }

        wl = hiS_[0].process(loS_[0].process(wl, lo_), hi_);
        wr = hiS_[1].process(loS_[1].process(wr, lo_), hi_);
        const float m = 0.5f * (wl + wr), s = 0.5f * (wl - wr) * width_;
        const float gain = level * mix_ * duckGain(active[i], duck_);
        outL[i] = (m + s) * gain;
        outR[i] = (m - s) * gain;
    }
    if (!want && on_.current() <= 0.f) running_ = false;
}

// ============================================================== StereoStage
void StereoStage::prepare(double sr) {
    sr_ = sr;
    static constexpr float kApMs[3] = { 4.1f, 7.3f, 11.7f };
    for (int k = 0; k < 3; ++k) { apLen_[k] = int(double(kApMs[k]) * 0.001 * sr); ap_[k].prepare(apLen_[k] + 2); }
    on_.prepare(sr, 20.f);
    mono_.prepare(sr, 20.f);
    reset();
}

void StereoStage::reset() noexcept {
    for (auto& a : ap_) a.reset();
    sideHp_.reset();
}

void StereoStage::update(const ParamCache& c) noexcept {
    on_.setTarget(c.on(StEnable) ? 1.f : 0.f);
    width_ = c.pct(StWidth);
    const float lock = c.pct(StCenter);
    // Centre lock: the lead vocal's own side content is never widened past 100%, and the vocal
    // is kept out of the decorrelated spread. Effects returns are widened freely.
    vocalWidth_ = width_ + lock * (std::fmin(width_, 1.f) - width_);
    spread_ = c.pct(StSpread) * 0.7f;
    lockSpread_ = 1.f - lock;
    midG_ = dsp::dbToGain(c[StMidGain]);
    sideG_ = dsp::dbToGain(c[StSideGain]);
    sideHp_.setup(true, 4, sr_, c[StMonoBass]);
}

void StereoStage::process(const float* vL, const float* vR, const float* fL, const float* fR,
                          float* outL, float* outR, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        const float vm = 0.5f * (vL[i] + vR[i]), vs = 0.5f * (vL[i] - vR[i]);
        const float fm = 0.5f * (fL[i] + fR[i]), fs = 0.5f * (fL[i] - fR[i]);
        const float plainL = vL[i] + fL[i], plainR = vR[i] + fR[i];

        // Decorrelated spread lives only in the side channel, so L+R (mono) is unchanged.
        float src = fm + lockSpread_ * vm;
        for (int k = 0; k < 3; ++k) {
            constexpr float g = 0.6f;
            const float delayed = ap_[k].read(apLen_[k]);
            const float w = src + g * delayed;
            ap_[k].push(dsp::flushDenormal(w));
            src = delayed - g * w;
        }
        float side = vs * vocalWidth_ + fs * width_ + spread_ * src;
        side = sideHp_.process(side) * sideG_;
        side *= 1.f - mono_.next();
        const float mid = (vm + fm) * midG_;
        const float g = on_.next();
        outL[i] = plainL + g * ((mid + side) - plainL);
        outR[i] = plainR + g * ((mid - side) - plainR);
    }
}

// ============================================================== OutputLimiter
void OutputLimiter::prepare(double sr, bool tracking) {
    sr_ = sr;
    maxLook_ = int(std::ceil(0.0015 * sr)) + 1;
    const int maxDelay = maxLook_ + kTpDelay + 4;
    audio_[0].prepare(maxDelay);
    audio_[1].prepare(maxDelay);
    tp_.prepare(2, 16, 80.f);
    tp2_.prepare(2, 4, 60.f);
    dqVal_.assign(size_t(maxLook_ + kTpDelay + 4), 1.f);
    dqIdx_.assign(dqVal_.size(), 0);
    box_.assign(size_t(maxLook_ + 1), 1.f);
    setTracking(tracking);
}

void OutputLimiter::setTracking(bool tracking) noexcept {
    truePeak_ = !tracking;
    look_ = int(std::ceil((tracking ? 0.0005 : 0.0015) * sr_));
    if (look_ < 1) look_ = 1;
    if (look_ > maxLook_) look_ = maxLook_;
    reset();
}

void OutputLimiter::reset() noexcept {
    audio_[0].reset(); audio_[1].reset();
    tp_.reset();
    tp2_.reset();
    dqHead_ = dqTail_ = 0;
    for (auto& b : box_) b = 1.f;
    boxSum_ = double(look_);
    boxPos_ = 0;
    env_ = 1.f;
    counter_ = 0;
}

void OutputLimiter::update(const ParamCache& c) noexcept {
    enabled_ = c.on(OutLimiter);
    ceiling_ = dsp::dbToGain(c[OutCeiling]);
    relA_ = dsp::timeCoeff(sr_, c[OutRelease]);
}

void OutputLimiter::process(float* L, float* R, int n) noexcept {
    const int cap = int(dqVal_.size());
    float minGain = 1.f;
    const int delay = latency();
    for (int i = 0; i < n; ++i) {
        audio_[0].push(L[i]);
        audio_[1].push(R[i]);

        // detection
        float peak;
        if (truePeak_) {
            float p2[2], p4[4];
            peak = 0.f;
            for (int ch = 0; ch < 2; ++ch) {
                tp_.upsample(ch, ch == 0 ? &L[i] : &R[i], p2, 1);
                tp2_.upsample(ch, p2, p4, 2);
                for (float v : p4) peak = std::fmax(peak, std::fabs(v));
            }
        } else {
            peak = std::fmax(std::fabs(L[i]), std::fabs(R[i]));
        }
        const float req = (enabled_ && peak > ceiling_) ? ceiling_ / peak : 1.f;

        // sliding minimum over look_ + 1 detection values (monotonic deque, fixed storage)
        const long j = counter_++;
        while (dqTail_ != dqHead_) {
            const int last = (dqTail_ - 1 + cap) % cap;
            if (dqVal_[size_t(last)] >= req) dqTail_ = last; else break;
        }
        dqVal_[size_t(dqTail_)] = req;
        dqIdx_[size_t(dqTail_)] = j;
        dqTail_ = (dqTail_ + 1) % cap;
        while (dqIdx_[size_t(dqHead_)] < j - look_) dqHead_ = (dqHead_ + 1) % cap;
        const float hold = dqVal_[size_t(dqHead_)];

        // release, then a box filter of length look_ so gain reaches its target by the time the peak arrives
        env_ = hold < env_ ? hold : env_ + relA_ * (hold - env_);
        boxSum_ += double(env_) - double(box_[size_t(boxPos_)]);
        box_[size_t(boxPos_)] = env_;
        boxPos_ = boxPos_ + 1 >= look_ ? 0 : boxPos_ + 1;
        const float gain = float(boxSum_ / double(look_));
        minGain = std::fmin(minGain, gain);

        float yl = audio_[0].read(delay) * gain, yr = audio_[1].read(delay) * gain;
        if (enabled_) {   // final safety: never exceed the ceiling on sample peaks
            yl = clampf(yl, -ceiling_, ceiling_);
            yr = clampf(yr, -ceiling_, ceiling_);
        }
        L[i] = yl;
        R[i] = yr;
    }
    // re-sum once per block so floating-point drift in the running sum can never accumulate
    double sum = 0.0;
    for (int k = 0; k < look_; ++k) sum += double(box_[size_t(k)]);
    boxSum_ = sum;
    blockGr_ = dsp::gainToDb(minGain);
}

} // namespace lyricore::modules
