// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Tests for the polyphase half-band oversampler.
#include <cstddef>
#include "TestHarness.h"
#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Oversampler.h"

#include <cmath>
#include <vector>

using namespace lyricore::dsp;

namespace {
constexpr double kPi = 3.14159265358979323846;

// Runs a signal through up+down (no processing in between) in blocks of varying size.
std::vector<float> roundTrip(Oversampler& os, const std::vector<float>& in, int maxBlock) {
    std::vector<float> out(in.size());
    size_t pos = 0;
    int k = 0;
    static const int sizes[] = { 1, 7, 64, 128, 33, 512, 2 };
    while (pos < in.size()) {
        int n = sizes[k++ % 7];
        if (n > maxBlock) n = maxBlock;
        if (pos + size_t(n) > in.size()) n = int(in.size() - pos);
        const float* ip[1] = { in.data() + pos };
        float* op[1] = { out.data() + pos };
        {
            lyrtest::AllocationGuard g;
            os.upsample(ip, 1, n);
            os.downsample(op, 1, n);
        }
        pos += size_t(n);
    }
    return out;
}

// Amplitude of frequency f in x (single-bin DFT over the whole buffer, Hann window).
double toneAmplitude(const float* x, int n, double f, double sr) {
    double re = 0, im = 0, wsum = 0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (n - 1));
        re += w * x[i] * std::cos(2 * kPi * f * i / sr);
        im -= w * x[i] * std::sin(2 * kPi * f * i / sr);
        wsum += w;
    }
    return 2.0 * std::sqrt(re * re + im * im) / wsum;
}
} // namespace

TEST(oversampler_latency_is_exact) {
    for (auto q : { Oversampler::Quality::LowLatency, Oversampler::Quality::HighQuality }) {
        for (int factor : { 1, 2, 4 }) {
            Oversampler os;
            os.prepare(1, 512, factor, q);
            std::vector<float> imp(400, 0.f);
            imp[10] = 1.f;
            const auto out = roundTrip(os, imp, 512);
            int peak = 0;
            for (int i = 1; i < int(out.size()); ++i) if (std::fabs(out[size_t(i)]) > std::fabs(out[size_t(peak)])) peak = i;
            CHECK_MSG(peak - 10 == os.latencySamples(),
                      "factor " + std::to_string(factor) + ": peak at +" + std::to_string(peak - 10) +
                      ", reported " + std::to_string(os.latencySamples()));
            // linear phase: impulse response symmetric around the peak
            double asym = 0;
            for (int k = 1; k < 40 && peak + k < int(out.size()) && peak - k >= 0; ++k)
                asym = std::fmax(asym, std::fabs(out[size_t(peak + k)] - out[size_t(peak - k)]));
            CHECK_MSG(asym < 1e-5, "impulse response not symmetric (factor " + std::to_string(factor) + ")");
            std::printf("    %s %dx: latency %d samples (%.2f ms @ 44.1k)\n",
                        q == Oversampler::Quality::LowLatency ? "LowLatency " : "HighQuality", factor,
                        os.latencySamples(), os.latencySamples() / 44.1);
        }
    }
}

TEST(oversampler_passband_is_flat) {
    const double sr = 44100.0;
    struct Case { Oversampler::Quality q; double maxFreq; double tolDb; };
    for (const Case& c : { Case{ Oversampler::Quality::LowLatency, 15000.0, 0.1 },
                           Case{ Oversampler::Quality::HighQuality, 19000.0, 0.05 } }) {
        for (int factor : { 2, 4 }) {
            for (double f : { 50.0, 1000.0, 5000.0, 10000.0, c.maxFreq }) {
                Oversampler os;
                os.prepare(1, 512, factor, c.q);
                const int n = 16384;
                std::vector<float> in(static_cast<size_t>(n));
                for (int i = 0; i < n; ++i) in[size_t(i)] = float(0.5 * std::sin(2 * kPi * f * i / sr));
                const auto out = roundTrip(os, in, 512);
                const int skip = 1024;
                const double g = toneAmplitude(out.data() + skip, n - skip, f, sr) /
                                 toneAmplitude(in.data() + skip, n - skip, f, sr);
                CHECK_MSG(std::fabs(gainToDb(float(g))) <= c.tolDb,
                          std::to_string(factor) + "x @ " + std::to_string(int(f)) + " Hz: " + std::to_string(gainToDb(float(g))) + " dB");
            }
        }
    }
}

