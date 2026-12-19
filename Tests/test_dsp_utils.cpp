// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Tests for smoothing, denormal handling, filters and metering.
#include "TestHarness.h"
#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Denormals.h"
#include "lyricore/dsp/Meters.h"
#include "lyricore/dsp/Smoothing.h"
#include "lyricore/dsp/Svf.h"

#include <cfloat>
#include <cmath>
#include <vector>

using namespace lyricore::dsp;

namespace {
constexpr double kPi = 3.14159265358979323846;

// Steady-state gain (dB) of a mono processor at a frequency, measured with a sine.
template <typename Fn>
double measureGainDb(Fn&& process, double sr, double freq) {
    const int settle = int(sr * 0.25), measure = int(sr * 0.25);
    double inSq = 0, outSq = 0;
    for (int i = 0; i < settle + measure; ++i) {
        const float x = float(std::sin(2 * kPi * freq * i / sr));
        const float y = process(x);
        if (i >= settle) { inSq += double(x) * x; outSq += double(y) * y; }
    }
    return 10.0 * std::log10(outSq / inSq);
}
} // namespace

TEST(decibels) {
    CHECK_NEAR(dbToGain(0.f), 1.0, 1e-7);
    CHECK_NEAR(dbToGain(-6.0206f), 0.5, 1e-4);
    CHECK_NEAR(gainToDb(2.f), 6.0206, 1e-3);
    CHECK_NEAR(gainToDb(0.f), kMinusInfDb, 0.0);
    CHECK_NEAR(dbToGain(-200.f), 0.0, 0.0);
}

TEST(linear_smoother_ramps_exactly) {
    LinearSmoother s;
    s.prepare(48000.0, 10.f);         // 480 samples
    s.setImmediate(0.f);
    s.setTarget(1.f);
    float prev = 0.f;
    bool monotonic = true, overshoot = false;
    int n = 0;
    while (s.isSmoothing()) {
        const float v = s.next();
        if (v < prev) monotonic = false;
        if (v > 1.f) overshoot = true;
        prev = v;
        ++n;
    }
    CHECK(n == 480);
    CHECK(monotonic);
    CHECK(!overshoot);
    CHECK(s.current() == 1.f);        // lands exactly on target

    s.setTarget(0.f);
    s.skip(240);
    CHECK_NEAR(s.current(), 0.5, 1e-5);
    s.skip(10000);
    CHECK(s.current() == 0.f && !s.isSmoothing());

    // sample-rate change mid-ramp keeps the current value (no jump)
    s.setTarget(1.f);
    s.skip(100);
    const float before = s.current();
    s.prepare(96000.0, 10.f);
    CHECK_NEAR(s.next(), before, 1.f / 480.f + 1e-6);
}

TEST(gain_smoother_is_db_linear) {
    GainSmoother g;
    g.prepare(48000.0, 20.f);         // 960 samples
    g.setImmediate(dbToGain(-24.f));
    g.setTarget(1.f);
    for (int i = 0; i < 480; ++i) g.next();
    CHECK_NEAR(gainToDb(g.current()), -12.0, 0.05);   // halfway in time = halfway in dB
    for (int i = 0; i < 480; ++i) g.next();
    CHECK(g.current() == 1.f);
    g.setTarget(0.f);                 // to silence
    for (int i = 0; i < 960; ++i) g.next();
    CHECK(g.current() == 0.f);
}

TEST(one_pole_time_constant) {
    OnePoleSmoother s;
    s.prepare(44100.0, 100.f);
    s.setImmediate(0.f);
    float v = 0.f;
    for (int i = 0; i < 4410; ++i) v = s.process(1.f);
    CHECK_NEAR(v, 1.0 - std::exp(-1.0), 0.002);
}

TEST(denormals_flushed) {
    CHECK(flushDenormal(1e-20f) == 0.f);
    CHECK(flushDenormal(-1e-20f) == 0.f);
    CHECK(flushDenormal(1e-10f) == 1e-10f);
    CHECK(flushDenormal(0.5f) == 0.5f);
    CHECK(flushDenormal(FLT_MIN * 0.25f) == 0.f);
    {
        ScopedNoDenormals guard;
        volatile float tiny = FLT_MIN;
        volatile float r = tiny * 0.5f;    // would be subnormal
#if defined(__SSE__) || defined(__aarch64__) || (defined(__arm__) && defined(__ARM_FP))
        CHECK(r == 0.f);
#endif
        (void)r;
    }
    // A decaying feedback loop must reach exact zero, not linger in subnormal range.
    Svf f;
    const SvfCoeffs c = SvfCoeffs::make(FilterType::LowPass, 44100.0, 1000.f, 0.707f);
    f.process(1.f, c);
    float y = 1.f;
    for (int i = 0; i < 200000; ++i) y = f.process(0.f, c);
    CHECK(y == 0.f);
}

