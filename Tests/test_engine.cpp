// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Whole-engine tests: latency, transparency, dry/wet alignment, bypass, clicks, real-time safety, CPU.
#include <cstddef>
#include "TestHarness.h"
#include "TestSignals.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/presets/Presets.h"
#include <memory>
#include <string>
#include <vector>

#include <chrono>

using namespace lyricore;
using namespace lyricore::params;
using namespace lyrtest;

namespace {
constexpr double SR = 44100.0;

int impulsePeak(engine::Engine& e, int at = 2000) {
    std::vector<float> in(size_t(SR * 0.3), 0.f), L, R;
    in[size_t(at)] = 0.05f;
    run(e, in, L, R, 100);
    int best = at;
    for (int i = at; i < int(L.size()); ++i) if (std::fabs(L[size_t(i)]) > std::fabs(L[size_t(best)])) best = i;
    return best - at;
}
} // namespace

TEST(engine_reported_latency_is_exact) {
    struct Case { float mode; float os; const char* label; };
    for (const Case& k : { Case{ 1, 0, "Mix, oversampling Auto (2x HQ)" }, Case{ 1, 3, "Mix, 4x" },
                           Case{ 0, 0, "Tracking, Auto (off)" }, Case{ 0, 2, "Tracking, 2x" } }) {
        auto e = bareEngine();
        e->params().set(Mode, k.mode);
        e->params().set(Oversample, k.os);
        e->params().set(SatEnable, 1.f);     // saturation on, but at 0 dB drive the impulse stays linear
        e->params().set(SatDrive, 0.f);
        e->params().set(SatType, 1.f);
        e->params().set(OutLimiter, 1.f);
        e->prepare(SR, 512);
        const int measured = impulsePeak(*e);
        std::printf("    %-32s reported %3d, measured %3d samples (%.2f ms)\n", k.label, e->latencySamples(), measured,
                    e->latencySamples() / 44.1);
        CHECK(measured == e->latencySamples());
    }
    // A mode switch while running changes the reported latency to match.
    auto e = bareEngine();
    e->params().set(Mode, 1.f);
    e->prepare(SR, 512);
    const int mixLat = e->latencySamples();
    e->params().set(Mode, 0.f);
    std::vector<float> silence(4096, 0.f), L, R;
    run(*e, silence, L, R);
    CHECK(e->latencySamples() < mixLat);
    CHECK(impulsePeak(*e) == e->latencySamples());
}

TEST(engine_neutral_chain_is_transparent) {
    auto e = bareEngine();
    auto& p = e->params();
    // Modules that are exactly neutral at these settings stay on: de-esser idle, body flat, compression
    // slot with both compressors off, stereo at 100%, limiter path (off, but still delaying).
    // (The EQ is tested separately: its always-on 20 Hz high-pass shifts phase slightly, by design.)
    p.set(DssEnable, 1.f); p.set(DssLowThresh, 0.f); p.set(DssHighThresh, 0.f);
    p.set(BodyEnable, 1.f);
    e->prepare(SR, 512);
    const auto in = sine(1000.0, SR, int(SR), 0.25f);
    std::vector<float> L, R;
    run(*e, in, L, R);
    const int lat = e->latencySamples();
    double err = 0, sig = 0;
    for (size_t i = size_t(SR * 0.5); i < in.size(); ++i) {
        const double d = double(L[i]) - double(in[i - size_t(lat)]);
        err += d * d;
        sig += double(in[i]) * in[i];
    }
    const double nullDb = 10 * std::log10(err / sig + 1e-30);
    std::printf("    null vs latency-aligned input: %.1f dB\n", nullDb);
    CHECK(nullDb < -100.0);
}

TEST(engine_dry_wet_is_phase_aligned) {
    // Saturation adds latency. At 50% dry/wet a misaligned dry path would comb-filter highs.
    auto e = bareEngine();
    auto& p = e->params();
    p.set(SatEnable, 1.f); p.set(SatDrive, 0.f); p.set(SatType, 1.f); p.set(SatHarmonics, 0.f);
    p.set(Mix, 50.f);
    e->prepare(SR, 512);
    for (double f : { 1000.0, 6000.0, 12000.0, 16000.0 }) {
        e->reset();
        const auto in = sine(f, SR, int(SR * 0.5), 0.05f);
        std::vector<float> L, R;
        run(*e, in, L, R);
        const int skip = int(SR * 0.25);
        const double g = rmsDb(L.data() + skip, int(L.size()) - skip) - rmsDb(in.data() + skip, int(in.size()) - skip);
        std::printf("    %5.0f Hz at 50%% dry/wet: %+.2f dB\n", f, g);
        CHECK(std::fabs(g) < 0.3);
    }
}

