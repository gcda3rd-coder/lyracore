// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - polyphase half-band oversampler.
#include <cstddef>
#include "lyricore/dsp/Oversampler.h"

#include <cmath>

namespace lyricore::dsp {

namespace {

double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = x * x * 0.25;
    for (int k = 1; k < 64; ++k) {
        term *= q / (double(k) * double(k));
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}

double kaiserBeta(double attenDb) {
    if (attenDb > 50.0) return 0.1102 * (attenDb - 8.7);
    if (attenDb >= 21.0) return 0.5842 * std::pow(attenDb - 21.0, 0.4) + 0.07886 * (attenDb - 21.0);
    return 0.0;
}

} // namespace

void HalfbandStage::prepare(int numChannels, int halfLength, float stopbandDb) {
    constexpr double kPi = 3.14159265358979323846;
    J_ = halfLength < 1 ? 1 : halfLength;
    const int M = 2 * J_ - 1;                 // outermost non-zero tap offset
    const double beta = kaiserBeta(stopbandDb);
    const double i0b = besselI0(beta);

    taps_.assign(static_cast<size_t>(J_), 0.f);
    double sum = 0.0;
    std::vector<double> t(static_cast<size_t>(J_));
    for (int j = 1; j <= J_; ++j) {
        const int n = 2 * j - 1;              // odd offset
        const double sinc = std::sin(kPi * n * 0.5) / (kPi * n);
        const double r = double(n) / double(M + 1);
        const double w = besselI0(beta * std::sqrt(std::fmax(0.0, 1.0 - r * r))) / i0b;
        t[size_t(j - 1)] = sinc * w;
        sum += 2.0 * t[size_t(j - 1)];
    }
    // Normalise so the odd taps sum to exactly 0.5 -> unity DC gain (centre tap is 0.5).
    for (int j = 0; j < J_; ++j) taps_[size_t(j)] = float(t[size_t(j)] * 0.5 / sum);

    ch_.assign(static_cast<size_t>(numChannels), ChannelState{});
    const size_t L = size_t(2 * J_);
    for (auto& c : ch_) {
        c.upHist.assign(2 * L, 0.f);
        c.downOdd.assign(2 * L, 0.f);
        c.downEven.assign(size_t(J_), 0.f);
    }
    reset();
}

void HalfbandStage::reset() noexcept {
    for (auto& c : ch_) {
        for (auto& v : c.upHist) v = 0.f;
        for (auto& v : c.downOdd) v = 0.f;
        for (auto& v : c.downEven) v = 0.f;
        c.upPos = c.downPos = c.evenPos = 0;
    }
}

void HalfbandStage::upsample(int channel, const float* in, float* out, int n) noexcept {
    ChannelState& c = ch_[size_t(channel)];
    const int J = J_, L = 2 * J_;
    float* h = c.upHist.data();
    const float* tp = taps_.data();
    for (int i = 0; i < n; ++i) {
        // write newest sample twice so the last L samples are contiguous: h[pos+1 .. pos+L]
        c.upPos = (c.upPos + 1 == L) ? 0 : c.upPos + 1;
        h[c.upPos] = in[i];
        h[c.upPos + L] = in[i];
        const float* x = h + c.upPos + L;     // x[-k] = sample k steps ago
        // even output: centre tap (0.5) * 2 = pure delay of J
        const float even = x[-J];
        // odd output: 2 * sum_j h_j * (x[m-J-j+1] + x[m-J+j])
        float acc = 0.f;
        for (int j = 1; j <= J; ++j)
            acc += tp[j - 1] * (x[-(J + j - 1)] + x[-(J - j)]);
        out[2 * i] = even;
        out[2 * i + 1] = 2.f * acc;
    }
}

void HalfbandStage::downsample(int channel, const float* in, float* out, int n) noexcept {
    ChannelState& c = ch_[size_t(channel)];
    const int J = J_, L = 2 * J_;
    float* o = c.downOdd.data();
    const float* tp = taps_.data();
    for (int i = 0; i < n; ++i) {
        const float e = in[2 * i];
        const float od = in[2 * i + 1];

        c.downPos = (c.downPos + 1 == L) ? 0 : c.downPos + 1;
        o[c.downPos] = od;
        o[c.downPos + L] = od;
        const float* x = o + c.downPos + L;   // x[-k] = odd sample k pairs ago

        // even-phase sample delayed by J-1 pairs
        float eDelayed;
        if (J == 1) {
            eDelayed = e;
        } else {
            eDelayed = c.downEven[size_t(c.evenPos)];   // written J-1 pairs ago
            c.downEven[size_t(c.evenPos)] = e;
            c.evenPos = (c.evenPos + 1 == J - 1) ? 0 : c.evenPos + 1;
        }

        float acc = 0.f;
        for (int j = 1; j <= J; ++j)
            acc += tp[j - 1] * (x[-(J - 1 + j)] + x[-(J - j)]);
        out[i] = 0.5f * eDelayed + acc;
    }
}

void Oversampler::prepare(int numChannels, int maxBlockSize, int factor, Quality quality) {
    factor_ = (factor >= 4) ? 4 : (factor >= 2 ? 2 : 1);
    numChannels_ = numChannels;
    maxBlock_ = maxBlockSize;

    const bool hq = quality == Quality::HighQuality;
    const int J1 = hq ? 24 : 8;
    const float A1 = hq ? 100.f : 80.f;
    // The second (inner) stage runs at 2x, where the band of interest is already only the lower
    // half, so a shorter filter reaches the same rejection.
    const int J2 = hq ? 10 : 5;
    const float A2 = hq ? 90.f : 70.f;

    os_.assign(size_t(numChannels), std::vector<float>(size_t(maxBlockSize * factor_), 0.f));
    osPtrs_.resize(size_t(numChannels));
    for (int c = 0; c < numChannels; ++c) osPtrs_[size_t(c)] = os_[size_t(c)].data();

    latency_ = 0;
    if (factor_ >= 2) {
        stage1_.prepare(numChannels, J1, A1);
        latency_ = stage1_.roundTripLatency();
    }
    if (factor_ == 4) {
        stage2_.prepare(numChannels, J2, A2);
        mid_.assign(size_t(numChannels), std::vector<float>(size_t(maxBlockSize * 2), 0.f));
        pad4x_.assign(size_t(numChannels), 0.f);
        // stage 2 round trip is (2*J2-1) samples at 2x; one extra 2x-rate sample makes it 2*J2 -> J2 base samples
        latency_ += J2;
    }
    reset();
}

void Oversampler::reset() noexcept {
    stage1_.reset();
    stage2_.reset();
    for (auto& v : pad4x_) v = 0.f;
}

float* const* Oversampler::upsample(const float* const* in, int numChannels, int n) noexcept {
    if (n > maxBlock_) n = maxBlock_;
    for (int c = 0; c < numChannels && c < numChannels_; ++c) {
        float* dst = os_[size_t(c)].data();
        if (factor_ == 1) {
            for (int i = 0; i < n; ++i) dst[i] = in[c][i];
        } else if (factor_ == 2) {
            stage1_.upsample(c, in[c], dst, n);
        } else {
            float* mid = mid_[size_t(c)].data();
            stage1_.upsample(c, in[c], mid, n);
            stage2_.upsample(c, mid, dst, 2 * n);
        }
    }
    return osPtrs_.data();
}

void Oversampler::downsample(float* const* out, int numChannels, int n) noexcept {
    if (n > maxBlock_) n = maxBlock_;
    for (int c = 0; c < numChannels && c < numChannels_; ++c) {
        const float* src = os_[size_t(c)].data();
        if (factor_ == 1) {
            for (int i = 0; i < n; ++i) out[c][i] = src[i];
        } else if (factor_ == 2) {
            stage1_.downsample(c, src, out[c], n);
        } else {
            float* mid = mid_[size_t(c)].data();
            stage2_.downsample(c, src, mid, 2 * n);
            // one-sample delay at 2x rate so total latency is a whole base-rate sample count
            float prev = pad4x_[size_t(c)];
            for (int i = 0; i < 2 * n; ++i) { const float cur = mid[i]; mid[i] = prev; prev = cur; }
            pad4x_[size_t(c)] = prev;
            stage1_.downsample(c, mid, out[c], n);
        }
    }
}

} // namespace lyricore::dsp
