// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Phase 3: Auto Input, Vocal Rider, Cleanup (gate, hum, noise, room), De-Reverb, De-Harsher.
#include <cstddef>
#include "TestHarness.h"
#include "TestSignals.h"

#include "lyricore/dsp/Decibels.h"

using namespace lyricore;
using namespace lyricore::params;
using namespace lyrtest;

namespace {
constexpr double SR = 48000.0;

// A vocal-like test signal: harmonic "phrases" (1.2 s on, 0.6 s off) with a syllable-rate wobble.
std::vector<float> phrases(double seconds, float levelDb, float quietLevelDb = -200.f, unsigned seed = 5) {
    const int n = int(SR * seconds);
    std::vector<float> v(size_t(n), 0.f);
    const float amp = dsp::dbToGain(levelDb) * 0.7f;
    const auto nz = noise(n, 0.15f, seed);
    for (int i = 0; i < n; ++i) {
        const double t = i / SR, cyc = std::fmod(t, 1.8);
        if (cyc > 1.2) { v[size_t(i)] = quietLevelDb > -150 ? dsp::dbToGain(quietLevelDb) * nz[size_t(i)] : 0.f; continue; }
        const double env = std::sin(kPi * cyc / 1.2) * (0.75 + 0.25 * std::sin(2 * kPi * 4.0 * t));
        double s = 0;
        for (int h = 1; h <= 8; ++h) s += std::sin(2 * kPi * 180.0 * h * t) / h;
        v[size_t(i)] = float(amp * env * (s * 0.6 + nz[size_t(i)]));
    }
    // calibrate: make the RMS of the phrase parts equal levelDb
    double sq = 0; long c = 0;
    for (int i = 0; i < n; ++i) if (std::fmod(i / SR, 1.8) <= 1.2) { sq += double(v[size_t(i)]) * v[size_t(i)]; ++c; }
    const float k = float(dsp::dbToGain(levelDb) / std::sqrt(sq / double(c) + 1e-30));
    for (int i = 0; i < n; ++i) if (std::fmod(i / SR, 1.8) <= 1.2) v[size_t(i)] *= k;
    return v;
}

// RMS (dB) of the "on" parts of phrases() output, skipping the first `skip` seconds.
double phraseLevel(const std::vector<float>& x, double skip) {
    double s = 0; long c = 0;
    for (size_t i = size_t(skip * SR); i < x.size(); ++i) {
        const double cyc = std::fmod(i / SR, 1.8);
        if (cyc > 0.2 && cyc < 1.0) { s += double(x[i]) * x[i]; ++c; }
    }
    return 10 * std::log10(s / double(c) + 1e-30);
}

double wholePhraseLevel(const std::vector<float>& x, double skip) {
    double s = 0; long c = 0;
    for (size_t i = size_t(skip * SR); i < x.size(); ++i)
        if (std::fmod(i / SR, 1.8) <= 1.2) { s += double(x[i]) * x[i]; ++c; }
    return 10 * std::log10(s / double(c) + 1e-30);
}

double gapLevel(const std::vector<float>& x, double skip, int lat) {
    double s = 0; long c = 0;
    for (size_t i = size_t(skip * SR); i < x.size(); ++i) {
        const double cyc = std::fmod(double(long(i) - lat) / SR, 1.8);
        if (cyc > 1.35 && cyc < 1.75) { s += double(x[i]) * x[i]; ++c; }
    }
    return 10 * std::log10(s / double(c) + 1e-30);
}
} // namespace

TEST(auto_input_brings_quiet_vocal_to_target) {
    for (float recorded : { -50.f, -36.f, -10.f }) {
        auto e = bareEngine(SR);
        e->params().set(AutoInput, 1.f);
        e->prepare(SR, 512);
        const auto in = phrases(14.0, recorded, -85.f);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        const double out = wholePhraseLevel(L, 8.0), inLvl = wholePhraseLevel(in, 8.0);
        std::printf("    recorded %.0f dB: phrases %.1f dBFS in, %.1f dBFS after Auto Input (trim %+.1f dB)\n",
                    double(recorded), inLvl, out, double(e->autoInputDb()));
        CHECK_NEAR(out, -18.0, 2.5);
    }
    // Noise alone never counts as singing: no gain is applied to a silent room.
    auto e = bareEngine(SR);
    e->params().set(AutoInput, 1.f);
    e->prepare(SR, 512);
    std::vector<float> L, R;
    run(*e, noise(int(SR * 6), dsp::dbToGain(-80.f)), L, R, 256);
    CHECK_NEAR(e->autoInputDb(), 0.0, 0.01);
}