TEST(engine_bypass_is_gain_matched) {
    auto level = [](bool match) {
        auto e = bareEngine();
        auto& p = e->params();
        p.set(OutputGain, 6.f);            // processed path 6 dB louder
        p.set(GainMatch, match ? 1.f : 0.f);
        e->prepare(SR, 512);
        auto in = noise(int(SR * 8), 0.1f);
        std::vector<float> L(in), R(in);
        // 5 s processed, then bypass
        for (size_t pos = 0; pos < in.size(); pos += 256) {
            if (pos >= size_t(SR * 5) && pos < size_t(SR * 5) + 256) e->params().set(Bypass, 1.f);
            const int n = int(std::min<size_t>(256, in.size() - pos));
            float* io[2] = { L.data() + pos, R.data() + pos };
            e->process(io, 2, n);
        }
        const double before = rmsDb(L.data() + size_t(SR * 4), int(SR * 0.9));
        const double after = rmsDb(L.data() + size_t(SR * 6), int(SR * 2));
        return after - before;
    };
    const double matched = level(true), plain = level(false);
    std::printf("    level change on bypass: gain match on %+.2f dB, off %+.2f dB\n", matched, plain);
    CHECK(std::fabs(matched) < 1.0);
    CHECK_NEAR(plain, -6.0, 0.5);
}

TEST(engine_switching_is_click_free) {
    // A 220 Hz tone plays while every kind of switch is thrown. A click shows up as a sample that
    // departs from its smooth extrapolation (second difference).
    auto e = std::make_unique<engine::Engine>();
    auto& p = e->params();
    p.set(OutLimiter, 0.f);
    p.set(SatDrive, 2.f);
    e->prepare(SR, 512);
    const auto in = sine(220.0, SR, int(SR * 8), 0.2f);
    std::vector<float> L(in), R(in);
    struct Flip { int atBlock; ParamId id; float value; };
    const Flip flips[] = {
        { 40, EqB2Type, 1 }, { 60, EqHpfSlope, 3 }, { 80, SatType, 5 }, { 100, FetRatio, 4 }, { 120, CompRouting, 1 },
        { 140, OptoMode, 1 }, { 160, DssListen, 0 }, { 180, ChainOrder, 2 }, { 220, Mode, 0 }, { 280, Mode, 1 },
        { 330, Oversample, 3 }, { 380, EqEnable, 0 }, { 400, SatEnable, 0 }, { 420, FetEnable, 0 }, { 440, BodyEnable, 0 },
        { 460, ParEnable, 1 }, { 480, StMonoCheck, 1 }, { 500, StMonoCheck, 0 }, { 520, Bypass, 1 }, { 560, Bypass, 0 },
        { 600, InputGain, 12 }, { 640, ChainOrder, 4 }, { 700, SatType, 0 }, { 760, EqB1Gain, 12 },
        { 800, NrEnable, 1 }, { 860, NrHum, 2 }, { 900, DrvEnable, 1 }, { 960, DhEnable, 1 }, { 1000, RiderEnable, 1 },
        { 1040, RiderMode, 1 }, { 1080, RiderMode, 2 }, { 1120, AutoInput, 1 }, { 1180, NrEnable, 0 }, { 1220, DrvEnable, 0 },
    };
    size_t f = 0;
    for (int b = 0; b * 256 < int(in.size()); ++b) {
        while (f < sizeof flips / sizeof flips[0] && flips[f].atBlock == b) { p.set(flips[f].id, flips[f].value); ++f; }
        const size_t pos = size_t(b) * 256;
        const int n = int(std::min<size_t>(256, in.size() - pos));
        float* io[2] = { L.data() + pos, R.data() + pos };
        e->process(io, 2, n);
    }
    int clicks = 0;
    for (const Flip& fl : flips) {
        const size_t a0 = size_t(fl.atBlock) * 256, a1 = std::min(L.size(), a0 + 256 * 12);
        double w = 0;
        for (size_t i = a0 + 2; i < a1; ++i) w = std::fmax(w, std::fabs(double(L[i]) - 2.0 * L[i - 1] + L[i - 2]));
        double before = 0;
        const size_t b0 = a0 > 256 * 6 ? a0 - 256 * 6 : 0;
        for (size_t i = b0 + 2; i < a0; ++i) before = std::fmax(before, std::fabs(double(L[i]) - 2.0 * L[i - 1] + L[i - 2]));
        const bool click = w > 1.5 * before + 0.004;
        if (click) clicks++;
        std::printf("      %-18s -> %-3.0f before %.4f, after %.4f%s\n", kParams[fl.id].id, double(fl.value), before, w, click ? "  <-- CLICK" : "");
    }
    double worst = 0;
    size_t at = 0;
    for (size_t i = 2 + size_t(SR * 0.05); i < L.size(); ++i) {
        const double d2 = std::fabs(double(L[i]) - 2.0 * L[i - 1] + L[i - 2]);
        if (d2 > worst) { worst = d2; at = i; }
    }
    std::printf("    largest second difference overall: %.4f (at %.3f s)\n", worst, at / SR);
    CHECK(clicks == 0);
}

