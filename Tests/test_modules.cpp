// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Behaviour tests for each Phase 2 module: does every control do what its label says?
#include <cstddef>
#include "TestHarness.h"
#include "TestSignals.h"

#include "lyricore/dsp/Decibels.h"

using namespace lyricore;
using namespace lyricore::params;
using namespace lyrtest;

namespace {
constexpr double SR = 44100.0;

// Steady-state gain (dB) of a module at one frequency.
double moduleGainDb(engine::Module& m, engine::ParamCache& c, double f, float amp = 0.1f) {
    m.prepare({ SR, engine::kControlBlock });
    m.applyDiscrete(c);
    const auto in = sine(f, SR, int(SR * 0.6), amp);
    const auto out = runModule(m, c, in);
    const int skip = int(SR * 0.3);
    return rmsDb(out.data() + skip, int(out.size()) - skip) - rmsDb(in.data() + skip, int(in.size()) - skip);
}
} // namespace

TEST(eq_bands_and_filters) {
    modules::SubtractiveEq eq;
    auto c = defaultCache();
    c.v[EqHpfFreq] = 20.f;
    c.v[EqB2Type] = 0; c.v[EqB2Freq] = 1000.f; c.v[EqB2Gain] = 6.f; c.v[EqB2Q] = 1.f;
    CHECK_NEAR(moduleGainDb(eq, c, 1000.0), 6.0, 0.15);
    CHECK_NEAR(moduleGainDb(eq, c, 10000.0), 0.0, 0.3);   // band 4 high shelf at 0 dB

    c.v[EqB2Gain] = 0.f;
    c.v[EqB4Gain] = 5.f;                                    // band 4 default: high shelf 10 kHz
    CHECK_NEAR(moduleGainDb(eq, c, 18000.0), 5.0, 0.4);
    c.v[EqB4Gain] = 0.f;

    c.v[EqHpfFreq] = 200.f; c.v[EqHpfSlope] = 1;           // 24 dB/oct
    CHECK_NEAR(moduleGainDb(eq, c, 100.0), -24.1, 0.5);
    c.v[EqLpfFreq] = 5000.f; c.v[EqLpfSlope] = 0;          // 12 dB/oct
    CHECK_NEAR(moduleGainDb(eq, c, 5000.0), -3.0, 0.3);

    c.v[EqLpfFreq] = 20000.f;                              // at maximum the LPF is fully out
    CHECK_NEAR(moduleGainDb(eq, c, 19000.0), 0.0, 0.1);

    c.v[EqB3Type] = 3; c.v[EqB3Freq] = 3000.f; c.v[EqB3Q] = 4.f;   // notch
    CHECK(moduleGainDb(eq, c, 3000.0) < -30.0);

    c.v[EqB3Type] = 0; c.amount = 0.5f; c.v[EqB2Gain] = 6.f;      // Vocal Amount scales band gains
    CHECK_NEAR(moduleGainDb(eq, c, 1000.0), 3.0, 0.15);
}

TEST(dynamic_eq_acts_only_when_loud) {
    modules::DynamicEq deq;
    auto c = defaultCache();
    c.v[DeqB1Freq] = 300.f; c.v[DeqB1Thresh] = -30.f; c.v[DeqB1Range] = -6.f;
    c.v[DeqB2Range] = 0.f;
    CHECK_NEAR(moduleGainDb(deq, c, 300.0, dsp::dbToGain(-50.f)), 0.0, 0.1);
    CHECK_NEAR(moduleGainDb(deq, c, 300.0, dsp::dbToGain(-6.f)), -6.0, 0.6);
    CHECK_NEAR(moduleGainDb(deq, c, 3000.0, dsp::dbToGain(-6.f)), 0.0, 0.5);   // other frequencies untouched
    c.v[DeqB1Range] = 4.f;                                                    // positive range = dynamic boost
    CHECK_NEAR(moduleGainDb(deq, c, 300.0, dsp::dbToGain(-6.f)), 4.0, 0.6);
}

