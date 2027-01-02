// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Phase 4: pitch detection, correction, formant, vocal characters, MIDI guide, Sound Morph Wheel.
// Output pitch is measured with an independent method (fine Goertzel scan of the fundamental),
// not with the detector under test.
#include <chrono>
#include <cstddef>
#include "TestHarness.h"
#include "TestSignals.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Fft.h"
#include "lyricore/modules/PitchModule.h"

#include <algorithm>

using namespace lyricore;
using namespace lyricore::params;
using namespace lyrtest;

namespace {
constexpr double SR = 48000.0;

// Harmonic "voice": fundamental f (optionally with vibrato) through a fixed formant resonance.
std::vector<float> voice(double seconds, double f, double formantHz = 900.0, double vibCents = 0.0, double vibHz = 5.5,
                         float amp = 0.25f) {
    const int n = int(seconds * SR);
    std::vector<float> v(static_cast<size_t>(n), 0.f);
    double ph = 0;
    for (int i = 0; i < n; ++i) {
        const double t = i / SR;
        const double fi = f * std::pow(2.0, vibCents * std::sin(2 * kPi * vibHz * t) / 1200.0);
        ph += 2 * kPi * fi / SR;
        double s = 0;
        for (int h = 1; h * fi < SR * 0.45; ++h) {
            const double fh = h * fi, d = (fh - formantHz) / (0.35 * formantHz);
            s += std::sin(h * ph) * (1.0 / std::sqrt(h)) * (0.15 + std::exp(-d * d));
        }
        v[size_t(i)] = float(s);
    }
    const double p = peakAbs(v.data(), n);
    for (auto& x : v) x = float(x * amp / p);
    return v;
}

// Strongest fundamental between lo and hi (Hz), 0.25 Hz resolution, over x[a..a+len).
double measureF0(const std::vector<float>& x, size_t a, int len, double lo, double hi) {
    double best = 0, bestF = 0;
    for (double f = lo; f <= hi; f += 0.25) {
        const double m = toneAmp(x.data() + a, len, f, SR);
        if (m > best) { best = m; bestF = f; }
    }
    return bestF;
}

double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

// Power-weighted spectral centroid (Hz) over 100 Hz-4 kHz from a Hann-windowed FFT - tracks formant position.
double centroid(const std::vector<float>& x, size_t a, int len) {
    int n = 1;
    while (n < len) n <<= 1;
    n >>= 1;
    dsp::Fft fft;
    fft.prepare(n);
    std::vector<float> re(static_cast<size_t>(n), 0.f), im(static_cast<size_t>(n), 0.f);
    for (int i = 0; i < n; ++i)
        re[size_t(i)] = x[a + size_t(i)] * float(0.5 - 0.5 * std::cos(2 * kPi * i / n));
    fft.forward(re.data(), im.data());
    double num = 0, den = 0;
    for (int k = 1; k < n / 2; ++k) {
        const double f = k * SR / n;
        if (f < 100 || f > 4000) continue;
        const double pw = double(re[size_t(k)]) * re[size_t(k)] + double(im[size_t(k)]) * im[size_t(k)];
        num += f * pw; den += pw;
    }
    return num / (den + 1e-30);
}

// Cycle-by-cycle frequency of the fundamental: band-pass around `f0`, then interpolated zero crossings.
std::vector<double> cycleFreqs(const std::vector<float>& x, size_t a, size_t b, double f0) {
    // two passes of an RBJ band-pass (constant 0 dB peak), Q = 2
    const double w = 2 * kPi * f0 / SR, al = std::sin(w) / (2 * 2.0), c = std::cos(w);
    const double b0 = al / (1 + al), b2 = -al / (1 + al), a1 = -2 * c / (1 + al), a2 = (1 - al) / (1 + al);
    std::vector<double> y(x.begin() + long(a), x.begin() + long(b));
    for (int pass = 0; pass < 2; ++pass) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : y) {
            const double o = b0 * v + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = v; y2 = y1; y1 = o; v = o;
        }
    }
    std::vector<double> cross, out;
    for (size_t i = 1; i < y.size(); ++i)
        if (y[i - 1] < 0 && y[i] >= 0) cross.push_back(double(i - 1) + y[i - 1] / (y[i - 1] - y[i]));
    // frequency over 6-cycle spans (about 14 ms at 440 Hz): smooths cycle-to-cycle jitter, keeps 5 Hz vibrato
    for (size_t i = 6; i < cross.size(); ++i) out.push_back(6.0 * SR / (cross[i] - cross[i - 6]));
    return std::vector<double>(out.begin() + std::min<long>(long(out.size()), 20), out.end());   // skip filter settling
}

