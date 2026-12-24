// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - state-variable filter (trapezoidal / zero-delay-feedback topology).
//
// Chosen over direct-form biquads because its coefficients can change every sample without
// zipper noise or instability. That matters here: dynamic EQ, the de-esser, the body shaper and
// the Sound Morph Wheel all move filter settings continuously.
//
// Topology: Andrew Simper, "Linear Trapezoidal Integrated SVF" (Cytomic technical paper, 2013),
// a published method; this is an original implementation.
#pragma once

#include "Denormals.h"

#include <cmath>

namespace lyricore::dsp {

enum class FilterType { LowPass, HighPass, BandPass, Notch, Bell, LowShelf, HighShelf, AllPass };

struct SvfCoeffs {
    float a1 = 1.f, a2 = 0.f, a3 = 0.f;
    float m0 = 1.f, m1 = 0.f, m2 = 0.f;

    // freqHz is clamped below Nyquist. gainDb is used by Bell and the shelves only.
    static SvfCoeffs make(FilterType type, double sampleRate, float freqHz, float q, float gainDb = 0.f) noexcept {
        constexpr double kPi = 3.14159265358979323846;
        const double nyq = 0.5 * sampleRate;
        double f = freqHz < 1.f ? 1.0 : static_cast<double>(freqHz);
        if (f > nyq * 0.995) f = nyq * 0.995;
        if (q < 0.025f) q = 0.025f;

        double g = std::tan(kPi * f / sampleRate);
        double k = 1.0 / double(q);
        const double A = std::pow(10.0, double(gainDb) / 40.0);

        SvfCoeffs c;
        switch (type) {
            case FilterType::LowPass:  c.m0 = 0.f; c.m1 = 0.f; c.m2 = 1.f; break;
            case FilterType::HighPass: c.m0 = 1.f; c.m1 = float(-k); c.m2 = -1.f; break;
            case FilterType::BandPass: c.m0 = 0.f; c.m1 = 1.f; c.m2 = 0.f; break;   // unity peak gain needs *k: see bandPassUnity
            case FilterType::Notch:    c.m0 = 1.f; c.m1 = float(-k); c.m2 = 0.f; break;
            case FilterType::AllPass:  c.m0 = 1.f; c.m1 = float(-2.0 * k); c.m2 = 0.f; break;
            case FilterType::Bell:
                k = 1.0 / (double(q) * A);
                c.m0 = 1.f; c.m1 = float(k * (A * A - 1.0)); c.m2 = 0.f;
                break;
            case FilterType::LowShelf:
                g /= std::sqrt(A);
                c.m0 = 1.f; c.m1 = float(k * (A - 1.0)); c.m2 = float(A * A - 1.0);
                break;
            case FilterType::HighShelf:
                g *= std::sqrt(A);
                c.m0 = float(A * A); c.m1 = float(k * (1.0 - A) * A); c.m2 = float(1.0 - A * A);
                break;
        }
        const double a1 = 1.0 / (1.0 + g * (g + k));
        c.a1 = float(a1);
        c.a2 = float(g * a1);
        c.a3 = float(g * g * a1);
        if (type == FilterType::BandPass) c.m1 = float(k);   // peak gain 1 at centre
        return c;
    }
};

// Magnitude response of one SVF section at freqHz (exact: the trapezoidal SVF is the bilinear transform of the
// analog prototype m0 + m1*s/(s^2+ks+1) + m2/(s^2+ks+1), with s = j*tan(pi f / fs) / g). For drawing EQ curves.
inline double svfMagnitude(const SvfCoeffs& c, double freqHz, double sampleRate) noexcept {
    constexpr double kPi = 3.14159265358979323846;
    const double a1 = c.a1, g = c.a2 / (a1 > 0 ? a1 : 1e-12);
    const double k = (1.0 / a1 - 1.0 - g * g) / (g > 0 ? g : 1e-12);
    const double w = std::tan(kPi * std::fmin(freqHz, 0.4999 * sampleRate) / sampleRate) / g;   // s = j w
    // D = 1 - w^2 + j k w ; BP = j w / D ; LP = 1 / D
    const double dr = 1.0 - w * w, di = k * w, dd = dr * dr + di * di;
    const double lpR = dr / dd, lpI = -di / dd;
    const double bpR = (w * di) / dd, bpI = (w * dr) / dd;
    const double re = c.m0 + c.m1 * bpR + c.m2 * lpR, im = c.m1 * bpI + c.m2 * lpI;
    return std::sqrt(re * re + im * im);
}

// One channel of filter state.
class Svf {
public:
    void reset() noexcept { ic1_ = ic2_ = 0.f; }

    float process(float v0, const SvfCoeffs& c) noexcept {
        const float v3 = v0 - ic2_;
        const float v1 = c.a1 * ic1_ + c.a2 * v3;
        const float v2 = ic2_ + c.a2 * ic1_ + c.a3 * v3;
        ic1_ = flushDenormal(2.f * v1 - ic1_);
        ic2_ = flushDenormal(2.f * v2 - ic2_);
        return c.m0 * v0 + c.m1 * v1 + c.m2 * v2;
    }

    // Also returns the band-pass output, used by detectors (de-esser, dynamic EQ sidechains).
    float process(float v0, const SvfCoeffs& c, float& bandOut) noexcept {
        const float v3 = v0 - ic2_;
        const float v1 = c.a1 * ic1_ + c.a2 * v3;
        const float v2 = ic2_ + c.a2 * ic1_ + c.a3 * v3;
        ic1_ = flushDenormal(2.f * v1 - ic1_);
        ic2_ = flushDenormal(2.f * v2 - ic2_);
        bandOut = v1;
        return c.m0 * v0 + c.m1 * v1 + c.m2 * v2;
    }

private:
    float ic1_ = 0.f, ic2_ = 0.f;
};

// Butterworth high-/low-pass of order 2, 4, 6 or 8 (12/24/36/48 dB per octave) built from
// cascaded SVF sections with the standard Butterworth pole Qs. -3 dB at the corner for every order.
class ButterworthCascade {
public:
    static constexpr int kMaxSections = 4;

    void setup(bool highPass, int order, double sampleRate, float freqHz) noexcept {
        static constexpr float kQ[4][4] = {
            { 0.70710678f, 0, 0, 0 },
            { 0.54119610f, 1.30656296f, 0, 0 },
            { 0.51763809f, 0.70710678f, 1.93185165f, 0 },
            { 0.50979558f, 0.60134489f, 0.89997622f, 2.56291545f },
        };
        int idx = order / 2 - 1;
        if (idx < 0) idx = 0;
        if (idx > 3) idx = 3;
        sections_ = idx + 1;
        for (int s = 0; s < sections_; ++s)
            coeffs_[s] = SvfCoeffs::make(highPass ? FilterType::HighPass : FilterType::LowPass,
                                         sampleRate, freqHz, kQ[idx][s]);
    }

    void reset() noexcept { for (auto& f : state_) f.reset(); }

    float process(float x) noexcept {
        for (int s = 0; s < sections_; ++s) x = state_[s].process(x, coeffs_[s]);
        return x;
    }

    int sections() const noexcept { return sections_; }

    double magnitude(double freqHz, double sampleRate) const noexcept {
        double m = 1.0;
        for (int s = 0; s < sections_; ++s) m *= svfMagnitude(coeffs_[s], freqHz, sampleRate);
        return m;
    }

private:
    SvfCoeffs coeffs_[kMaxSections];
    Svf state_[kMaxSections];
    int sections_ = 1;
};

} // namespace lyricore::dsp
