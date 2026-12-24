// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Single-channel delay line with integer and fractional (cubic Hermite) reads.
// prepare() allocates; push/read are real-time safe.
// Convention: after push(x), read(0) == x.
#pragma once

#include <cstddef>
#include <vector>

namespace lyricore::dsp {

class DelayLine {
public:
    void prepare(int maxDelaySamples) {
        int size = 4;
        while (size < maxDelaySamples + 4) size <<= 1;
        buf_.assign(static_cast<size_t>(size), 0.f);
        mask_ = size - 1;
        w_ = 0;
        maxDelay_ = size - 4;
    }
    void reset() noexcept { for (auto& v : buf_) v = 0.f; w_ = 0; }

    void push(float x) noexcept {
        w_ = (w_ + 1) & mask_;
        buf_[static_cast<size_t>(w_)] = x;
    }
    float read(int delay) const noexcept {
        if (delay > maxDelay_) delay = maxDelay_;
        return buf_[static_cast<size_t>((w_ - delay) & mask_)];
    }
    // Fractional delay >= 1, cubic Hermite interpolation.
    float readFrac(float delay) const noexcept {
        if (delay < 1.f) delay = 1.f;
        if (delay > float(maxDelay_ - 2)) delay = float(maxDelay_ - 2);
        const int i = static_cast<int>(delay);
        const float f = delay - float(i);
        const float xm1 = read(i - 1), x0 = read(i), x1 = read(i + 1), x2 = read(i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    int maxDelay() const noexcept { return maxDelay_; }

private:
    std::vector<float> buf_;
    int mask_ = 0, w_ = 0, maxDelay_ = 0;
};

} // namespace lyricore::dsp
