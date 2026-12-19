// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - 2x / 4x oversampling for nonlinear stages (saturation, clipping, FET).
//
// Linear-phase polyphase half-band FIR stages (Kaiser-windowed sinc), cascaded for 4x.
// Half-band filters have every second tap at zero, so each stage costs about half a normal FIR.
// Linear phase means the dry/wet mix inside a module never comb-filters.
//
// Two qualities:
//   LowLatency  (Tracking mode): 31-tap stages, ~0.3 ms at 2x / 44.1 kHz, passband to ~15.7 kHz
//   HighQuality (Mix mode):      95-tap stages, ~1.1 ms at 2x / 44.1 kHz, passband to ~19.4 kHz
// latencySamples() is always a whole number of base-rate samples so it can be reported to the host
// and compensated exactly on dry paths.
//
// prepare() allocates; everything else is real-time safe.
#pragma once

#include <vector>

namespace lyricore::dsp {

class HalfbandStage {
public:
    // halfLength J: J non-zero taps on each side of the centre (filter length 4J-1).
    void prepare(int numChannels, int halfLength, float stopbandDb);
    void reset() noexcept;

    // in: n samples -> out: 2n samples
    void upsample(int channel, const float* in, float* out, int n) noexcept;
    // in: 2n samples -> out: n samples
    void downsample(int channel, const float* in, float* out, int n) noexcept;

    // Round-trip delay (up + down) in samples at this stage's lower rate.
    int roundTripLatency() const noexcept { return 2 * J_ - 1; }
    int halfLength() const noexcept { return J_; }
    const std::vector<float>& oddTaps() const noexcept { return taps_; }

private:
    struct ChannelState {
        std::vector<float> upHist;    // 2 * L (mirrored ring), L = 2J
        std::vector<float> downOdd;   // 2 * L mirrored ring of odd-phase samples
        std::vector<float> downEven;  // ring of J even-phase samples (delay J-1)
        int upPos = 0, downPos = 0, evenPos = 0;
    };
    int J_ = 0;
    std::vector<float> taps_;         // h[2j-1], j = 1..J (symmetric)
    std::vector<ChannelState> ch_;
};

class Oversampler {
public:
    enum class Quality { LowLatency, HighQuality };

    // factor: 1 (bypass), 2 or 4. Allocates.
    void prepare(int numChannels, int maxBlockSize, int factor, Quality quality);
    void reset() noexcept;

    int factor() const noexcept { return factor_; }
    int latencySamples() const noexcept { return latency_; }

    // Upsamples n samples per channel; returns the oversampled buffers (n * factor samples each).
    float* const* upsample(const float* const* in, int numChannels, int n) noexcept;
    // Downsamples the buffers returned by upsample() back into out (n samples each).
    void downsample(float* const* out, int numChannels, int n) noexcept;

private:
    int factor_ = 1, latency_ = 0, maxBlock_ = 0, numChannels_ = 0;
    HalfbandStage stage1_, stage2_;
    std::vector<std::vector<float>> mid_;       // 2x buffers (used for 4x)
    std::vector<std::vector<float>> os_;        // final oversampled buffers
    std::vector<float*> osPtrs_;
    std::vector<float> pad4x_;                  // one 2x-rate sample per channel to make 4x latency integral
};

} // namespace lyricore::dsp
