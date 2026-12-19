// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// In-place iterative radix-2 complex FFT (power-of-two sizes). Original implementation of the
// standard Cooley-Tukey algorithm. prepare() allocates the tables; transforms are real-time safe.
#pragma once

#include <vector>

namespace lyricore::dsp {

class Fft {
public:
    void prepare(int size);
    int size() const noexcept { return n_; }
    // Forward: X[k] = sum x[n] e^{-j 2 pi k n / N}. Inverse is unscaled (multiply by 1/N yourself).
    void forward(float* re, float* im) const noexcept { transform(re, im, false); }
    void inverse(float* re, float* im) const noexcept { transform(re, im, true); }

private:
    void transform(float* re, float* im, bool inverse) const noexcept;
    int n_ = 0;
    std::vector<float> cos_, sin_;
    std::vector<int> bitrev_;
};

} // namespace lyricore::dsp