TEST(de_esser_targets_sibilance) {
    modules::DeEsser ds;
    auto c = defaultCache();
    const float loud = dsp::dbToGain(-8.f);
    const double sib = moduleGainDb(ds, c, 7500.0, loud);
    const double body = moduleGainDb(ds, c, 800.0, loud);
    CHECK(sib < -4.0);
    CHECK(std::fabs(body) < 0.3);
    std::printf("    7.5 kHz at -8 dBFS: %.1f dB, 800 Hz: %.2f dB\n", sib, body);
    CHECK(moduleGainDb(ds, c, 7500.0, dsp::dbToGain(-50.f)) > -0.3);   // quiet sibilance left alone

    c.v[DssListen] = 1;   // listen low band: only the 4.5 kHz region passes
    CHECK(moduleGainDb(ds, c, 4500.0) > -0.5);
    CHECK(moduleGainDb(ds, c, 500.0) < -18.0);
}

TEST(fet_static_curve_and_meter) {
    modules::Compression comp;
    auto c = defaultCache();
    c.v[OptoEnable] = 0.f;
    c.v[FetAmount] = 50.f;                  // threshold -40 * 0.5^0.7 = -24.6 dBFS
    c.v[FetRelease] = 50.f;
    comp.prepare({ SR, engine::kControlBlock });
    comp.applyDiscrete(c);
    const auto in = sine(1000.0, SR, int(SR * 0.5), dsp::dbToGain(-6.f));
    std::vector<float> L = in, R = in;
    float gr = 0.f;
    for (size_t pos = 0; pos < in.size(); pos += 32) {
        const int n = int(std::min<size_t>(32, in.size() - pos));
        comp.update(c);
        comp.process(L.data() + pos, R.data() + pos, n);
        gr = comp.fetGr();
    }
    const float expected = dsp::compressorGain(-6.f, -40.f * std::pow(0.5f, 0.7f), 4.f, 6.f);   // about -14 dB
    std::printf("    FET GR at -6 dBFS: %.2f dB (static curve %.2f dB)\n", gr, expected);
    CHECK_NEAR(gr, expected, 1.0);
}

TEST(opto_release_is_two_stage) {
    modules::Compression comp;
    auto c = defaultCache();
    c.v[FetEnable] = 0.f;
    c.v[OptoAmount] = 80.f;
    comp.prepare({ SR, engine::kControlBlock });
    comp.applyDiscrete(c);
    std::vector<float> L(32), R(32);
    auto step = [&](float amp, int blocks) {
        float gr = 0.f;
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < 32; ++i) L[size_t(i)] = R[size_t(i)] = amp * float(std::sin(i * 0.3));
            comp.update(c);
            comp.process(L.data(), R.data(), 32);
            gr = comp.optoGr();
        }
        return gr;
    };
    const float full = step(0.5f, int(SR / 32));                 // 1 s of loud signal
    const float after100 = step(0.f, int(0.1 * SR / 32));
    const float after3s = step(0.f, int(2.9 * SR / 32));
    std::printf("    opto GR: loaded %.1f dB, +100 ms %.1f dB, +3 s %.1f dB\n", full, after100, after3s);
    CHECK(full < -6.f);
    CHECK(after100 / full < 0.8f);    // fast first stage
    CHECK(after100 / full > 0.3f);    // ...but not all of it
    CHECK(after3s / full < 0.35f);    // slow second stage keeps recovering
}

TEST(compression_parallel_routing_differs) {
    auto c = defaultCache();
    c.v[FetAmount] = 70.f; c.v[OptoAmount] = 70.f;
    const auto in = sine(500.0, SR, int(SR * 0.5), 0.5f);
    modules::Compression serial, parallel;
    serial.prepare({ SR, engine::kControlBlock });
    serial.applyDiscrete(c);
    const auto s = runModule(serial, c, in);
    c.v[CompRouting] = 1;
    parallel.prepare({ SR, engine::kControlBlock });
    parallel.applyDiscrete(c);
    const auto p = runModule(parallel, c, in);
    const int skip = int(SR * 0.3), n = int(in.size()) - skip;
    std::printf("    serial %.2f dB, parallel %.2f dB (RMS)\n", rmsDb(s.data() + skip, n), rmsDb(p.data() + skip, n));
    CHECK(std::fabs(rmsDb(s.data() + skip, n) - rmsDb(p.data() + skip, n)) > 0.5);
}

