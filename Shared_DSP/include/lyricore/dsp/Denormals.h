// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - denormal protection.
//
// Denormal (subnormal) floats appear in decaying feedback paths (reverb, IIR filters, envelopes)
// and can cost 10-100x CPU on x86. Two layers of defence:
//   1. ScopedNoDenormals: sets flush-to-zero / denormals-are-zero for the audio callback.
//      x86 (SSE MXCSR), AArch64 (FPCR.FZ), ARMv7 VFP/NEON (FPSCR.FZ).
//      The MPC SDK framework also flushes on every device; this keeps desktop builds equal.
//   2. flushDenormal(): explicit flush for state variables in feedback loops, so behaviour is
//      correct even where hardware FTZ is unavailable (e.g. host overrides the FPU mode).
#pragma once

#include <cstdint>
#include <cstring>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
  #include <xmmintrin.h>
  #define LYRICORE_FTZ_X86 1
#endif

namespace lyricore::dsp {

class ScopedNoDenormals {
public:
    ScopedNoDenormals() noexcept {
#if defined(LYRICORE_FTZ_X86)
        saved_ = _mm_getcsr();
        _mm_setcsr(static_cast<unsigned int>(saved_) | 0x8040u);   // FTZ (bit 15) | DAZ (bit 6)
#elif defined(__aarch64__)
        uint64_t fpcr;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
        saved_ = fpcr;
        fpcr |= (1ull << 24);           // FZ
        __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr));
#elif defined(__arm__) && defined(__ARM_FP)
        uint32_t fpscr;
        __asm__ __volatile__("vmrs %0, fpscr" : "=r"(fpscr));
        saved_ = fpscr;
        fpscr |= (1u << 24);            // FZ
        __asm__ __volatile__("vmsr fpscr, %0" : : "r"(fpscr));
#endif
    }

    ~ScopedNoDenormals() noexcept {
#if defined(LYRICORE_FTZ_X86)
        _mm_setcsr(static_cast<unsigned int>(saved_));
#elif defined(__aarch64__)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_));
#elif defined(__arm__) && defined(__ARM_FP)
        const uint32_t v = static_cast<uint32_t>(saved_);
        __asm__ __volatile__("vmsr fpscr, %0" : : "r"(v));
#endif
    }

    ScopedNoDenormals(const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

private:
    uint64_t saved_ = 0;
};

// Flush values below ~1e-15 (far below audibility at 24-bit) to exact zero.
inline float flushDenormal(float x) noexcept {
    uint32_t bits;
    std::memcpy(&bits, &x, sizeof bits);
    // exponent below 2^-50 -> zero. Cheap integer test, no branch on FP compare.
    return ((bits & 0x7F800000u) < 0x26800000u) ? 0.f : x;
}

inline double flushDenormal(double x) noexcept {
    return (x > -1e-30 && x < 1e-30) ? 0.0 : x;
}

} // namespace lyricore::dsp
