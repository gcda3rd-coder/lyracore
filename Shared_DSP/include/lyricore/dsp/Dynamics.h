// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Shared building blocks for dynamics processors.
#pragma once

#include <cmath>

namespace lyricore::dsp {

inline float timeCoeff(double sampleRate, float ms) noexcept {
    if (ms <= 0.f) return 1.f;
    return static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * double(ms) * 0.001)));
}

// Fast level in dB of a linear magnitude (floor -120 dB).
inline float fastDb(float mag) noexcept {
    return mag > 1e-6f ? 20.f * std::log10(mag) : -120.f;
}

// Soft-knee downward gain computer. Returns gain change in dB (<= 0).
inline float compressorGain(float levelDb, float thresholdDb, float ratio, float kneeDb) noexcept {
    const float over = levelDb - thresholdDb;
    const float slope = 1.f / ratio - 1.f;   // negative
    if (kneeDb > 0.f && 2.f * over > -kneeDb && 2.f * over < kneeDb) {
        const float t = over + kneeDb * 0.5f;
        return slope * t * t / (2.f * kneeDb);
    }
    return over > 0.f ? slope * over : 0.f;
}

// Attack/release smoother operating on a gain-change value in dB (more negative = more reduction).
class GainReductionSmoother {
public:
    void setTimes(double sampleRate, float attackMs, float releaseMs) noexcept {
        att_ = timeCoeff(sampleRate, attackMs);
        rel_ = timeCoeff(sampleRate, releaseMs);
    }
    void reset() noexcept { y_ = 0.f; }
    float process(float targetDb) noexcept {
        y_ += (targetDb < y_ ? att_ : rel_) * (targetDb - y_);
        return y_;
    }
    float current() const noexcept { return y_; }

private:
    float att_ = 1.f, rel_ = 1.f, y_ = 0.f;
};

// Peak envelope follower on a linear magnitude.
class EnvelopeFollower {
public:
    void setTimes(double sampleRate, float attackMs, float releaseMs) noexcept {
        att_ = timeCoeff(sampleRate, attackMs);
        rel_ = timeCoeff(sampleRate, releaseMs);
    }
    void reset() noexcept { y_ = 0.f; }
    float process(float x) noexcept {
        const float a = std::fabs(x);
        y_ += (a > y_ ? att_ : rel_) * (a - y_);
        if (y_ < 1e-12f) y_ = 0.f;
        return y_;
    }
    float current() const noexcept { return y_; }

private:
    float att_ = 1.f, rel_ = 1.f, y_ = 0.f;
};

} // namespace lyricore::dsp