TEST(saturation_auto_gain_and_harmonics) {
    for (int type = 0; type < 6; ++type) {
        modules::Saturation sat;
        auto c = defaultCache();
        c.tracking = false;
        c.v[SatType] = float(type);
        c.v[SatDrive] = 18.f;
        c.v[SatHarmonics] = 0.f;
        sat.prepare({ SR, engine::kControlBlock });
        sat.selectOversampling(c);
        sat.applyDiscrete(c);
        const auto in = sine(200.0, SR, int(SR * 2.0), dsp::dbToGain(-12.f));
        const auto out = runModule(sat, c, in);
        const int skip = int(SR * 1.5), n = int(in.size()) - skip;
        const double dGain = rmsDb(out.data() + skip, n) - rmsDb(in.data() + skip, n);
        const double h2 = toneAmp(out.data() + skip, n, 400.0, SR), h3 = toneAmp(out.data() + skip, n, 600.0, SR);
        const double fund = toneAmp(out.data() + skip, n, 200.0, SR);
        const double thd = 20 * std::log10(std::sqrt(h2 * h2 + h3 * h3) / fund);
        std::printf("    %-8s level %+.2f dB, H2+H3 %.1f dB\n", kParams[SatType].choices[type], dGain, thd);
        CHECK_MSG(std::fabs(dGain) < 1.5, "auto gain off target");
        CHECK_MSG(thd > -60.0, "18 dB of drive must add audible harmonics");
    }
    // Drive at 0 dB on the tape curve is close to clean
    modules::Saturation sat;
    auto c = defaultCache();
    c.v[SatType] = 1; c.v[SatDrive] = 0.f; c.v[SatHarmonics] = 0.f;
    sat.prepare({ SR, engine::kControlBlock });
    sat.selectOversampling(c);
    sat.applyDiscrete(c);
    const auto out = runModule(sat, c, sine(200.0, SR, int(SR), dsp::dbToGain(-24.f)));
    const int skip = int(SR * 0.5);
    const double h3 = toneAmp(out.data() + skip, int(SR) - skip, 600.0, SR) / toneAmp(out.data() + skip, int(SR) - skip, 200.0, SR);
    CHECK(20 * std::log10(h3) < -45.0);
}

TEST(saturation_oversampling_cuts_aliasing) {
    auto aliasDb = [](int os) {
        modules::Saturation sat;
        auto c = defaultCache();
        c.tracking = false;
        c.v[SatType] = 5; c.v[SatDrive] = 20.f; c.v[SatHarmonics] = 0.f; c.v[SatAutoGain] = 0.f;
        c.v[Oversample] = float(os);
        sat.prepare({ SR, engine::kControlBlock });
        sat.selectOversampling(c);
        sat.applyDiscrete(c);
        const auto out = runModule(sat, c, sine(7000.0, SR, 32768, 0.5f));
        // 5th harmonic (35 kHz) folds to 9.1 kHz without oversampling
        return 20 * std::log10(toneAmp(out.data() + 4096, 32768 - 4096, 9100.0, SR) + 1e-12);
    };
    const double off = aliasDb(1), x4 = aliasDb(3);
    std::printf("    alias at 9.1 kHz: off %.1f dB, 4x %.1f dB\n", off, x4);
    CHECK(x4 < off - 20.0);
}

TEST(body_shaper_macros_move_their_bands) {
    struct Case { ParamId p; double f; double sign; };
    for (const Case& k : { Case{ BodyThickness, 220.0, 1 }, Case{ BodyChest, 150.0, 1 }, Case{ BodyWarmth, 300.0, 1 },
                           Case{ BodyWarmth, 12000.0, -1 }, Case{ BodyPresence, 3500.0, 1 }, Case{ BodyAir, 16000.0, 1 },
                           Case{ BodyClarity, 450.0, -1 }, Case{ BodyBrightness, 9000.0, 1 } }) {
        modules::BodyShaper b;
        auto c = defaultCache();
        c.v[k.p] = 100.f;
        const double g = moduleGainDb(b, c, k.f);
        CHECK_MSG(g * k.sign > 1.5, std::string(kParams[k.p].name) + " at " + std::to_string(int(k.f)) + " Hz: " + std::to_string(g));
        modules::BodyShaper flat;
        auto c0 = defaultCache();
        CHECK_NEAR(moduleGainDb(flat, c0, k.f), 0.0, 0.01);   // all at 0 = exactly flat
    }
    // Density lifts quiet passages, leaves loud ones
    modules::BodyShaper d;
    auto c = defaultCache();
    c.v[BodyDensity] = 100.f;
    CHECK(moduleGainDb(d, c, 1000.0, dsp::dbToGain(-40.f)) > 4.0);
    CHECK(std::fabs(moduleGainDb(d, c, 1000.0, dsp::dbToGain(-10.f))) < 0.2);
}