TEST(vocal_rider_evens_out_phrases) {
    // alternating loud (-10) and quiet (-26) phrases: 16 dB apart
    auto loud = phrases(16.2, -10.f), quiet = phrases(16.2, -26.f);
    std::vector<float> in(loud.size());
    for (size_t i = 0; i < in.size(); ++i) in[i] = (int(i / (SR * 1.8)) % 2) ? quiet[i] : loud[i];
    auto spread = [&](const std::vector<float>& x) {
        double a = 0, b = 0; long ca = 0, cb = 0;
        for (size_t i = size_t(3.6 * SR); i < x.size(); ++i) {
            const double cyc = std::fmod(i / SR, 1.8);
            if (cyc < 0.3 || cyc > 1.0) continue;
            if (int(i / (SR * 1.8)) % 2) { b += double(x[i]) * x[i]; ++cb; } else { a += double(x[i]) * x[i]; ++ca; }
        }
        return 10 * std::log10((a / ca) / (b / cb));
    };
    auto e = bareEngine(SR);
    auto& p = e->params();
    p.set(RiderEnable, 1.f); p.set(RiderRange, 12.f); p.set(RiderSpeed, 85.f);
    e->prepare(SR, 512);
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    std::printf("    loud/quiet phrase difference: %.1f dB in, %.1f dB after the rider (range 12 dB)\n", spread(in), spread(L));
    CHECK(spread(L) < spread(in) - 8.0);

    // Manual mode applies exactly the manual gain; Hold freezes the gain.
    auto m = bareEngine(SR);
    m->params().set(RiderEnable, 1.f); m->params().set(RiderMode, 2.f); m->params().set(RiderManual, -6.f);
    m->prepare(SR, 512);
    const auto tone = sine(1000.0, SR, int(SR * 2), 0.1f);
    run(*m, tone, L, R, 256);
    CHECK_NEAR(rmsDb(L.data() + size_t(SR), int(SR)) - rmsDb(tone.data() + size_t(SR), int(SR)), -6.0, 0.1);
}

TEST(cleanup_gate_and_hum) {
    // Gate: room noise at -60 dBFS between phrases is pushed down by the Gate Range.
    auto e = bareEngine(SR);
    auto& p = e->params();
    p.set(NrEnable, 1.f); p.set(NrAmount, 0.f); p.set(NrGateThresh, -45.f); p.set(NrGateRange, 20.f);
    e->prepare(SR, 512);
    const auto in = phrases(9.0, -18.f, -60.f);
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    const int lat = e->latencySamples();
    const double gapIn = gapLevel(in, 3.6, 0), gapOut = gapLevel(L, 3.6, lat);
    std::printf("    gate: gaps %.1f dB in, %.1f dB out; phrases %+.2f dB\n", gapIn, gapOut, phraseLevel(L, 3.6) - phraseLevel(in, 3.6));
    CHECK(gapOut < gapIn - 15.0);

    // Hum: 60 Hz and its harmonics removed, the voice band untouched.
    auto h = bareEngine(SR);
    h->params().set(NrEnable, 1.f); h->params().set(NrAmount, 0.f); h->params().set(NrGateRange, 0.f);
    h->params().set(NrHum, 2.f); h->params().set(NrHumAmount, 100.f);
    h->prepare(SR, 512);
    for (double f : { 60.0, 180.0, 1000.0 }) {
        h->reset();
        const auto t = sine(f, SR, int(SR * 1.5), 0.1f);
        run(*h, t, L, R, 256);
        const double g = rmsDb(L.data() + size_t(SR), int(SR * 0.5)) - rmsDb(t.data() + size_t(SR), int(SR * 0.5));
        std::printf("    hum removal at %4.0f Hz: %+.1f dB\n", f, g);
        if (f < 500) CHECK(g < -25.0); else CHECK(std::fabs(g) < 0.3);
    }
}

TEST(cleanup_noise_reduction_and_latency) {
    auto e = bareEngine(SR);
    auto& p = e->params();
    p.set(NrEnable, 1.f); p.set(NrAmount, 60.f); p.set(NrGateRange, 0.f);
    e->prepare(SR, 512);
    // latency includes the STFT only because noise reduction is on
    std::vector<float> imp(size_t(SR * 0.3), 0.f), L, R;
    imp[4000] = 0.05f;
    run(*e, imp, L, R, 256);
    int best = 4000;
    for (int i = 4000; i < int(L.size()); ++i) if (std::fabs(L[size_t(i)]) > std::fabs(L[size_t(best)])) best = i;
    std::printf("    latency with noise reduction (Mix): reported %d, measured %d samples (%.1f ms @ 48k)\n",
                e->latencySamples(), best - 4000, e->latencySamples() / 48.0);
    CHECK(best - 4000 == e->latencySamples());

    e->reset();
    // a steady "vocal" tone in steady hiss: hiss falls, the tone stays
    const int n = int(SR * 8);
    auto hiss = noise(n, dsp::dbToGain(-40.f) * 1.7f, 77);
    const auto tone = sine(440.0, SR, n, 0.1f);
    std::vector<float> in(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) in[size_t(i)] = hiss[size_t(i)] + ((i / int(SR)) % 2 ? tone[size_t(i)] : 0.f);
    run(*e, in, L, R, 256);
    const int lat = e->latencySamples();
    // hiss-only seconds are even ones; measure the 6th second (hiss only) and the 7th (tone + hiss)
    const double hissIn = rmsDb(in.data() + size_t(6.2 * SR), int(SR * 0.6));
    const double hissOut = rmsDb(L.data() + size_t(6.2 * SR) + size_t(lat), int(SR * 0.6));
    const double toneIn = toneAmp(in.data() + size_t(7.2 * SR), int(SR * 0.6), 440.0, SR);
    const double toneOut = toneAmp(L.data() + size_t(7.2 * SR) + size_t(lat), int(SR * 0.6), 440.0, SR);
    std::printf("    hiss: %.1f -> %.1f dBFS (%.1f dB less); 440 Hz tone %+.2f dB\n", hissIn, hissOut, hissIn - hissOut,
                20 * std::log10(toneOut / toneIn));
    CHECK(hissIn - hissOut > 10.0);
    CHECK(std::fabs(20 * std::log10(toneOut / toneIn)) < 1.0);

    // Off again: after the global transition, latency drops back
    p.set(NrEnable, 0.f);
    run(*e, std::vector<float>(size_t(SR * 0.3), 0.f), L, R, 256);
    CHECK(e->latencySamples() < 200);
}