TEST(engine_real_time_safe_under_random_automation) {
    auto e = std::make_unique<engine::Engine>();
    e->params().set(DlyEnable, 1.f);
    e->params().set(RevEnable, 1.f);
    e->params().set(ParEnable, 1.f);
    e->params().set(DeqEnable, 1.f);
    e->prepare(SR, 512);
    auto in = noise(int(SR * 10), 0.3f, 3);
    std::vector<float> L(in), R(in);
    unsigned rng = 99;
    size_t pos = 0;
    bool finite = true;
    double peak = 0;
    while (pos < in.size()) {
        rng = rng * 1664525u + 1013904223u;
        const int n = int(std::min<size_t>(1 + (rng >> 23) % 512, in.size() - pos));
        for (int k = 0; k < 3; ++k) {   // random parameter writes between blocks (like host automation)
            rng = rng * 1664525u + 1013904223u;
            const ParamId id = static_cast<ParamId>(1 + (rng >> 8) % (kNumParams - 1));
            if (id == Mode || id == Bypass || id == StMonoCheck || id == Mix) continue;
            e->params().setNormalised(id, float((rng >> 4) & 0xFFFF) / 65535.f);
        }
        float* io[2] = { L.data() + pos, R.data() + pos };
        {
            AllocationGuard g;
            e->process(io, 2, n);
        }
        for (int i = 0; i < n; ++i) { if (!std::isfinite(L[pos + size_t(i)])) finite = false; peak = std::fmax(peak, std::fabs(L[pos + size_t(i)])); }
        pos += size_t(n);
    }
    std::printf("    10 s of random automation, random block sizes 1-512: peak %.2f\n", peak);
    CHECK(finite);
}

TEST(engine_sample_rates_mono_and_custom_order) {
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        auto e = std::make_unique<engine::Engine>();
        e->params().set(RevEnable, 1.f);
        e->params().set(DlyEnable, 1.f);
        e->prepare(sr, 1024);
        auto in = sine(440.0, sr, int(sr * 0.5), 0.2f);
        float* io[1] = { in.data() };
        for (size_t pos = 0; pos < in.size(); pos += 1024) {
            float* p1[1] = { io[0] + pos };
            e->process(p1, 1, int(std::min<size_t>(1024, in.size() - pos)));
        }
        bool ok = true;
        for (float v : in) if (!std::isfinite(v)) ok = false;
        CHECK_MSG(ok, "non-finite output at " + std::to_string(int(sr)));
        CHECK(rmsDb(in.data() + in.size() / 2, int(in.size() / 2)) > -30.0);
    }
    engine::Engine e;
    CHECK(!e.setCustomOrder({ 0, 0, 1, 2, 3, 4, 5 }));
    CHECK(!e.setCustomOrder({ 0, 1, 2, 3, 4, 5, 9 }));
    CHECK(e.setCustomOrder({ 6, 5, 4, 3, 2, 1, 0 }));
    CHECK(e.customOrder()[0] == 6);
}

TEST(engine_meters_report) {
    auto e = std::make_unique<engine::Engine>();
    e->params().set(FetAmount, 70.f);
    e->params().set(OptoAmount, 70.f);
    e->prepare(SR, 512);
    const auto in = sine(1000.0, SR, int(SR), 0.5f);
    std::vector<float> L, R;
    run(*e, in, L, R);
    auto& m = e->meters();
    std::printf("    in peak %.1f dB, out peak %.1f dB, FET %.1f, opto %.1f, de-ess %.1f, limiter %.1f dB\n",
                m.input.read().peakDb, m.output.read().peakDb, m.fet.read(), m.opto.read(), m.deEsser.read(), m.limiter.read());
    CHECK_NEAR(m.input.read().peakDb, -6.02, 0.1);
    CHECK(m.fet.read() < -3.f);
    CHECK(m.opto.read() < -3.f);
}