TEST(oversampler_rejects_images) {
    // Upsample a tone and measure its mirror image at (fs_base - f) inside the 2x stream.
    const double sr = 44100.0;
    for (auto q : { Oversampler::Quality::LowLatency, Oversampler::Quality::HighQuality }) {
        Oversampler os;
        os.prepare(1, 4096, 2, q);
        const int n = 4096;
        const double f = 6000.0;
        std::vector<float> in(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) in[size_t(i)] = float(std::sin(2 * kPi * f * i / sr));
        const float* ip[1] = { in.data() };
        float* const* up = os.upsample(ip, 1, n);
        const double osr = sr * 2;
        const double tone = toneAmplitude(up[0] + 512, 2 * n - 512, f, osr);
        const double image = toneAmplitude(up[0] + 512, 2 * n - 512, sr - f, osr);
        const double rejDb = 20 * std::log10(image / tone + 1e-30);
        const double need = q == Oversampler::Quality::HighQuality ? -95.0 : -75.0;
        std::printf("    %s image rejection at %.0f Hz: %.1f dB\n",
                    q == Oversampler::Quality::HighQuality ? "HighQuality" : "LowLatency ", sr - f, rejDb);
        CHECK(rejDb < need);
        CHECK_NEAR(tone, 1.0, 0.002);
    }
}

TEST(oversampler_suppresses_aliasing_of_nonlinearity) {
    // Hard-clip a 7 kHz tone. Without oversampling the 5th harmonic (35 kHz) folds to 9.1 kHz.
    const double sr = 44100.0, f = 7000.0, alias = 44100.0 - 35000.0;
    auto run = [&](int factor) {
        Oversampler os;
        os.prepare(1, 512, factor, Oversampler::Quality::HighQuality);
        const int n = 16384;
        std::vector<float> in(static_cast<size_t>(n)), out(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) in[size_t(i)] = float(0.9 * std::sin(2 * kPi * f * i / sr));
        for (int pos = 0; pos < n; pos += 512) {
            const float* ip[1] = { in.data() + pos };
            float* op[1] = { out.data() + pos };
            float* const* up = os.upsample(ip, 1, 512);
            for (int i = 0; i < 512 * factor; ++i) up[0][i] = std::fmax(-0.5f, std::fmin(0.5f, up[0][i]));
            os.downsample(op, 1, 512);
        }
        return 20 * std::log10(toneAmplitude(out.data() + 2048, n - 2048, alias, sr) + 1e-30);
    };
    const double a1 = run(1), a4 = run(4);
    std::printf("    alias at %.0f Hz: no oversampling %.1f dBFS, 4x %.1f dBFS\n", alias, a1, a4);
    CHECK(a4 < a1 - 30.0);
}

TEST(oversampler_stereo_channels_independent) {
    Oversampler os;
    os.prepare(2, 256, 2, Oversampler::Quality::LowLatency);
    std::vector<float> l(256, 0.f), r(256, 0.f);
    l[0] = 1.f;
    const float* ip[2] = { l.data(), r.data() };
    float* op[2] = { l.data(), r.data() };
    os.upsample(ip, 2, 256);
    os.downsample(op, 2, 256);
    double rEnergy = 0;
    for (float s : r) rEnergy += double(s) * s;
    CHECK(rEnergy == 0.0);
    CHECK(l[size_t(os.latencySamples())] > 0.5f);   // the delayed impulse arrives on the left only
}