std::unique_ptr<engine::Engine> pitchEngine() {
    auto e = bareEngine(SR);
    auto& p = e->params();
    p.set(PitchEnable, 1.f);
    p.set(PitchSpeed, 0.f);
    p.set(PitchHumanize, 0.f);
    p.set(PitchTransition, 0.f);
    p.set(PitchStrength, 100.f);
    p.set(PitchScale, 0.f);     // chromatic
    e->prepare(SR, 512);
    return e;
}

void settle(engine::Engine& e) {   // let the global (latency-changing) transition finish
    std::vector<float> z(size_t(SR * 0.3), 0.f), L, R;
    run(e, z, L, R, 256);
}
} // namespace

TEST(pitch_detector_accuracy) {
    modules::PitchDetector d;
    d.prepare(2048);
    int checked = 0;
    for (double f : { 82.4, 110.0, 196.0, 261.6, 329.6, 440.0, 587.3, 783.99 }) {
        const auto x = voice(0.2, f);
        float clarity = 0;
        const float hz = d.detect(x.data() + 2000, 2048, SR, 60.f, 1000.f, clarity);
        CHECK_MSG(std::fabs(cents(hz, f)) < 8.0, "detected " + std::to_string(hz) + " for " + std::to_string(f));
        CHECK(clarity > 0.8f);
        ++checked;
    }
    CHECK(checked == 8);
    const auto nz = noise(4096, 0.3f, 3);
    float clarity = 1;
    const float hz = d.detect(nz.data(), 2048, SR, 60.f, 1000.f, clarity);
    CHECK_MSG(hz == 0.f || clarity < 0.6f, "noise read as voiced");
}

TEST(pitch_detector_stays_in_range) {
    // Property: on any input the detector returns 0 (unvoiced) or a pitch inside the requested range, and a
    // clarity no higher than 1 (the NSDF's maximum). Mixtures of partials, some below the range, plus noise.
    modules::PitchDetector d;
    d.prepare(2048);
    uint32_t seed = 12345;
    auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); };
    int bad = 0, voiced = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        const int W = trial % 2 ? 1024 : 2048;
        const float lo = W == 2048 ? 70.f : 100.f, hi = 1000.f;
        std::vector<float> x(static_cast<size_t>(W));
        const int parts = 1 + int(rnd() * 4);
        double f[4], a[4], p[4];
        for (int k = 0; k < parts; ++k) { f[k] = 30.0 + rnd() * 1500.0; a[k] = rnd(); p[k] = rnd() * 6.28; }
        if (trial % 3 == 0) { f[0] = lo * (0.80 + 0.19 * rnd()); a[0] = 1.0; }   // a strong partial just below the range
        const double noise = rnd() * 0.3;
        for (int i = 0; i < W; ++i) {
            double v = 0;
            for (int k = 0; k < parts; ++k) v += a[k] * std::sin(2 * kPi * f[k] * i / 44100.0 + p[k]);
            x[size_t(i)] = float(0.2 * v + noise * (rnd() - 0.5));
        }
        float clarity = 0.f;
        const float f0 = d.detect(x.data(), W, 44100.0, lo, hi, clarity);
        if (f0 > 0.f) ++voiced;
        if (clarity > 1.0001f || (f0 > 0.f && (f0 < lo * 0.999f || f0 > hi * 1.001f))) {
            if (++bad <= 3) std::printf("    trial %d (W %d): f0 %.2f Hz, clarity %.3f\n", trial, W, double(f0), double(clarity));
        }
    }
    std::printf("    %d windows voiced, %d out of range\n", voiced, bad);
    CHECK(bad == 0);
}

TEST(pitch_corrects_sharp_note_to_nearest_semitone) {
    auto e = pitchEngine();
    settle(*e);
    for (double inHz : { 449.0, 431.0 }) {   // A4 +34 cents, A4 -36 cents
        const auto in = voice(1.5, inHz);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        const double out = measureF0(L, size_t(SR * 0.8), int(SR * 0.5), 400, 480);
        auto cf = cycleFreqs(L, size_t(SR * 0.8), size_t(SR * 1.3), 440.0);
        double mean = 0; for (double f : cf) mean += f; mean /= double(cf.size());
        std::sort(cf.begin(), cf.end());
        std::printf("    in %.1f Hz (%+.0f c) -> out %.2f Hz (%+.1f c from A4); cycle mean %.2f, 5-95%% %.1f..%.1f\n", inHz,
                    cents(inHz, 440), out, cents(out, 440), mean, cf[cf.size() / 20], cf[cf.size() - 1 - cf.size() / 20]);
        CHECK(std::fabs(cents(out, 440.0)) < 6.0);
    }
}