TEST(svf_bell_and_shelves_hit_their_gain) {
    for (double sr : { 44100.0, 48000.0, 96000.0 }) {
        for (float gain : { -12.f, -3.f, 6.f, 15.f }) {
            Svf f;
            const auto bell = SvfCoeffs::make(FilterType::Bell, sr, 1000.f, 1.f, gain);
            CHECK_NEAR(measureGainDb([&](float x) { return f.process(x, bell); }, sr, 1000.0), gain, 0.1);
            Svf f2;
            CHECK_NEAR(measureGainDb([&](float x) { return f2.process(x, bell); }, sr, 60.0), 0.0, 0.15);

            Svf ls;
            const auto lo = SvfCoeffs::make(FilterType::LowShelf, sr, 200.f, 0.707f, gain);
            CHECK_NEAR(measureGainDb([&](float x) { return ls.process(x, lo); }, sr, 20.0), gain, 0.15);
            CHECK_NEAR(measureGainDb([&](float x) { return ls.process(x, lo); }, sr, 200.0), gain * 0.5, 0.15);

            Svf hs;
            const auto hi = SvfCoeffs::make(FilterType::HighShelf, sr, 5000.f, 0.707f, gain);
            CHECK_NEAR(measureGainDb([&](float x) { return hs.process(x, hi); }, sr, 18000.0), gain, 0.35);
            CHECK_NEAR(measureGainDb([&](float x) { return hs.process(x, hi); }, sr, 5000.0), gain * 0.5, 0.15);
        }
    }
}

TEST(butterworth_slopes) {
    const double sr = 44100.0;
    for (int order : { 2, 4, 6, 8 }) {
        ButterworthCascade hp;
        hp.setup(true, order, sr, 200.f);
        CHECK_NEAR(measureGainDb([&](float x) { return hp.process(x); }, sr, 200.0), -3.01, 0.1);
        hp.reset();
        // one octave below the corner: Butterworth = -10*log10(1 + 2^(2*order))
        const double expected = -10.0 * std::log10(1.0 + std::pow(2.0, 2.0 * order));
        CHECK_NEAR(measureGainDb([&](float x) { return hp.process(x); }, sr, 100.0), expected, 0.3);
        hp.reset();
        CHECK_NEAR(measureGainDb([&](float x) { return hp.process(x); }, sr, 2000.0), 0.0, 0.05);

        ButterworthCascade lp;
        lp.setup(false, order, sr, 8000.f);
        CHECK_NEAR(measureGainDb([&](float x) { return lp.process(x); }, sr, 8000.0), -3.01, 0.15);
    }
}

TEST(svf_survives_per_sample_modulation) {
    // Sweep a resonant bell 50 Hz <-> 15 kHz every 10 ms with full-scale noise: must stay bounded.
    const double sr = 44100.0;
    Svf f;
    unsigned rng = 1;
    float peak = 0.f;
    bool finite = true;
    for (int i = 0; i < int(sr * 2); ++i) {
        const double ph = std::fmod(i / (sr * 0.01), 2.0);
        const float freq = float(50.0 * std::pow(300.0, ph < 1 ? ph : 2 - ph));
        const auto c = SvfCoeffs::make(FilterType::Bell, sr, freq, 8.f, 18.f);
        rng = rng * 1664525u + 1013904223u;
        const float x = float(rng >> 8) / float(1 << 24) * 2.f - 1.f;
        const float y = f.process(x, c);
        if (!std::isfinite(y)) finite = false;
        peak = std::fmax(peak, std::fabs(y));
    }
    CHECK(finite);
    CHECK(peak < 40.f);   // +18 dB bell on unit noise, with transient headroom
}

TEST(level_meter_readings) {
    const double sr = 48000.0;
    LevelMeter m;
    m.prepare(sr);
    std::vector<float> buf(512);
    const float* ch[1] = { buf.data() };
    int t = 0;
    for (int b = 0; b < 200; ++b) {
        for (auto& s : buf) s = float(0.5 * std::sin(2 * kPi * 1000.0 * (t++) / sr));
        lyrtest::AllocationGuard g;
        m.process(ch, 1, 512);
    }
    MeterReading r = m.read();
    CHECK_NEAR(r.peakDb, -6.02, 0.05);
    CHECK_NEAR(r.rmsDb, -9.03, 0.1);   // sine RMS = peak - 3.01 dB
    CHECK(!r.clipped);

    for (auto& s : buf) s = 1.0f;      // exactly 0 dBFS counts as a clip
    m.process(ch, 1, 512);
    r = m.read();
    CHECK(r.clipped && r.clipCount == 512);
    m.resetClip();
    CHECK(!m.read().clipped);

    // fall: 1 s of silence after a 0 dB peak -> 20 dB lower
    for (auto& s : buf) s = 0.f;
    const int blocks = int(sr / 512.0);
    for (int b = 0; b < blocks; ++b) m.process(ch, 1, 512);
    CHECK_NEAR(m.read().peakDb, -20.0 * (blocks * 512.0 / sr), 0.2);
    CHECK_NEAR(m.read().holdDb, 0.0, 0.01);   // still holding (1.5 s)
}

TEST(gain_reduction_meter) {
    GainReductionMeter gr;
    gr.prepare(48000.0);
    gr.pushBlock(-8.f, 480);
    CHECK_NEAR(gr.read(), -8.0, 1e-6);
    for (int i = 0; i < 10; ++i) gr.pushBlock(0.f, 480);   // 100 ms at 30 dB/s
    CHECK_NEAR(gr.read(), -5.0, 1e-4);
    for (int i = 0; i < 100; ++i) gr.pushBlock(0.f, 480);
    CHECK(gr.read() == 0.f);
}
