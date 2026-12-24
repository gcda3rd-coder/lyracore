// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Phase 5: factory presets - library integrity, loading rules, session-restore safety, and every preset
// rendered through the full engine.
#include <cstddef>
#include "TestHarness.h"
#include "TestSignals.h"

#include "lyricore/presets/Presets.h"

#include <set>
#include <string>

using namespace lyricore;
using namespace lyricore::params;
using namespace lyrtest;

namespace {
constexpr double SR = 48000.0;

// Sung phrases (harmonic voice with vibrato) with "s" noise bursts and gaps, about -18 dBFS RMS.
std::vector<float> phraseSignal(double seconds) {
    const int n = int(seconds * SR);
    std::vector<float> v(static_cast<size_t>(n), 0.f);
    uint32_t rng = 12345u;
    double ph = 0;
    for (int i = 0; i < n; ++i) {
        const double t = i / SR, pos = std::fmod(t, 1.5);
        const double f = 196.0 * std::pow(2.0, (std::floor(t / 1.5) * 2.0 + 0.3 * std::sin(2 * kPi * 5.5 * t)) / 12.0);
        ph += 2 * kPi * f / SR;
        double s = 0;
        for (int h = 1; h * f < 12000; ++h) {
            const double d = (h * f - 700.0) / 400.0, d2 = (h * f - 2500.0) / 800.0;
            s += std::sin(h * ph) / h * (0.2 + std::exp(-d * d) + 0.5 * std::exp(-d2 * d2));
        }
        double env = pos < 1.1 ? std::pow(std::sin(kPi * std::min(1.0, pos / 1.1)), 0.3) : 0.0;
        rng = rng * 1664525u + 1013904223u;
        const double noise = (double(rng >> 9) / double(1u << 23) - 0.5);
        const double ess = (pos > 1.1 && pos < 1.25) ? noise * 0.6 : 0.0;
        v[size_t(i)] = float(0.12 * (s * env) + 0.12 * ess);
    }
    return v;
}

double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < b; ++i) s += double(x[i]) * x[i];
    return 10 * std::log10(s / double(b - a) + 1e-30);
}
} // namespace

TEST(preset_library_integrity) {
    CHECK(presets::count() >= 50);
    std::set<std::string> names, cats;
    for (int i = 0; i < presets::count(); ++i) {
        const auto& p = presets::get(i);
        CHECK(names.insert(p.name).second);
        cats.insert(p.category);
        CHECK(std::strlen(p.description) > 10 && p.count > 0);
        for (int k = 0; k < p.count; ++k) {
            CHECK_MSG(p.values[k].id >= 0 && p.values[k].id < kNumParams, std::string(p.name) + ": bad parameter");
            const auto& d = kParams[p.values[k].id];
            CHECK_MSG(clampPlain(d, p.values[k].value) == p.values[k].value || d.isDiscrete(),
                      std::string(p.name) + ": " + d.id + " out of range");
        }
    }
    std::printf("    %d presets in %zu categories\n", presets::count(), cats.size());
    CHECK(cats.size() >= 8);
    CHECK(presets::find("Modern Rap Lead") == 0);
    CHECK(presets::find("No Such Preset") == -1);
}

TEST(preset_load_rules) {
    ParameterState s;
    s.set(PitchKey, 2.f);      // D
    s.set(PitchScale, 2.f);    // minor
    s.set(InputGain, 6.f);
    s.set(NrEnable, 1.f);
    s.set(NrAmount, 70.f);
    s.set(RevMix, 77.f);       // not preserved: goes back to the preset's value
    const int rap = presets::find("Modern Rap Lead");
    presets::apply(s, rap);
    CHECK(s.getInt(PitchKey) == 2 && s.getInt(PitchScale) == 2);
    CHECK_NEAR(s.get(InputGain), 6.f, 1e-6);
    CHECK(s.getBool(NrEnable) && std::fabs(s.get(NrAmount) - 70.f) < 1e-4f);
    CHECK_NEAR(s.get(RevMix), kParams[RevMix].defaultValue, 1e-6);
    CHECK_NEAR(s.get(EqB3Freq), 3200.f, 1e-3);
    // character settings filled in for pitch controls the preset does not list
    CHECK_NEAR(s.get(PitchSpeed), modules::characterProfile(1).speed, 1e-4);
    CHECK(presets::matches(s, rap));
    s.set(FetAmount, 10.f);
    CHECK(!presets::matches(s, rap));
    // a preset that lists a preserved setting sets it anyway (Tracking presets switch to Tracking)
    presets::apply(s, presets::find("Tracking Monitor"));
    CHECK(s.getInt(Mode) == 0);
    // explicit pitch values beat the character's
    presets::apply(s, presets::find("Chipmunk"));
    CHECK_NEAR(s.get(PitchTranspose), 7.f, 1e-6);
    CHECK(!s.getBool(PitchFormantKeep));
}