TEST(engine_cpu_benchmark) {
    // Default chain plus every Phase 2 module, delay and reverb on. Reported as % of one core in real time.
    auto measure = [](bool tracking) {
        auto e = std::make_unique<engine::Engine>();
        auto& p = e->params();
        p.set(Mode, tracking ? 0.f : 1.f);
        for (ParamId id : { DeqEnable, ParEnable, DlyEnable, RevEnable }) p.set(id, 1.f);
        p.set(BodyAir, 40.f); p.set(BodyPresence, 30.f); p.set(BodyDensity, 30.f);
        e->prepare(SR, 128);
        auto in = noise(int(SR * 20), 0.2f, 11);
        std::vector<float> L(in), R(in);
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos + 128 <= in.size(); pos += 128) {
            float* io[2] = { L.data() + pos, R.data() + pos };
            e->process(io, 2, 128);
        }
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        return 100.0 * secs / 20.0;
    };
    const double mix = measure(false), trk = measure(true);
    std::printf("    CPU (this x86-64 machine, 128-sample blocks): Mix %.2f%%, Tracking %.2f%% of one core\n", mix, trk);
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    std::printf("    (speed limit not checked: sanitizer builds run several times slower)\n");
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
    std::printf("    (speed limit not checked: sanitizer builds run several times slower)\n");
#else
    CHECK(mix < 25.0);
#endif
#else
    CHECK(mix < 25.0);
#endif
}

// Floor Guard: heavy compression must not lift the background between phrases, and must leave the vocal alone.
namespace {
struct GuardRun { double gap, vocal, onset; };
GuardRun runGuard(bool guard) {
    const double sr = 48000.0;
    auto e = std::make_unique<engine::Engine>();
    e->prepare(sr, 512);
    presets::apply(e->params(), presets::find("Hard Hitting Rap"));
    e->params().set(ParamId::FloorGuard, guard ? 1.f : 0.f);
    e->params().set(ParamId::DlyEnable, 0.f);
    e->params().set(ParamId::RevEnable, 0.f);
    const int N = int(sr * 8);
    std::vector<float> L(N), R(N), in(N);
    uint32_t seed = 7;
    for (int i = 0; i < N; ++i) {
        const double t = i / sr;
        seed = seed * 1664525u + 1013904223u;
        float v = 0.002f * (float(seed >> 8) / 8388608.f - 1.f) * 1.7f
                + 0.002f * float(std::sin(2 * kPi * 60 * t) + 0.6 * std::sin(2 * kPi * 120 * t));
        if (std::fmod(t, 2.0) < 1.0) v += 0.12f * float(std::sin(2 * kPi * 210 * t) + 0.4 * std::sin(4 * kPi * 210 * t));
        in[i] = L[i] = R[i] = v;
    }
    for (int p = 0; p < N; p += 512) { float* io[2] = { L.data() + p, R.data() + p }; e->process(io, 2, std::min(512, N - p)); }
    const int lat = e->latencySamples();
    auto db = [](const std::vector<float>& x, int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += double(x[i]) * x[i]; return 10 * std::log10(s / (b - a) + 1e-30); };
    GuardRun r{};
    for (int per = 1; per < 4; ++per) {
        const int g = int((per * 2 + 1.4) * sr), v = int((per * 2 + 0.3) * sr), o = int(per * 2 * sr);
        r.gap += (db(L, g + lat, g + lat + 24000) - db(in, g, g + 24000)) / 3;
        r.vocal += (db(L, v + lat, v + lat + 24000) - db(in, v, v + 24000)) / 3;
        r.onset += (db(L, o + lat, o + lat + 960) - db(in, o, o + 960)) / 3;
    }
    return r;
}
}

TEST(floor_guard_keeps_gaps_quiet) {
    const GuardRun off = runGuard(false), on = runGuard(true);
    CHECK_MSG(off.gap > 10.0, "the test preset should lift the gaps a lot without the guard");
    CHECK_MSG(on.gap < 4.0, "gaps lifted " + std::to_string(on.gap) + " dB with the guard");
    CHECK_NEAR(on.vocal, off.vocal, 0.2);          // the vocal is untouched
    CHECK_MSG(on.onset > off.onset - 1.0, "word starts must not be cut");
    CHECK(kParams[int(ParamId::FloorGuard)].defaultValue == 1.f);
}
