// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Tests for the shared parameter definitions.
#include <cstddef>
#include "TestHarness.h"
#include "lyricore/params/ParamDefs.h"
#include "lyricore/params/ParameterState.h"

#include <atomic>
#include <cctype>
#include <cstring>
#include <set>
#include <string>
#include <thread>

using namespace lyricore::params;

// Compile-time checks: ids resolve and the enum matches the table.
static_assert(indexOf("global.inputGain") == InputGain, "id/enum mismatch");
static_assert(indexOf("morph.slot") == MorphSlot, "id/enum mismatch");
static_assert(indexOf("does.not.exist") == -1, "lookup must fail for unknown ids");
static_assert(MeterView == 0, "parameter 0 must be the display-only meter.view (MPC nudge quirk)");

TEST(params_table_is_well_formed) {
    std::set<std::string> ids, names;
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        const std::string id = d.id;
        CHECK_MSG(ids.insert(id).second, "duplicate id " + id);
        CHECK_MSG(names.insert(d.name).second, std::string("duplicate display name ") + d.name);

        // id format: lowercase group prefix, a dot, camelCase name, ASCII only
        const auto dot = id.find('.');
        CHECK_MSG(dot != std::string::npos && dot > 0 && dot + 1 < id.size(), "bad id " + id);
        for (char c : id) CHECK_MSG(std::isalnum(static_cast<unsigned char>(c)) || c == '.', "bad char in " + id);

        CHECK_MSG(std::strlen(d.name) <= 12, std::string("name over 12 chars: ") + d.name);
        CHECK_MSG(std::strlen(d.help) > 10, "missing help for " + id);
        CHECK_MSG(d.maxValue > d.minValue, "empty range: " + id);
        CHECK_MSG(d.defaultValue >= d.minValue && d.defaultValue <= d.maxValue, "default out of range: " + id);
        if (d.scale == Scale::Log) CHECK_MSG(d.minValue > 0.f, "log scale needs min > 0: " + id);
        if (d.scale == Scale::Skew) CHECK_MSG(d.skewCentre > d.minValue && d.skewCentre < d.maxValue, "skew centre out of range: " + id);
        if (d.scale == Scale::Choice) {
            CHECK(d.choices != nullptr && d.numChoices >= 2);
            CHECK_NEAR(d.maxValue, d.numChoices - 1, 0.0);
            for (int c = 0; c < d.numChoices; ++c)
                CHECK_MSG(std::strlen(d.choices[c]) <= 12, "choice label over 12 chars in " + id);
        }
        if (d.isDiscrete()) CHECK_MSG(d.smoothingMs == 0.f, "discrete params are crossfaded in DSP, not smoothed: " + id);
    }
    // Parameter 0 must not be automatable or audible.
    CHECK(!kParams[0].has(kAutomatable));
    std::printf("    %d parameters defined\n", int(kNumParams));
}

TEST(params_normalise_round_trip) {
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        for (int s = 0; s <= 200; ++s) {
            const float n = float(s) / 200.f;
            const float v = fromNormalised(d, n);
            CHECK_MSG(v >= d.minValue && v <= d.maxValue, std::string("out of range: ") + d.id);
            const float n2 = toNormalised(d, v);
            const float v2 = fromNormalised(d, n2);
            const float tol = d.isDiscrete() ? 0.f : 1e-4f * (d.maxValue - d.minValue) + 1e-5f * std::fabs(v);
            CHECK_MSG(std::fabs(v - v2) <= tol, std::string("round trip drift: ") + d.id);
        }
        CHECK_NEAR(toNormalised(d, d.minValue), 0.0, 1e-6);
        CHECK_NEAR(toNormalised(d, d.maxValue), 1.0, 1e-6);
        if (d.scale == Scale::Skew) CHECK_NEAR(toNormalised(d, d.skewCentre), 0.5, 1e-4);
        if (d.scale == Scale::Log) {
            const float geoMid = std::sqrt(d.minValue * d.maxValue);
            CHECK_NEAR(toNormalised(d, geoMid), 0.5, 1e-4);
        }
    }
    // Garbage in, sane value out
    CHECK_NEAR(fromNormalised(kParams[InputGain], NAN), 0.0, 1e-4);
    CHECK_NEAR(clampPlain(kParams[InputGain], INFINITY), 0.0, 0.0);   // non-finite -> default
    CHECK_NEAR(clampPlain(kParams[InputGain], 1e9f), 24.0, 0.0);
}

TEST(params_value_text_fits_mpc_screen) {
    char buf[64];
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        for (int s = 0; s <= 100; ++s) {
            const float v = fromNormalised(d, float(s) / 100.f);
            formatValue(d, v, buf, sizeof buf);
            const size_t limit = d.scale == Scale::Choice ? 12 : 8;
            CHECK_MSG(std::strlen(buf) <= limit, std::string(d.id) + " -> '" + buf + "'");
            CHECK_MSG(std::strlen(buf) > 0, std::string("empty text: ") + d.id);
        }
    }
    formatValue(kParams[EqB3Freq], 2500.f, buf, sizeof buf);   CHECK(std::string(buf) == "2.50kHz");
    formatValue(kParams[EqHpfFreq], 80.f, buf, sizeof buf);    CHECK(std::string(buf) == "80Hz");
    formatValue(kParams[InputGain], -3.f, buf, sizeof buf);    CHECK(std::string(buf) == "-3.0dB");
    formatValue(kParams[InputGain], 0.01f, buf, sizeof buf);   CHECK(std::string(buf) == "+0.0dB");
    formatValue(kParams[FetAttack], 0.2f, buf, sizeof buf);    CHECK(std::string(buf) == "200us");
    formatValue(kParams[DuckRelease], 1500.f, buf, sizeof buf);CHECK(std::string(buf) == "1.50s");
    formatValue(kParams[RevType], 1.f, buf, sizeof buf);       CHECK(std::string(buf) == "Plate");
    formatValue(kParams[EqEnable], 1.f, buf, sizeof buf);      CHECK(std::string(buf) == "On");
    formatValue(kParams[PitchTranspose], -5.f, buf, sizeof buf); CHECK(std::string(buf) == "-5st");
}