TEST(restored_settings_survive_character) {
    // A session saved with a character and then hand-edited retune speed must come back exactly.
    auto e = bareEngine(SR);
    e->prepare(SR, 512);
    auto& s = e->params();
    s.setQuiet(PitchCharacter, 3.f);   // Hard Tune, restored quietly
    s.setQuiet(PitchSpeed, 33.f);      // the user's edit
    std::vector<float> z(4096, 0.f), L, R;
    run(*e, z, L, R, 256);
    CHECK_NEAR(s.get(PitchSpeed), 33.f, 1e-4);
    s.set(PitchCharacter, 3.f);        // a host re-sending the same character
    run(*e, z, L, R, 256);
    CHECK_NEAR(s.get(PitchSpeed), 33.f, 1e-4);
    s.set(PitchCharacter, 4.f);        // the user picks a different character: its settings are written
    run(*e, z, L, R, 256);
    CHECK_NEAR(s.get(PitchSpeed), modules::characterProfile(4).speed, 1e-4);
    // loading a preset through the engine keeps the preset's own pitch values
    presets::apply(s, presets::find("Deep Monster"));
    run(*e, z, L, R, 256);
    CHECK_NEAR(s.get(FmtShift), -7.f, 1e-4);
    CHECK_NEAR(s.get(PitchTranspose), -5.f, 1e-4);
}

TEST(every_preset_renders_cleanly) {
    const auto in = phraseSignal(6.0);
    std::printf("    input %.1f dBFS RMS\n", rmsDb(in, 0, in.size()));
    double lo = 1e9, hi = -1e9;
    int clipped = 0;
    for (int i = 0; i < presets::count(); ++i) {
        auto e = bareEngine(SR);
        presets::apply(e->params(), i);
        e->params().set(AutoInput, 0.f);
        e->prepare(SR, 512);
        std::vector<float> L, R;
        run(*e, in, L, R, 256);
        bool finite = true;
        double peak = 0;
        for (size_t k = 0; k < L.size(); ++k) {
            finite = finite && std::isfinite(L[k]) && std::isfinite(R[k]);
            peak = std::max(peak, double(std::max(std::fabs(L[k]), std::fabs(R[k]))));
        }
        const double ceiling = std::pow(10.0, e->params().get(OutCeiling) / 20.0);
        const double level = rmsDb(L, size_t(SR * 1.5), L.size());
        lo = std::min(lo, level); hi = std::max(hi, level);
        if (peak > ceiling * 1.0012) ++clipped;   // true-peak-free sample check, 0.01 dB tolerance
        CHECK_MSG(finite, std::string(presets::get(i).name) + ": non-finite output");
        CHECK_MSG(level > -40.0 && level < -3.0, std::string(presets::get(i).name) + ": level " + std::to_string(level));
    }
    std::printf("    output levels across all presets: %.1f to %.1f dBFS RMS; over the ceiling: %d\n", lo, hi, clipped);
    CHECK(clipped == 0);
}

TEST(preset_switching_is_click_free_and_realtime_safe) {
    const auto in = sine(220.0, SR, int(SR * 6.0), 0.2f);
    auto e = bareEngine(SR);
    presets::apply(e->params(), 0);
    e->prepare(SR, 512);
    std::vector<float> L(in), R(in);
    double maxJump = 0;
    float prev = 0;
    int switches = 0;
    {
        AllocationGuard g;
        for (size_t pos = 0; pos + 256 <= in.size(); pos += 256) {
            if (pos % size_t(SR * 0.25) < 256 && pos > 0) {
                presets::apply(e->params(), (switches * 7) % presets::count());   // jump around the library
                ++switches;
            }
            float* io[2] = { L.data() + pos, R.data() + pos };
            e->process(io, 2, 256);
            for (int i = 0; i < 256; ++i) {
                if (pos > size_t(SR * 0.3)) maxJump = std::max(maxJump, double(std::fabs(L[pos + size_t(i)] - prev)));
                prev = L[pos + size_t(i)];
            }
        }
    }
    CHECK(allocationsDuringGuard() == 0);
    std::printf("    %d preset changes while playing: largest sample step %.3f\n", switches, maxJump);
    CHECK(maxJump < 0.25);
}

TEST(presets_are_distinct) {
    ParameterState a, b;
    int same = 0;
    for (int i = 0; i < presets::count(); ++i)
        for (int j = i + 1; j < presets::count(); ++j) {
            presets::apply(a, i);
            presets::apply(b, j);
            bool eq = true;
            for (int k = 0; k < kNumParams && eq; ++k) eq = a.get(ParamId(k)) == b.get(ParamId(k));
            same += eq;
        }
    CHECK(same == 0);
}
