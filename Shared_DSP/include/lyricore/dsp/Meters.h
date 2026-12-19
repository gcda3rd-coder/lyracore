// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - level, clip and gain-reduction metering.
//
// The audio thread measures; the UI thread reads. Readings are published through relaxed
// atomics (a meter value is self-contained, so no ordering is needed). No locks, no allocation.
//
// Ballistics (applied on the audio thread so every UI shows the same thing):
//   peak:      instant attack, 20 dB/s fall (IEC 60268-18 style peak programme meter fall rate)
//   peak hold: 1.5 s hold, then falls
//   RMS:       300 ms exponential window (VU-like integration, displayed in dBFS)
//   clip:      latching flag + count of samples at or above the clip level (0 dBFS by default);
//              cleared only by the UI (clicking the indicator)
#pragma once

#include "Decibels.h"

#include <atomic>
#include <cmath>

namespace lyricore::dsp {

struct MeterReading {
    float peakDb = kMinusInfDb;
    float holdDb = kMinusInfDb;
    float rmsDb  = kMinusInfDb;
    bool  clipped = false;
    unsigned clipCount = 0;
};

class LevelMeter {
public:
    void prepare(double sampleRate, float clipLevelDb = 0.f) noexcept {
        sampleRate_ = sampleRate;
        clipLevel_ = dbToGain(clipLevelDb) * 0.99999f;   // tolerate float rounding of exactly 0 dBFS
        rmsCoeff_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * 0.300)));
        reset();
    }

    void reset() noexcept {
        peakDb_ = holdDb_ = kMinusInfDb;
        holdSamplesLeft_ = 0;
        msq_ = 0.f;
        publish();
        resetClip();
    }

    // Audio thread. channels: array of numChannels pointers, n samples each.
    void process(const float* const* channels, int numChannels, int n) noexcept {
        if (n <= 0) return;
        float blockPeak = 0.f;
        unsigned clips = 0;
        for (int i = 0; i < n; ++i) {
            float frameSq = 0.f;
            for (int c = 0; c < numChannels; ++c) {
                const float s = channels[c][i];
                const float a = std::fabs(s);
                if (a > blockPeak) blockPeak = a;
                if (a >= clipLevel_) ++clips;
                frameSq += s * s;
            }
            frameSq /= static_cast<float>(numChannels > 0 ? numChannels : 1);
            msq_ += rmsCoeff_ * (frameSq - msq_);
        }
        if (msq_ < 1e-14f) msq_ = 0.f;

        const float blockSeconds = static_cast<float>(n / sampleRate_);
        const float blockPeakDb = gainToDb(blockPeak);

        // peak: instant attack, constant dB/s fall
        const float fallen = peakDb_ - kFallDbPerSec * blockSeconds;
        peakDb_ = blockPeakDb > fallen ? blockPeakDb : (fallen < kMinusInfDb ? kMinusInfDb : fallen);

        // hold
        if (blockPeakDb >= holdDb_) {
            holdDb_ = blockPeakDb;
            holdSamplesLeft_ = static_cast<long>(double(kHoldSeconds) * sampleRate_);
        } else if (holdSamplesLeft_ > 0) {
            holdSamplesLeft_ -= n;
        } else {
            const float hf = holdDb_ - kFallDbPerSec * blockSeconds;
            holdDb_ = hf < peakDb_ ? peakDb_ : hf;
        }

        if (clips) {
            clipCount_.fetch_add(clips, std::memory_order_relaxed);
            clipped_.store(true, std::memory_order_relaxed);
        }
        publish();
    }

    // UI thread.
    MeterReading read() const noexcept {
        MeterReading r;
        r.peakDb = pubPeak_.load(std::memory_order_relaxed);
        r.holdDb = pubHold_.load(std::memory_order_relaxed);
        r.rmsDb  = pubRms_.load(std::memory_order_relaxed);
        r.clipped = clipped_.load(std::memory_order_relaxed);
        r.clipCount = clipCount_.load(std::memory_order_relaxed);
        return r;
    }
    void resetClip() noexcept {
        clipped_.store(false, std::memory_order_relaxed);
        clipCount_.store(0u, std::memory_order_relaxed);
    }

private:
    static constexpr float kFallDbPerSec = 20.f;
    static constexpr float kHoldSeconds = 1.5f;

    void publish() noexcept {
        pubPeak_.store(peakDb_, std::memory_order_relaxed);
        pubHold_.store(holdDb_, std::memory_order_relaxed);
        pubRms_.store(gainToDb(std::sqrt(msq_)), std::memory_order_relaxed);
    }

    double sampleRate_ = 44100.0;
    float clipLevel_ = 1.f, rmsCoeff_ = 0.f;
    float peakDb_ = kMinusInfDb, holdDb_ = kMinusInfDb, msq_ = 0.f;
    long holdSamplesLeft_ = 0;

    std::atomic<float> pubPeak_{kMinusInfDb}, pubHold_{kMinusInfDb}, pubRms_{kMinusInfDb};
    std::atomic<bool> clipped_{false};
    std::atomic<unsigned> clipCount_{0u};
};

// Gain reduction meter: the audio thread reports the deepest reduction (in dB, <= 0) seen in each
// block; the published value falls instantly and recovers at 30 dB/s so short grabs stay visible.
class GainReductionMeter {
public:
    void prepare(double sampleRate) noexcept { sampleRate_ = sampleRate; reset(); }
    void reset() noexcept { grDb_ = 0.f; pub_.store(0.f, std::memory_order_relaxed); }

    void pushBlock(float deepestGrDb, int n) noexcept {
        if (deepestGrDb > 0.f) deepestGrDb = 0.f;
        const float recovered = grDb_ + kRecoverDbPerSec * static_cast<float>(n / sampleRate_);
        grDb_ = deepestGrDb < recovered ? deepestGrDb : (recovered > 0.f ? 0.f : recovered);
        pub_.store(grDb_, std::memory_order_relaxed);
    }
    float read() const noexcept { return pub_.load(std::memory_order_relaxed); }

private:
    static constexpr float kRecoverDbPerSec = 30.f;
    double sampleRate_ = 44100.0;
    float grDb_ = 0.f;
    std::atomic<float> pub_{0.f};
};

} // namespace lyricore::dsp