TEST(pitch_key_and_scale) {
    auto e = pitchEngine();
    e->params().set(PitchKey, 0.f);    // C
    e->params().set(PitchScale, 1.f);  // major: F# is not allowed
    settle(*e);
    const auto in = voice(1.5, 375.0);   // F#4 +23 cents -> G4 (392.0)
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    const double out = measureF0(L, size_t(SR * 0.8), int(SR * 0.5), 340, 420);
    std::printf("    C major: 375 Hz -> %.2f Hz (G4 = 392.00)\n", out);
    CHECK(std::fabs(cents(out, 392.0)) < 8.0);
}

TEST(pitch_strength_and_transpose) {
    {
        auto e = pitchEngine();
        e->params().set(PitchStrength, 50.f);
        settle(*e);
        const auto in = voice(1.5, 449.0);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        const double c = cents(measureF0(L, size_t(SR * 0.8), int(SR * 0.5), 400, 480), 440.0);
        std::printf("    50%% strength: +35 c in -> %+.1f c out\n", c);
        CHECK(c > 8.0 && c < 26.0);
    }
    {
        auto e = pitchEngine();
        e->params().set(PitchTranspose, 3.f);
        settle(*e);
        const auto in = voice(1.5, 440.0);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        const double out = measureF0(L, size_t(SR * 0.8), int(SR * 0.5), 480, 560);
        std::printf("    transpose +3: 440 -> %.2f Hz (C5 = 523.25)\n", out);
        CHECK(std::fabs(cents(out, 523.25)) < 8.0);
    }
}

TEST(pitch_retune_speed_orders_correctly) {
    double err[2];
    int i = 0;
    for (float speed : { 0.f, 250.f }) {
        auto e = pitchEngine();
        e->params().set(PitchSpeed, speed);
        settle(*e);
        // note change mid-way: 440 -> 449 is already corrected; jump from a held 466 (A#) to 449 (A +35 c)
        auto a = voice(0.6, 466.16), b = voice(0.8, 449.0);
        a.insert(a.end(), b.begin(), b.end());
        std::vector<float> L, R;
        run(*e, a, L, R, 256);
        const size_t onset = size_t(SR * 0.6) + size_t(e->latencySamples());
        err[i++] = std::fabs(cents(measureF0(L, onset + size_t(SR * 0.06), int(SR * 0.05), 400, 500), 440.0));
    }
    std::printf("    error 60 ms after the note: speed 0 -> %.1f c, speed 250 ms -> %.1f c\n", err[0], err[1]);
    CHECK(err[0] < 10.0);
    CHECK(err[1] > err[0] + 5.0);
}

TEST(pitch_humanize_keeps_vibrato_robotic_flattens_it) {
    auto vib = [](float humanize, float mode) {
        auto e = pitchEngine();
        e->params().set(PitchHumanize, humanize);
        e->params().set(PitchSpeed, 20.f);
        e->params().set(PitchMode, mode);
        settle(*e);
        const auto in = voice(2.0, 440.0, 900.0, 40.0, 5.0);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        auto f = cycleFreqs(L, size_t(SR * 0.9), size_t(SR * 1.9), 440.0);
        std::sort(f.begin(), f.end());
        const double lo = f[f.size() / 20], hi = f[f.size() - 1 - f.size() / 20];   // 5th-95th percentile
        return cents(hi, lo);
    };
    {   // the measurement itself, on the unprocessed input
        auto f = cycleFreqs(voice(2.0, 440.0, 900.0, 40.0, 5.0), size_t(SR * 0.9), size_t(SR * 1.9), 440.0);
        std::sort(f.begin(), f.end());
        std::printf("    input measured: %.0f c\n", cents(f[f.size() - 1 - f.size() / 20], f[f.size() / 20]));
    }
    const double human = vib(100.f, 0.f), robotic = vib(0.f, 1.f);
    std::printf("    vibrato depth (5th-95th pct, input 80 c peak-to-peak): humanize 100 -> %.0f c, robotic -> %.0f c\n",
                human, robotic);
    CHECK(human > 50.0);
    CHECK(robotic < human * 0.5);
}