TEST(parallel_bus_adds_dense_signal) {
    modules::ParallelBus p;
    auto c = defaultCache();
    c.v[ParBlend] = 50.f;
    p.applyDiscrete(c);
    const double g = moduleGainDb(p, c, 1000.0, 0.3f);
    std::printf("    parallel bus at 50%%: %+.2f dB\n", g);
    CHECK(g > 1.0 && g < 6.5);
}

TEST(delay_timing_sync_and_pingpong) {
    auto e = bareEngine();
    auto& p = e->params();
    p.set(StEnable, 0.f);
    p.set(DlyEnable, 1.f); p.set(DlySync, 0.f); p.set(DlyTime, 250.f); p.set(DlyFeedback, 0.f);
    p.set(DlyMix, 100.f); p.set(DlyHpf, 20.f); p.set(DlyLpf, 20000.f); p.set(DlyMode, 1); p.set(DlyWidth, 0.f);
    p.set(Mix, 100.f);
    e->prepare(SR, 512);
    std::vector<float> in(size_t(SR), 0.f), L, R;
    in[2000] = 0.5f;
    run(*e, in, L, R, 128);
    const int lat = e->latencySamples();
    int best = 0;
    for (int i = 2000 + lat + 1000; i < int(SR); ++i) if (std::fabs(L[size_t(i)]) > std::fabs(L[size_t(best)])) best = i;
    const double ms = (best - 2000 - lat) * 1000.0 / SR;
    std::printf("    first repeat at %.2f ms (set 250 ms)\n", ms);
    CHECK_NEAR(ms, 250.0, 0.1);

    // tempo sync: 1/8 at 120 BPM = 250 ms; 1/4D at 100 BPM = 900 ms
    auto e2 = bareEngine();
    auto& p2 = e2->params();
    p2.set(StEnable, 0.f);
    p2.set(DlyEnable, 1.f); p2.set(DlySync, 1.f); p2.set(DlyDivision, 9); p2.set(DlyFeedback, 0.f); p2.set(DlyMix, 100.f);
    p2.set(DlyHpf, 20.f); p2.set(DlyLpf, 20000.f); p2.set(DlyWidth, 0.f);
    e2->setTempo(100.0);
    e2->prepare(SR, 512);
    std::vector<float> in2(size_t(SR * 1.5), 0.f);
    in2[2000] = 0.5f;
    run(*e2, in2, L, R, 128);
    const int lat2 = e2->latencySamples();
    best = 2000 + lat2 + 100;
    for (int i = best; i < int(in2.size()); ++i) if (std::fabs(L[size_t(i)]) > std::fabs(L[size_t(best)])) best = i;
    CHECK_NEAR((best - 2000 - lat2) * 1000.0 / SR, 900.0, 0.1);

    // ping-pong: first repeat left, second right
    auto e3 = bareEngine();
    auto& p3 = e3->params();
    p3.set(StEnable, 0.f);
    p3.set(DlyEnable, 1.f); p3.set(DlySync, 0.f); p3.set(DlyTime, 100.f); p3.set(DlyMode, 2); p3.set(DlyFeedback, 60.f);
    p3.set(DlyMix, 100.f); p3.set(DlyHpf, 20.f); p3.set(DlyLpf, 20000.f); p3.set(Mix, 100.f);
    e3->prepare(SR, 512);
    std::vector<float> in3(size_t(SR * 0.5), 0.f);
    in3[1000] = 0.5f;
    run(*e3, in3, L, R, 64);
    const int lat3 = e3->latencySamples();
    const size_t r1 = size_t(1000 + lat3 + int(0.1 * SR)), r2 = size_t(1000 + lat3 + int(0.2 * SR));
    auto win = [&](const std::vector<float>& v, size_t at) { return peakAbs(v.data() + at - 4, 9); };
    CHECK(win(L, r1) > 4 * win(R, r1));
    CHECK(win(R, r2) > 4 * win(L, r2));
}

