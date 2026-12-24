// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Lock-free tap from the audio thread to the visual displays: the audio thread writes stereo samples into a
// ring buffer (never blocks, never allocates); the UI reads the latest N samples. Old samples are simply
// overwritten, which is right for a live display.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace lyricore::desktop {

class AnalyserTap {
public:
    static constexpr int kSize = 16384;   // power of two

    void push(const float* L, const float* R, int n) noexcept {
        uint32_t w = write_.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++w) {
            l_[w & (kSize - 1)] = L[i];
            r_[w & (kSize - 1)] = R ? R[i] : L[i];
        }
        write_.store(w, std::memory_order_release);
    }

    // Copies the newest n samples (oldest first). Returns false until that many have been written.
    bool latest(float* L, float* R, int n) const noexcept {
        const uint32_t w = write_.load(std::memory_order_acquire);
        if (n > kSize || w < uint32_t(n)) return false;
        for (int i = 0; i < n; ++i) {
            const uint32_t k = (w - uint32_t(n) + uint32_t(i)) & (kSize - 1);
            L[i] = l_[k];
            if (R) R[i] = r_[k];
        }
        return true;
    }

private:
    std::array<float, kSize> l_ {}, r_ {};
    std::atomic<uint32_t> write_ { 0 };
};

} // namespace lyricore::desktop