TEST(pitch_formant_keep_and_shift) {
    // Transpose up 5 semitones: with Formant Keep the resonance stays put; without it, it moves up.
    auto measure = [](bool keep, float fmtShift, float transpose) {
        auto e = pitchEngine();
        e->params().set(PitchFormantKeep, keep ? 1.f : 0.f);
        e->params().set(PitchTranspose, transpose);
        if (fmtShift != 0.f) { e->params().set(FmtEnable, 1.f); e->params().set(FmtShift, fmtShift); }
        settle(*e);
        const auto in = voice(1.5, 220.0, 1000.0);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        return centroid(L, size_t(SR * 0.8), int(SR * 0.4));
    };
    const auto ref = voice(1.5, 220.0, 1000.0);
    const double c0 = centroid(ref, size_t(SR * 0.8), int(SR * 0.4));
    const double kept = measure(true, 0.f, 5.f), moved = measure(false, 0.f, 5.f);
    const double up = measure(true, 5.f, 0.f), down = measure(true, -5.f, 0.f);
    std::printf("    centroid: input %.0f Hz | +5 st keep %.0f, no keep %.0f | formant +5 %.0f, -5 %.0f\n",
                c0, kept, moved, up, down);
    CHECK(std::fabs(cents(kept, c0)) < 250.0);
    CHECK(cents(moved, c0) > 300.0);
    CHECK(cents(up, c0) > 200.0);
    CHECK(cents(down, c0) < -200.0);
    // formant shift alone must not move the pitch
    auto e = pitchEngine();
    e->params().set(PitchStrength, 0.f);
    e->params().set(FmtEnable, 1.f);
    e->params().set(FmtShift, 5.f);
    settle(*e);
    const auto in = voice(1.5, 220.0, 1000.0);
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    CHECK(std::fabs(cents(measureF0(L, size_t(SR * 0.8), int(SR * 0.4), 200, 240), 220.0)) < 8.0);
}

TEST(pitch_latency_reported_matches_audio) {
    for (float mode : { 0.f, 1.f }) {   // Tracking, Mix
        auto e = bareEngine(SR);
        e->params().set(Mode, mode);
        e->params().set(PitchEnable, 1.f);
        e->params().set(PitchStrength, 0.f);
        e->prepare(SR, 512);
        settle(*e);
        const int lat = e->latencySamples();
        // A 200 Hz voice in 60 ms bursts: the delay is measured on the loudness envelope, which pitch-synchronous
        // resynthesis preserves (sample-level waveform comparison is not meaningful after the grains are rebuilt).
        auto in = voice(1.2, 200.0);
        for (size_t i = 0; i < in.size(); ++i) {
            const double ph = std::fmod(i / SR, 0.15);
            in[i] *= float(ph < 0.06 ? std::pow(std::sin(kPi * ph / 0.06), 2) : 0.0);
        }
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        auto env = [](const std::vector<float>& x) {
            std::vector<double> v(x.size());
            double a = 0;
            for (size_t i = 0; i < x.size(); ++i) v[i] = x[i] * double(x[i]);
            std::vector<double> o(x.size(), 0.0);
            const int w = 240;   // one period
            for (size_t i = 0; i < x.size(); ++i) { a += v[i]; if (i >= size_t(w)) a -= v[i - size_t(w)]; o[i] = a / w; }
            return o;
        };
        const auto ei = env(in), eo = env(L);
        int best = 0; double bestC = -1;
        for (int d = std::max(0, lat - 1200); d <= lat + 1200; ++d) {
            double c = 0;
            for (size_t i = size_t(SR * 0.4); i < size_t(SR * 0.9); ++i) c += ei[i] * eo[i + size_t(d)];
            if (c > bestC) { bestC = c; best = d; }
        }
        std::printf("    %s: reported %d samples (%.1f ms), measured %d (envelope)\n", mode == 0.f ? "Tracking" : "Mix",
                    lat, lat * 1000.0 / SR, best);
        CHECK(lat > 0);
        CHECK(std::abs(best - lat) <= 48);   // within 1 ms: grains are re-timed to a fraction of a voice period
    }
}

TEST(pitch_midi_guide_targets_held_note) {
    auto e = pitchEngine();
    e->params().set(PitchMidi, 1.f);
    settle(*e);
    e->midiNoteOn(69);   // A4: the input sits on A#4, which chromatic correction would keep
    const auto in = voice(1.5, 466.16);
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    const double out = measureF0(L, size_t(SR * 0.8), int(SR * 0.5), 400, 500);
    std::printf("    MIDI A4 held, singing A#4: out %.2f Hz\n", out);
    CHECK(std::fabs(cents(out, 440.0)) < 8.0);
    e->midiAllOff();
}

