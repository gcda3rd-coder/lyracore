// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/dsp/Fft.h"

#include <cmath>
#include <utility>

namespace lyricore::dsp {

void Fft::prepare(int size) {
    int n = 1, bits = 0;
    while (n < size) { n <<= 1; ++bits; }
    n_ = n;
    cos_.resize(size_t(n / 2));
    sin_.resize(size_t(n / 2));
    for (int k = 0; k < n / 2; ++k) {
        const double a = -2.0 * 3.14159265358979323846 * k / n;
        cos_[size_t(k)] = float(std::cos(a));
        sin_[size_t(k)] = float(std::sin(a));
    }
    bitrev_.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        int r = 0;
        for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        bitrev_[size_t(i)] = r;
    }
}

void Fft::transform(float* re, float* im, bool inverse) const noexcept {
    const int n = n_;
    for (int i = 0; i < n; ++i) {
        const int j = bitrev_[size_t(i)];
        if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    const float sign = inverse ? -1.f : 1.f;
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len >> 1, step = n / len;
        for (int start = 0; start < n; start += len) {
            for (int k = 0; k < half; ++k) {
                const float wr = cos_[size_t(k * step)], wi = sign * sin_[size_t(k * step)];
                const int a = start + k, b = a + half;
                const float tr = re[b] * wr - im[b] * wi;
                const float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr;        im[a] += ti;
            }
        }
    }
}

} // namespace lyricore::dsp