TEST(reverb_decay_matches_setting) {
    for (int type : { 1, 2 }) {   // plate, hall
        auto e = bareEngine();
        auto& p = e->params();
        p.set(StEnable, 0.f);
        p.set(RevEnable, 1.f); p.set(RevType, float(type)); p.set(RevDecay, 2.f); p.set(RevPredelay, 0.f);
        p.set(RevMix, 100.f); p.set(RevLowCut, 20.f); p.set(RevHighCut, 20000.f); p.set(RevDamping, 0.f);
        e->prepare(SR, 512);
        // reverb is a send: measure it alone by muting the dry vocal path through global mix = 100 and an impulse
        std::vector<float> in(size_t(SR * 5), 0.f), L, R;
        in[1000] = 0.5f;
        run(*e, in, L, R, 256);
        // Schroeder backward integration of energy (L+R), fit -5..-25 dB
        std::vector<double> edc(L.size());
        double acc = 0;
        for (size_t i = L.size(); i-- > 0;) { acc += double(L[i]) * L[i] + double(R[i]) * R[i]; edc[i] = acc; }
        const size_t start = size_t(1000 + e->latencySamples() + 50);
        auto t = [&](double db) { for (size_t i = start; i < edc.size(); ++i) if (10 * std::log10(edc[i] / edc[start]) < db) return double(i); return 0.0; };
        const double rt60 = (t(-25) - t(-5)) / SR * 3.0;
        // correlation of the tails
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = start + size_t(0.2 * SR); i < start + size_t(1.2 * SR); ++i) { lr += double(L[i]) * R[i]; ll += double(L[i]) * L[i]; rr += double(R[i]) * R[i]; }
        const double corr = lr / std::sqrt(ll * rr);
        std::printf("    %s: RT60 %.2f s (set 2.00 s), L/R correlation %.2f\n", kParams[RevType].choices[type], rt60, corr);
        CHECK(rt60 > 1.5 && rt60 < 2.5);
        CHECK(std::fabs(corr) < 0.5);
    }
}

TEST(reverb_stable_at_extremes) {
    auto e = bareEngine();
    auto& p = e->params();
    p.set(RevEnable, 1.f); p.set(RevType, 6.f); p.set(RevDecay, 12.f); p.set(RevShimmer, 100.f); p.set(RevMix, 100.f);
    p.set(RevDamping, 0.f);
    e->prepare(SR, 512);
    const auto in = noise(int(SR * 2), 0.5f);
    std::vector<float> pad(in);
    pad.resize(size_t(SR * 12), 0.f);
    std::vector<float> L, R;
    run(*e, pad, L, R, 512);
    bool finite = true;
    for (float v : L) if (!std::isfinite(v)) finite = false;
    const double tailPeak = peakAbs(L.data() + size_t(SR * 10), int(SR * 2));
    std::printf("    shimmer, 12 s decay: overall peak %.2f, tail peak %.3f\n", peakAbs(L.data(), int(L.size())), tailPeak);
    CHECK(finite);
    CHECK(peakAbs(L.data(), int(L.size())) < 8.0);
}

TEST(smart_ducking_lowers_fx_while_singing) {
    auto measure = [](bool duck) {
        auto e = bareEngine();
        auto& p = e->params();
        p.set(StEnable, 0.f);
        p.set(DlyEnable, 1.f); p.set(DlySync, 0.f); p.set(DlyTime, 200.f); p.set(DlyFeedback, 70.f); p.set(DlyMix, 50.f);
        p.set(DlyDuck, 100.f);
        p.set(DuckEnable, duck ? 1.f : 0.f);
        p.set(DuckRelease, 200.f);
        e->prepare(SR, 512);
        // 1 s of "vocal", then 1 s of silence
        auto in = sine(300.0, SR, int(SR * 2), 0.3f);
        for (size_t i = size_t(SR); i < in.size(); ++i) in[i] = 0.f;
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        // wet level during the phrase = output minus dry; measure the gap after the phrase directly
        const double tail = rmsDb(L.data() + size_t(SR * 1.5), int(SR * 0.4));
        return tail;
    };
    // The tail after the phrase swells back in both cases; ducking must not kill it.
    const double withDuck = measure(true), without = measure(false);
    std::printf("    delay tail between phrases: ducked %.1f dB, unducked %.1f dB\n", withDuck, without);
    CHECK(withDuck > without - 6.0);

    // While the vocal plays, the ducked delay is much quieter.
    auto during = [](bool duck) {
        auto e = bareEngine();
        auto& p = e->params();
        p.set(StEnable, 0.f);
        p.set(DlyEnable, 1.f); p.set(DlySync, 0.f); p.set(DlyTime, 300.f); p.set(DlyFeedback, 0.f); p.set(DlyMix, 100.f);
        p.set(DlyDuck, 100.f); p.set(DuckEnable, duck ? 1.f : 0.f); p.set(Mix, 100.f);
        e->prepare(SR, 512);
        const auto in = sine(300.0, SR, int(SR * 1.5), 0.3f);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        // output = dry + wet; wet = output - delayed dry
        const int lat = e->latencySamples();
        std::vector<float> wet(size_t(SR * 0.5));
        for (size_t i = 0; i < wet.size(); ++i) { const size_t k = size_t(SR) + i; wet[i] = L[k] - in[k - size_t(lat)]; }
        return rmsDb(wet.data(), int(wet.size()));
    };
    const double d1 = during(true), d0 = during(false);
    std::printf("    delay level while singing: ducked %.1f dB, unducked %.1f dB\n", d1, d0);
    CHECK(d1 < d0 - 15.0);
}