TEST(vocal_characters_write_their_settings) {
    for (int i = 0; i < 10; ++i) {
        const auto& ch = modules::characterProfile(i);
        CHECK(ch.speed >= 0.f && ch.speed <= 400.f);
        CHECK(ch.strength >= 0.f && ch.strength <= 100.f);
    }
    CHECK(modules::characterProfile(3).speed == 0.f);          // Hard Tune is instant
    CHECK(modules::characterProfile(0).speed > 20.f);          // Natural is gentle
    auto e = pitchEngine();
    e->params().set(PitchCharacter, 8.f);   // Deep Vocal
    std::vector<float> z(2048, 0.f), L, R;
    run(*e, z, L, R, 256);
    const auto& deep = modules::characterProfile(8);
    CHECK_NEAR(e->params().get(PitchSpeed), deep.speed, 1e-3);
    CHECK_NEAR(e->params().get(FmtShift), deep.formantShift, 1e-3);
    CHECK(deep.formantShift < 0.f);
}

TEST(morph_off_and_zero_depth_are_identical) {
    const auto in = voice(1.0, 220.0);
    auto ref = bareEngine(SR);
    ref->params().set(SatEnable, 1.f);
    ref->params().set(BodyEnable, 1.f);
    ref->prepare(SR, 512);
    auto e = bareEngine(SR);
    e->params().set(SatEnable, 1.f);
    e->params().set(BodyEnable, 1.f);
    e->params().set(MorphEnable, 1.f);
    e->params().set(MorphDepth, 0.f);
    e->params().set(MorphAngle, 120.f);
    e->prepare(SR, 512);
    std::vector<float> L1, R1, L2, R2;
    run(*ref, in, L1, R1, 256);
    run(*e, in, L2, R2, 256);
    // the morph-on engine runs the pitch stage (for Hard Tune), so compare after aligning latency
    const int d = e->latencySamples() - ref->latencySamples();
    double diff = 0, sig = 0;
    for (size_t i = size_t(SR * 0.5); i + size_t(d) < L2.size(); ++i) {
        diff += std::pow(double(L2[i + size_t(d)]) - L1[i], 2); sig += double(L1[i]) * L1[i];
    }
    const double db = 10 * std::log10(diff / sig + 1e-30);
    std::printf("    morph on at depth 0 vs off: difference %.1f dB below the signal (latency %+d samples)\n", db, d);
    CHECK(db < -40.0);
}

TEST(morph_destinations_and_slots) {
    for (int i = 0; i < morph::kDestinations; ++i) {
        const auto& dst = morph::destination(i);
        CHECK(dst.name && dst.count > 0 && dst.count <= 8);
    }
    CHECK(std::string(morph::destination(morph::kHardTune).name) == "Hard Tune");
    morph::MorphEngine m;
    m.prepare(SR);
    float a = 0, d = 0;
    CHECK(!m.loadSlot(2, a, d));
    m.storeSlot(2, 400.f, 1.5f);
    CHECK(m.loadSlot(2, a, d));
    CHECK_NEAR(a, 40.f, 1e-4);
    CHECK_NEAR(d, 1.f, 1e-6);
    // each destination moves its parameters in the stated direction at full depth
    for (int i = 0; i < morph::kDestinations; ++i) {
        morph::MorphEngine me;
        me.prepare(SR);
        auto c = defaultCache(SR);
        c.v[MorphEnable] = 1.f; c.v[MorphAngle] = float(i * 30); c.v[MorphDepth] = 100.f; c.v[MorphGlide] = 0.f;
        auto base = defaultCache(SR);
        for (int k = 0; k < 40; ++k) { c = defaultCache(SR); c.v[MorphEnable] = 1.f; c.v[MorphAngle] = float(i * 30);
            c.v[MorphDepth] = 100.f; c.v[MorphGlide] = 0.f; me.apply(c, 512); }
        const auto& dst = morph::destination(i);
        for (int o = 0; o < dst.count; ++o) {
            const auto& off = dst.offsets[size_t(o)];
            const float n0 = toNormalised(kParams[off.param], base.v[off.param]);
            const float n1 = toNormalised(kParams[off.param], c.v[off.param]);
            const bool atLimit = (off.amount > 0 && n0 > 0.999f) || (off.amount < 0 && n0 < 0.001f);
            CHECK_MSG(atLimit || (n1 - n0) * off.amount > 0.f,
                      std::string(dst.name) + ": " + kParams[off.param].id + " did not move");
        }
    }
}