TEST(params_parse_text) {
    float v = 0.f;
    CHECK(parseValue(kParams[EqB3Freq], "4.5k", v));      CHECK_NEAR(v, 4500.0, 0.01);
    CHECK(parseValue(kParams[EqB3Freq], " 800 Hz", v));   CHECK_NEAR(v, 800.0, 0.01);
    CHECK(parseValue(kParams[DuckRelease], "1.2s", v));   CHECK_NEAR(v, 1200.0, 0.01);
    CHECK(parseValue(kParams[FetAttack], "300us", v));    CHECK_NEAR(v, 0.3, 1e-5);
    CHECK(parseValue(kParams[RevType], "hall", v));       CHECK_NEAR(v, 2.0, 0.0);
    CHECK(parseValue(kParams[RevType], "2", v));          CHECK_NEAR(v, 1.0, 0.0);   // 1-based index
    CHECK(parseValue(kParams[EqEnable], "off", v));       CHECK_NEAR(v, 0.0, 0.0);
    CHECK(parseValue(kParams[EqEnable], "On", v));        CHECK_NEAR(v, 1.0, 0.0);
    CHECK(parseValue(kParams[InputGain], "99", v));       CHECK_NEAR(v, 24.0, 0.0);  // clamped
    CHECK(!parseValue(kParams[InputGain], "loud", v));
    CHECK(!parseValue(kParams[RevType], "spring", v));

    // format -> parse round trip for every continuous parameter
    char buf[64];
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        for (int s = 0; s <= 20; ++s) {
            const float x = fromNormalised(d, float(s) / 20.f);
            formatValue(d, x, buf, sizeof buf);
            float back = 0.f;
            CHECK_MSG(parseValue(d, buf, back), std::string("cannot parse own text '") + buf + "' for " + d.id);
            // Display text is rounded, so allow half a display step (relative for Hz/ms/s, absolute otherwise).
            float tol = 0.f;
            if (!d.isDiscrete()) {
                switch (d.unit) {
                    case Unit::Percent: case Unit::Degrees: case Unit::Cents: tol = 0.51f; break;
                    case Unit::Decibel: tol = std::fabs(x) >= 10.f ? 0.51f : 0.051f; break;
                    case Unit::Hertz: tol = x < 1000.f ? 0.51f : (x < 10000.f ? 5.1f : 51.f); break;
                    case Unit::Milliseconds: tol = x < 1.f ? 0.00051f : (x < 10.f ? 0.051f : (x < 1000.f ? 0.51f : 5.1f)); break;
                    case Unit::Seconds: tol = x < 10.f ? 0.0051f : 0.051f; break;
                    case Unit::Semitones: tol = 0.051f; break;
                    default: tol = x < 10.f ? 0.0051f : 0.051f; break;
                }
            }
            CHECK_MSG(std::fabs(back - x) <= tol, std::string(d.id) + " '" + buf + "'");
        }
    }
}

TEST(parameter_state_delivers_changes) {
    ParameterState st;
    int seen = 0;
    st.forEachChange([&](ParamId, float) { ++seen; });
    CHECK(seen == kNumParams);   // construction marks everything dirty once
    CHECK(!st.hasPendingChanges());

    st.set(EqB2Gain, 4.5f);
    st.set(RevMix, 500.f);          // clamped
    st.setNormalised(PitchKey, 1.f);
    int count = 0;
    st.forEachChange([&](ParamId p, float v) {
        ++count;
        if (p == EqB2Gain) CHECK_NEAR(v, 4.5, 0.0);
        if (p == RevMix)   CHECK_NEAR(v, 100.0, 0.0);
        if (p == PitchKey) CHECK_NEAR(v, 11.0, 0.0);
    });
    CHECK(count == 3);

    // Real-time safety of the audio-thread side
    {
        lyrtest::AllocationGuard g;
        st.set(OutCeiling, -2.f);
        st.forEachChange([&](ParamId, float) {});
        volatile float x = st.get(OutCeiling); (void)x;
    }
}

TEST(parameter_state_concurrent_writer) {
    ParameterState st;
    st.forEachChange([](ParamId, float) {});
    std::atomic<bool> done{false};
    std::thread writer([&] {
        for (int i = 0; i < 200000; ++i) st.set(EqB1Gain, float(i % 37) - 18.f);
        st.set(EqB1Gain, 7.f);
        done = true;
    });
    float last = 0.f;
    bool inRange = true;
    while (!done.load()) {
        st.forEachChange([&](ParamId p, float v) {
            if (p == EqB1Gain) { last = v; if (v < -18.f || v > 18.f) inRange = false; }
        });
    }
    writer.join();
    st.forEachChange([&](ParamId p, float v) { if (p == EqB1Gain) last = v; });
    CHECK(inRange);
    CHECK_NEAR(last, 7.0, 0.0);   // final write is never lost
}