TEST(stereo_spread_is_mono_compatible) {
    auto runStereo = [](float spread, float width, bool monoCheck, std::vector<float>& L, std::vector<float>& R) {
        auto e = bareEngine();
        auto& p = e->params();
        p.set(RevEnable, 1.f); p.set(RevMix, 30.f);
        p.set(StSpread, spread); p.set(StWidth, width); p.set(StMonoCheck, monoCheck ? 1.f : 0.f);
        p.set(StCenter, 0.f);
        e->prepare(SR, 512);
        run(*e, noise(int(SR), 0.2f), L, R, 256);
    };
    std::vector<float> L0, R0, L1, R1;
    runStereo(0.f, 100.f, false, L0, R0);
    runStereo(100.f, 200.f, false, L1, R1);
    double diff = 0, side = 0;
    for (size_t i = 0; i < L0.size(); ++i) {
        diff = std::fmax(diff, std::fabs(double(L0[i] + R0[i]) - double(L1[i] + R1[i])));
        side += double(L1[i] - R1[i]) * (L1[i] - R1[i]);
    }
    std::printf("    max change of L+R with spread 100%% and width 200%%: %.2e\n", diff);
    CHECK(diff < 1e-4);
    CHECK(side > 1.0);   // ...while it really is wider

    runStereo(100.f, 200.f, true, L1, R1);
    double m = 0;
    for (size_t i = size_t(SR * 0.1); i < L1.size(); ++i) m = std::fmax(m, std::fabs(double(L1[i] - R1[i])));
    CHECK(m < 1e-5);   // mono check
}

TEST(limiter_holds_ceiling) {
    for (bool tracking : { false, true }) {
        auto e = bareEngine();
        auto& p = e->params();
        p.set(OutLimiter, 1.f); p.set(OutCeiling, -1.f); p.set(InputGain, 18.f);
        p.set(Mode, tracking ? 0.f : 1.f);
        e->prepare(SR, 512);
        std::vector<float> in = noise(int(SR * 2), 0.5f, 7);
        const auto s = sine(9000.0, SR, int(SR * 2), 0.5f);
        for (size_t i = 0; i < in.size(); ++i) in[i] = 0.5f * in[i] + s[i];
        std::vector<float> L, R;
        run(*e, in, L, R, 128);
        const double ceil = dsp::dbToGain(-1.f);
        const double samplePeak = peakAbs(L.data(), int(L.size()));
        // inter-sample peak estimate with a 4x oversampler
        dsp::Oversampler os;
        os.prepare(1, 512, 4, dsp::Oversampler::Quality::HighQuality);
        double tp = 0;
        for (size_t pos = 0; pos + 512 <= L.size(); pos += 512) {
            const float* ip[1] = { L.data() + pos };
            float* const* up = os.upsample(ip, 1, 512);
            tp = std::fmax(tp, peakAbs(up[0], 2048));
        }
        std::printf("    %s: sample peak %.2f dBFS, true peak %.2f dBFS (ceiling -1.00), GR %.1f dB\n",
                    tracking ? "Tracking" : "Mix     ", dsp::gainToDb(float(samplePeak)), dsp::gainToDb(float(tp)),
                    e->meters().limiter.read());
        CHECK(samplePeak <= ceil + 1e-6);
        if (!tracking) CHECK(dsp::gainToDb(float(tp)) < -1.f + 0.3f);
        CHECK(e->meters().limiter.read() < -6.f);
    }
}