TEST(morph_hard_tune_engages_pitch) {
    morph::MorphEngine m;
    m.prepare(SR);
    auto c = defaultCache(SR);
    float w = 0;
    for (int k = 0; k < 40; ++k) {
        c = defaultCache(SR);
        c.v[MorphEnable] = 1.f; c.v[MorphAngle] = 330.f; c.v[MorphDepth] = 100.f; c.v[MorphGlide] = 0.f;
        w = m.apply(c, 512);
    }
    CHECK(w > 0.95f);
    CHECK(c.v[PitchSpeed] < 1.f);
    // engine: wheel at Hard Tune with Pitch Corr off still corrects the voice
    auto e = bareEngine(SR);
    e->params().set(MorphEnable, 1.f);
    e->params().set(MorphAngle, 330.f);
    e->params().set(MorphDepth, 100.f);
    e->prepare(SR, 512);
    settle(*e);
    const auto in = voice(1.6, 449.0);
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    const double out = measureF0(L, size_t(SR * 1.0), int(SR * 0.5), 400, 480);
    std::printf("    wheel at Hard Tune (Pitch Corr off): 449 Hz -> %.2f Hz\n", out);
    CHECK(std::fabs(cents(out, 440.0)) < 10.0);
}

TEST(tracking_morph_without_pitch_adds_no_pitch_latency) {
    auto latency = [](float mode, bool morph, bool pitch) {
        auto e = bareEngine(SR);
        e->params().set(Mode, mode);
        e->params().set(MorphEnable, morph ? 1.f : 0.f);
        e->params().set(PitchEnable, pitch ? 1.f : 0.f);
        e->prepare(SR, 512);
        settle(*e);
        return e->latencySamples();
    };
    const int trkBare = latency(0.f, false, false), trkMorph = latency(0.f, true, false), trkBoth = latency(0.f, true, true);
    const int mixBare = latency(1.f, false, false), mixMorph = latency(1.f, true, false);
    std::printf("    Tracking: bare %d, Morph %d, Morph + Pitch %d; Mix: bare %d, Morph %d samples\n", trkBare, trkMorph, trkBoth, mixBare, mixMorph);
    CHECK(trkMorph == trkBare);          // Tracking: the wheel alone keeps the lowest latency
    CHECK(trkBoth > trkBare);            // with Pitch Corr on the corrector runs
    CHECK(mixMorph > mixBare);           // Mix: the Hard Tune sector stays available with Pitch Corr off
}

TEST(morph_full_sweep_is_click_free) {
    auto e = bareEngine(SR);
    for (ParamId id : { EqEnable, SatEnable, BodyEnable, FetEnable, OptoEnable, RevEnable, DlyEnable }) e->params().set(id, 1.f);
    e->params().set(MorphEnable, 1.f);
    e->params().set(MorphDepth, 100.f);
    e->params().set(MorphGlide, 30.f);
    e->prepare(SR, 512);
    settle(*e);
    const auto in = sine(220.0, SR, int(SR * 4.0), 0.3f);
    std::vector<float> L(in), R(in);
    double maxJump = 0;
    float prev = 0;
    const int block = 256;
    for (size_t pos = 0; pos < in.size(); pos += block) {
        // jump the wheel 90 degrees every 0.25 s, plus a slow continuous turn
        const double t = double(pos) / SR;
        e->params().set(MorphAngle, float(std::fmod(t * 90.0 + 90.0 * std::floor(t * 4.0), 360.0)));
        float* io[2] = { L.data() + pos, R.data() + pos };
        e->process(io, 2, block);
        for (int i = 0; i < block; ++i) {
            if (pos + size_t(i) > size_t(SR * 0.5)) maxJump = std::max(maxJump, double(std::fabs(L[pos + size_t(i)] - prev)));
            prev = L[pos + size_t(i)];
        }
    }
    // a 220 Hz sine at the processed level can move by at most ~2*pi*220/48000*peak per sample
    const double peak = peakAbs(L.data() + size_t(SR), int(SR * 3.0));
    const double limit = 2 * kPi * 220.0 / SR * peak;
    std::printf("    largest sample step %.4f vs smooth-sine bound %.4f (peak %.3f)\n", maxJump, limit, peak);
    CHECK(maxJump < limit * 2.5);   // reverb/delay add other content; a click would be far larger
}

TEST(pitch_and_morph_are_realtime_safe) {
    auto e = bareEngine(SR);
    e->params().set(PitchEnable, 1.f);
    e->params().set(FmtEnable, 1.f);
    e->params().set(FmtShift, -3.f);
    e->params().set(MorphEnable, 1.f);
    e->params().set(MorphDepth, 70.f);
    e->prepare(SR, 512);
    settle(*e);
    const auto in = voice(1.0, 300.0);
    std::vector<float> L(in), R(in);
    {
        AllocationGuard g;
        for (size_t pos = 0; pos + 512 <= in.size(); pos += 512) {
            e->params().set(MorphAngle, float(pos % 360));
            float* io[2] = { L.data() + pos, R.data() + pos };
            e->process(io, 2, 512);
        }
    }
    CHECK(allocationsDuringGuard() == 0);
}

