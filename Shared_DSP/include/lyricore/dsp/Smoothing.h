// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - click-free parameter smoothing.
//
// LinearSmoother:  fixed-length linear ramp to each new target (predictable, used for most params).
// GainSmoother:    multiplicative ramp, perceptually even for gains; handles 0 by ramping through
//                  a -120 dB floor.
// OnePoleSmoother: exponential approach (time constant), used for morph glide and meter ballistics.
//
// All are real-time safe: no allocation, no locks. reset() may be called on sample-rate change;
// it keeps the current value so a rate change never jumps.
#pragma once

#include <functional>

#include <cmath>

namespace lyricore::dsp {

class LinearSmoother {
public:
    void prepare(double sampleRate, float rampMs) noexcept {
        rampSamples_ = rampMs > 0.f ? static_cast<int>(sampleRate * double(rampMs) * 0.001 + 0.5) : 0;
        if (countdown_ > rampSamples_) setTargetAndRestart(target_);
    }
    void setImmediate(float v) noexcept { current_ = target_ = v; countdown_ = 0; step_ = 0.f; }
    void setTarget(float v) noexcept {
        if (std::equal_to<float>()(v, target_)) return;   // exact: a repeated value restarts nothing
        setTargetAndRestart(v);
    }
    float next() noexcept {
        if (countdown_ <= 0) return current_;
        --countdown_;
        current_ = countdown_ == 0 ? target_ : current_ + step_;
        return current_;
    }
    // Advance n samples without per-sample output (for block-rate coefficient updates).
    float skip(int n) noexcept {
        if (n >= countdown_) { current_ = target_; countdown_ = 0; return current_; }
        current_ += step_ * static_cast<float>(n);
        countdown_ -= n;
        return current_;
    }
    bool isSmoothing() const noexcept { return countdown_ > 0; }
    float current() const noexcept { return current_; }
    float target() const noexcept { return target_; }

private:
    void setTargetAndRestart(float v) noexcept {
        target_ = v;
        if (rampSamples_ <= 0) { current_ = v; countdown_ = 0; return; }
        countdown_ = rampSamples_;
        step_ = (target_ - current_) / static_cast<float>(rampSamples_);
    }
    float current_ = 0.f, target_ = 0.f, step_ = 0.f;
    int countdown_ = 0, rampSamples_ = 0;
};

// Smooths a linear gain factor along a dB-linear (exponential) path.
class GainSmoother {
public:
    void prepare(double sampleRate, float rampMs) noexcept {
        rampSamples_ = rampMs > 0.f ? static_cast<int>(sampleRate * double(rampMs) * 0.001 + 0.5) : 0;
        if (countdown_ > rampSamples_) restart();
    }
    void setImmediate(float gain) noexcept { current_ = target_ = gain; countdown_ = 0; }
    void setTarget(float gain) noexcept {
        if (std::equal_to<float>()(gain, target_)) return;
        target_ = gain;
        restart();
    }
    float next() noexcept {
        if (countdown_ <= 0) return current_;
        --countdown_;
        if (countdown_ == 0) { current_ = target_; return current_; }
        work_ *= mult_;
        current_ = work_;   // a ramp to 0 travels down to -120 dB, then snaps to exactly 0
        return current_;
    }
    bool isSmoothing() const noexcept { return countdown_ > 0; }
    float current() const noexcept { return current_; }
    float target() const noexcept { return target_; }

private:
    static constexpr float kFloor = 1e-6f;   // -120 dB
    void restart() noexcept {
        if (rampSamples_ <= 0) { current_ = target_; countdown_ = 0; return; }
        const float from = current_ > kFloor ? current_ : kFloor;
        const float to   = target_  > kFloor ? target_  : kFloor;
        work_ = from;
        mult_ = std::pow(to / from, 1.f / static_cast<float>(rampSamples_));
        countdown_ = rampSamples_;
    }
    float current_ = 1.f, target_ = 1.f, work_ = 1.f, mult_ = 1.f;
    int countdown_ = 0, rampSamples_ = 0;
};

// y += a * (x - y). timeMs is the time to reach ~63% of a step.
class OnePoleSmoother {
public:
    void prepare(double sampleRate, float timeMs) noexcept {
        sampleRate_ = sampleRate;
        setTime(timeMs);
    }
    void setTime(float timeMs) noexcept {
        a_ = timeMs <= 0.f ? 1.f
                           : static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate_ * double(timeMs) * 0.001)));
    }
    void setImmediate(float v) noexcept { y_ = v; }
    float process(float x) noexcept { y_ += a_ * (x - y_); return y_; }
    float current() const noexcept { return y_; }

private:
    double sampleRate_ = 44100.0;
    float a_ = 1.f, y_ = 0.f;
};

} // namespace lyricore::dsp
