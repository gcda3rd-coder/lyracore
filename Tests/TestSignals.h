// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Signal helpers for module and engine tests.
#pragma once

#include <cstddef>
#include "lyricore/engine/Engine.h"

#include <cmath>
#include <memory>
#include <vector>

namespace lyrtest {

constexpr double kPi = 3.14159265358979323846;

inline std::vector<float> sine(double freq, double sr, int n, float amp) {
    std::vector<float> v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) v[size_t(i)] = amp * float(std::sin(2 * kPi * freq * i / sr));
    return v;
}

inline std::vector<float> noise(int n, float amp, unsigned seed = 1) {
    std::vector<float> v(static_cast<size_t>(n));
    for (auto& s : v) { seed = seed * 1664525u + 1013904223u; s = amp * (float(seed >> 8) / float(1 << 24) * 2.f - 1.f); }
    return v;
}

inline double rmsDb(const float* x, int n) {
    double s = 0;
    for (int i = 0; i < n; ++i) s += double(x[i]) * x[i];
    return 10 * std::log10(s / n + 1e-30);
}

inline double peakAbs(const float* x, int n) {
    double p = 0;
    for (int i = 0; i < n; ++i) p = std::fmax(p, std::fabs(double(x[i])));
    return p;
}

// Amplitude of one frequency (Hann-windowed single DFT bin).
inline double toneAmp(const float* x, int n, double f, double sr) {
    double re = 0, im = 0, ws = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (n - 1));
        re += w * x[i] * std::cos(2 * kPi * f * i / sr);
        im -= w * x[i] * std::sin(2 * kPi * f * i / sr);
        ws += w;
    }
    return 2 * std::sqrt(re * re + im * im) / ws;
}

// An engine with every module off, so a test can switch on just what it examines.
inline std::unique_ptr<lyricore::engine::Engine> bareEngine(double sr = 44100.0, int maxBlock = 512) {
    using namespace lyricore::params;
    auto e = std::make_unique<lyricore::engine::Engine>();
    auto& p = e->params();
    for (ParamId id : { EqEnable, DssEnable, FetEnable, OptoEnable, SatEnable, BodyEnable, OutLimiter, DuckEnable })
        p.set(id, 0.f);
    e->prepare(sr, maxBlock);
    return e;
}

// Runs a mono signal through the engine as dual mono, in blocks; returns L and R.
inline void run(lyricore::engine::Engine& e, const std::vector<float>& in, std::vector<float>& L, std::vector<float>& R,
                int block = 256) {
    L = in;
    R = in;
    for (size_t pos = 0; pos < in.size(); pos += size_t(block)) {
        const int n = int(std::min<size_t>(size_t(block), in.size() - pos));
        float* io[2] = { L.data() + pos, R.data() + pos };
        e.process(io, 2, n);
    }
}

// A ParamCache holding every default value, for driving a module directly.
inline lyricore::engine::ParamCache defaultCache(double sr = 44100.0) {
    lyricore::engine::ParamCache c;
    for (int p = 0; p < lyricore::params::kNumParams; ++p) c.v[p] = lyricore::params::kParams[p].defaultValue;
    c.amount = 1.f;
    c.sampleRate = sr;
    return c;
}

// Runs a module over a mono signal (dual mono) in control-rate blocks.
inline std::vector<float> runModule(lyricore::engine::Module& m, lyricore::engine::ParamCache& c,
                                    const std::vector<float>& in) {
    using lyricore::engine::kControlBlock;
    std::vector<float> L = in, R = in;
    for (size_t pos = 0; pos < in.size(); pos += kControlBlock) {
        const int n = int(std::min<size_t>(kControlBlock, in.size() - pos));
        m.update(c);
        m.process(L.data() + pos, R.data() + pos, n);
    }
    return L;
}

} // namespace lyrtest