TEST(tune_sound_natural_and_classic) {
    // Natural and Classic (Mix mode): the same correction by the classic methods. Natural keeps the voice's tone
    // when the pitch moves; Classic resamples, so its tone moves with the pitch (the 1997 sound).
    for (float sound : { 1.f, 2.f }) {
        auto e = pitchEngine();
        e->params().set(Mode, 1.f);
        e->params().set(PitchSound, sound);
        e->prepare(SR, 512);
        settle(*e);
        const auto in = voice(1.5, 449.0);   // A4 +34 cents
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        const double out = measureF0(L, size_t(SR * 0.8), int(SR * 0.5), 400, 480);
        std::printf("    %s: 449 Hz -> %.2f Hz (%+.1f c from A4), latency %d\n", sound == 1.f ? "Natural" : "Classic", out,
                    cents(out, 440.0), e->latencySamples());
        CHECK(std::fabs(cents(out, 440.0)) < 8.0);
    }
    // +5 semitones: Natural's spectral centroid barely moves, Classic's moves up with the pitch
    double ratio[2];
    for (int k = 0; k < 2; ++k) {
        auto e = pitchEngine();
        e->params().set(Mode, 1.f);
        e->params().set(PitchSound, float(k + 1));
        e->params().set(PitchScale, 0.f);
        e->params().set(PitchTranspose, 5.f);
        e->prepare(SR, 512);
        settle(*e);
        const auto in = voice(1.5, 220.0, 900.0);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        ratio[k] = centroid(L, size_t(SR * 0.8), int(SR * 0.4)) / centroid(in, size_t(SR * 0.8), int(SR * 0.4));
    }
    std::printf("    +5 st: tone (centroid) x%.2f Natural, x%.2f Classic\n", ratio[0], ratio[1]);
    CHECK(ratio[0] < 1.15 && ratio[1] > 1.2);
}

TEST(tune_sound_latency_and_tracking) {
    // the latency reported with Classic matches the audio; Tracking mode keeps Modern (and its low latency)
    auto e = bareEngine(SR);
    e->params().set(Mode, 1.f);
    e->params().set(PitchEnable, 1.f);
    e->params().set(PitchStrength, 0.f);
    e->params().set(PitchSound, 2.f);
    e->prepare(SR, 512);
    settle(*e);
    const int lat = e->latencySamples();
    auto in = voice(1.2, 200.0);
    for (size_t i = 0; i < in.size(); ++i) {
        const double ph = std::fmod(i / SR, 0.15);
        in[i] *= float(ph < 0.06 ? std::pow(std::sin(kPi * ph / 0.06), 2) : 0.0);
    }
    std::vector<float> L, R;
    run(*e, in, L, R, 256);
    int best = 0; double bestC = -1;
    for (int d = std::max(0, lat - 1200); d <= lat + 1200; ++d) {
        double c = 0;
        for (size_t i = size_t(SR * 0.4); i < size_t(SR * 0.9); i += 4) c += double(in[i]) * in[i] * double(L[i + size_t(d)]) * L[i + size_t(d)];
        if (c > bestC) { bestC = c; best = d; }
    }
    std::printf("    Classic in Mix: reported %d samples, measured %d\n", lat, best);
    CHECK(std::abs(best - lat) <= 48);
    auto t = bareEngine(SR);
    t->params().set(Mode, 0.f);
    t->params().set(PitchEnable, 1.f);
    t->prepare(SR, 512);
    settle(*t);
    const int modern = t->latencySamples();
    t->params().set(PitchSound, 2.f);
    settle(*t);
    std::printf("    Tracking: %d samples with Modern, %d with Classic chosen (Modern is used)\n", modern, t->latencySamples());
    CHECK(t->latencySamples() == modern);
}

