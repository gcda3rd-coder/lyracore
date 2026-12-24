// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - lock-free parameter store shared by host/UI threads and the audio thread.
//
// Any thread may call set(). The audio thread calls forEachChange() once at the start of each
// block to pick up what changed, then reads values with get(). No locks, no allocation.
// The MPC host can write parameters from the UI thread while process() runs (host-contract.md),
// which this design tolerates: a change that lands mid-block is seen on the next block.
#pragma once

#include <cstddef>
#include "ParamDefs.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace lyricore::params {

class ParameterState {
public:
    static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock-free for real-time use");
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "atomic<uint32_t> must be lock-free for real-time use");

    ParameterState() noexcept { resetToDefaults(); }

    // Restoring a state (defaults, a saved session, a preset) sets values "quietly": selector parameters
    // with side effects (choosing a vocal character writes its settings) do not fire them, so restored
    // settings are never overwritten.
    void resetToDefaults() noexcept {
        for (int i = 0; i < kNumParams; ++i) setQuiet(static_cast<ParamId>(i), kParams[i].defaultValue);
    }

    void setQuiet(ParamId p, float plain) noexcept {
        quiet_[p >> 5].fetch_or(1u << (p & 31), std::memory_order_relaxed);
        store(p, plain);
    }

    // Audio thread: true if the last change of p was a quiet one (clears the mark).
    bool takeQuiet(ParamId p) noexcept {
        const uint32_t bit = 1u << (p & 31);
        return (quiet_[p >> 5].fetch_and(~bit, std::memory_order_acq_rel) & bit) != 0u;
    }

    // Plain-value set (any thread). Value is clamped/snapped to the parameter's range.
    // A user or host change (any thread): clears a pending quiet mark, so side effects do fire.
    void set(ParamId p, float plain) noexcept {
        quiet_[p >> 5].fetch_and(~(1u << (p & 31)), std::memory_order_relaxed);
        store(p, plain);
    }
    void setNormalised(ParamId p, float n) noexcept { set(p, fromNormalised(kParams[p], n)); }

    float get(ParamId p) const noexcept { return values_[size_t(p)].load(std::memory_order_relaxed); }
    float getNormalised(ParamId p) const noexcept { return toNormalised(kParams[p], get(p)); }
    int   getInt(ParamId p) const noexcept { return static_cast<int>(get(p) + 0.5f); }
    bool  getBool(ParamId p) const noexcept { return get(p) >= 0.5f; }

    // Audio thread: calls fn(ParamId, float plainValue) for every parameter changed since the last call.
    template <typename Fn>
    void forEachChange(Fn&& fn) noexcept {
        for (int w = 0; w < kWords; ++w) {
            uint32_t bits = dirty_[size_t(w)].exchange(0u, std::memory_order_acquire);
            while (bits) {
                const int b = lowestBit(bits);
                bits &= bits - 1u;
                const int idx = w * 32 + b;
                if (idx < kNumParams) fn(static_cast<ParamId>(idx), get(static_cast<ParamId>(idx)));
            }
        }
    }

    bool hasPendingChanges() const noexcept {
        for (int w = 0; w < kWords; ++w)
            if (dirty_[size_t(w)].load(std::memory_order_relaxed)) return true;
        return false;
    }

private:
    static constexpr int kWords = (kNumParams + 31) / 32;
    std::atomic<uint32_t> quiet_[kWords] {};

    void store(ParamId p, float plain) noexcept {   // the quiet mark is written first, then the value
        values_[size_t(p)].store(clampPlain(kParams[p], plain), std::memory_order_relaxed);
        dirty_[size_t(p >> 5)].fetch_or(1u << (p & 31), std::memory_order_release);
    }

    static int lowestBit(uint32_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        return __builtin_ctz(v);
#else
        int n = 0;
        while (!(v & 1u)) { v >>= 1; ++n; }
        return n;
#endif
    }

    std::array<std::atomic<float>, kNumParams> values_{};
    std::array<std::atomic<uint32_t>, kWords> dirty_{};
};

} // namespace lyricore::params