TEST(de_reverb_shortens_tails) {
    // dry bursts followed by an exponential "room" tail (T60 = 300 ms)
    const int n = int(SR * 8);
    std::vector<float> in(static_cast<size_t>(n), 0.f);
    const auto nz = noise(n, 1.f, 9);
    // reverb = independent noise whose envelope holds during the burst and then decays with T60 = 300 ms
    const auto rv = noise(n, 1.f, 31);
    float env = 0.f;
    for (int i = 0; i < n; ++i) {
        const bool burst = std::fmod(i / SR, 1.0) < 0.15;
        const float dry = burst ? 0.2f * nz[size_t(i)] : 0.f;
        env = burst ? 0.08f : env * float(std::exp(-6.9 / (0.3 * SR)));
        in[size_t(i)] = dry + env * rv[size_t(i)];
    }
    auto run1 = [&](bool on, std::vector<float>& L) {
        auto e = bareEngine(SR);
        auto& p = e->params();
        p.set(DrvEnable, on ? 1.f : 0.f); p.set(DrvAmount, 80.f); p.set(DrvRelease, 300.f);
        e->prepare(SR, 512);
        std::vector<float> R;
        run(*e, in, L, R, 256);
        return e->latencySamples();
    };
    std::vector<float> off, on;
    const int lat0 = run1(false, off), lat1 = run1(true, on);
    auto seg = [&](const std::vector<float>& x, int lat, double a, double b) {
        double s = 0; long c = 0;
        for (size_t i = 2 * size_t(SR); i < x.size() - size_t(lat); ++i) {
            const double cyc = std::fmod(i / SR, 1.0);
            if (cyc >= a && cyc < b) { s += double(x[i + size_t(lat)]) * x[i + size_t(lat)]; ++c; }
        }
        return 10 * std::log10(s / double(c) + 1e-30);
    };
    const double burstChange = seg(on, lat1, 0.03, 0.12) - seg(off, lat0, 0.03, 0.12);
    const double tailChange = seg(on, lat1, 0.25, 0.6) - seg(off, lat0, 0.25, 0.6);
    std::printf("    de-reverb: direct sound %+.1f dB, reverb tail %+.1f dB\n", burstChange, tailChange);
    CHECK(tailChange < -6.0);
    CHECK(burstChange > -2.5);
}

TEST(de_harsher_targets_resonance_only) {
    modules::DeHarsher dh;
    auto c = defaultCache(SR);
    c.v[DhAmount] = 80.f;
    dh.prepare({ SR, engine::kControlBlock });
    // pink-ish noise (vocal-like tilt) plus a ringing resonance at the focus frequency
    const int n = int(SR * 3);
    auto nz = noise(n, 0.1f, 21);
    float lp = 0.f;
    for (auto& s : nz) { lp += 0.2f * (s - lp); s = lp; }
    const auto res = sine(3200.0, SR, n, 0.05f);
    std::vector<float> in(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) in[size_t(i)] = nz[size_t(i)] + res[size_t(i)];
    auto out = runModule(dh, c, in);
    const int s0 = int(SR), m = n - s0;
    const double resChange = 20 * std::log10(toneAmp(out.data() + s0, m, 3200.0, SR) / toneAmp(in.data() + s0, m, 3200.0, SR));
    // the same noise without the resonance is left (almost) alone
    modules::DeHarsher dh2;
    dh2.prepare({ SR, engine::kControlBlock });
    auto plain = runModule(dh2, c, nz);
    const double noiseChange = rmsDb(plain.data() + s0, m) - rmsDb(nz.data() + s0, m);
    std::printf("    de-harsher: 3.2 kHz resonance %+.1f dB, plain noise %+.2f dB\n", resChange, noiseChange);
    CHECK(resChange < -3.0);
    CHECK(std::fabs(noiseChange) < 1.0);
}