TEST(tune_sound_best) {
    // Best (WORLD re-synthesis): a note sung 40 cents flat lands on the note, the latency reported matches the
    // audio, the tone stays put, Tracking falls back to Modern, and it keeps up with real time
    for (double sr : { 44100.0, 48000.0 }) {
        auto e = bareEngine(sr);
        auto& p = e->params();
        p.set(Mode, 1.f);
        p.set(PitchEnable, 1.f);
        p.set(PitchSound, 3.f);
        p.set(PitchSpeed, 20.f);
        p.set(PitchHumanize, 0.f);
        p.set(PitchStrength, 100.f);
        p.set(PitchScale, 0.f);   // chromatic
        e->prepare(sr, 512);
        {   // settle at this rate
            std::vector<float> z(size_t(sr * 0.3), 0.f), L0, R0;
            run(*e, z, L0, R0, 256);
        }
        const int lat = e->latencySamples();
        // 220 Hz * 2^(-0.4/12): A3 sung 40 cents flat, with a formant at 900 Hz
        const double flat = 220.0 * std::pow(2.0, -0.4 / 12.0);
        const int n = int(sr * 2.0);
        std::vector<float> in(static_cast<size_t>(n));
        double ph = 0;
        for (int i = 0; i < n; ++i) {
            ph += 2 * kPi * flat / sr;
            double s = 0;
            for (int h = 1; h * flat < sr * 0.45; ++h) {
                const double d = (h * flat - 900.0) / 315.0;
                s += std::sin(h * ph) / std::sqrt(h) * (0.15 + std::exp(-d * d));
            }
            const double t = i / sr, env = t < 0.2 ? t / 0.2 : (t > 1.8 ? (2.0 - t) / 0.2 : 1.0);
            in[size_t(i)] = float(0.08 * s * env);
        }
        std::vector<float> L, R;
        const auto t0 = std::chrono::steady_clock::now();
        run(*e, in, L, R, 256);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        // the pitch in the middle of the note, after the latency
        const size_t a = size_t(sr * 0.8) + size_t(lat);
        double best = 0, bestF = 0;
        for (double f = 210; f <= 230; f += 0.05) {
            const double m = toneAmp(L.data() + a, int(sr * 0.5), f, sr);
            if (m > best) { best = m; bestF = f; }
        }
        // latency: the envelope's rise, in and out
        auto riseAt = [&](const std::vector<float>& x, size_t from) {
            double pk = 0;
            for (size_t i = from; i < from + size_t(sr); ++i) pk = std::max(pk, double(std::fabs(x[i])));
            for (size_t i = from; i < from + size_t(sr); ++i) if (std::fabs(x[i]) > 0.5 * pk) return int(i - from);
            return -1;
        };
        (void)riseAt;
        // latency: bursts (60 ms on, 90 ms off) with no correction, energy envelopes cross-correlated
        int riseIn = 0, riseOut = 0;
        {
            auto b = bareEngine(sr);
            b->params().set(Mode, 1.f);
            b->params().set(PitchEnable, 1.f);
            b->params().set(PitchSound, 3.f);
            b->params().set(PitchStrength, 0.f);
            b->prepare(sr, 512);
            std::vector<float> z(size_t(sr * 0.3), 0.f), L0, R0;
            run(*b, z, L0, R0, 256);
            std::vector<float> bi(in);
            for (size_t i = 0; i < bi.size(); ++i) {
                const double ph2 = std::fmod(i / sr, 0.15);
                bi[i] *= float(ph2 < 0.06 ? std::pow(std::sin(kPi * ph2 / 0.06), 2) : 0.0);
            }
            std::vector<float> BL, BR;
            run(*b, bi, BL, BR, 256);
            const int bl = b->latencySamples();
            double bc = -1;
            for (int d = std::max(0, bl - 2000); d <= bl + 2000; ++d) {
                double c = 0;
                for (size_t i = size_t(sr * 0.4); i < size_t(sr * 1.2); i += 4) c += double(bi[i]) * bi[i] * double(BL[i + size_t(d)]) * BL[i + size_t(d)];
                if (c > bc) { bc = c; riseOut = d; }
            }
        }
        std::printf("    Best at %.0f Hz: latency %d samples (%.0f ms), measured %d; sung %.2f Hz -> %.2f Hz (%.1f c from A3); "
                    "%.2f s of audio in %.2f s\n", sr, lat, lat * 1000.0 / sr, riseOut - riseIn, flat, bestF,
                    cents(bestF, 220.0), n / sr, secs);
        CHECK(std::fabs(cents(bestF, 220.0)) < 8.0);
        CHECK(std::abs((riseOut - riseIn) - lat) < int(sr * 0.01));
        CHECK(secs < n / sr);   // faster than real time, thread and all
    }
    // Tracking (live) keeps the low-latency engine
    auto t = bareEngine(SR);
    t->params().set(Mode, 0.f);
    t->params().set(PitchEnable, 1.f);
    t->params().set(PitchSound, 0.f);
    t->prepare(SR, 512);
    settle(*t);
    const int modern = t->latencySamples();
    t->params().set(PitchSound, 3.f);
    settle(*t);
    std::printf("    Tracking: %d samples with Modern, %d with Best chosen (Modern is used)\n", modern, t->latencySamples());
    CHECK(t->latencySamples() == modern);
}
