// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Offline renderer: runs a WAV file through the Lyricore engine.
//
//   lyricore_render in.wav out.wav [--start sec] [--length sec] [--block n] [--tempo bpm] [id=value ...]
//
// Parameter values are plain values in the parameter's own units, or choice names:
//   global.inputGain=18  rev.enable=on  rev.type=Plate  dly.division=1/8
// Reads 16/24/32-bit PCM and 32-bit float WAV; writes 24-bit PCM at the input sample rate.
// Prints a report: levels in/out, gain reduction statistics, latency, speed.
#include <cstddef>
#include "lyricore/dsp/Decibels.h"
#include "lyricore/engine/Engine.h"
#include "lyricore/modules/PitchModule.h"
#include "lyricore/presets/Presets.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace lyricore;

namespace {

struct Audio { int channels = 0, rate = 0; std::vector<float> data; };   // interleaved

uint32_t rd32(const unsigned char* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t rd16(const unsigned char* p) { return uint16_t(p[0] | p[1] << 8); }

bool readWav(const char* path, Audio& a) {
    FILE* f = std::fopen(path, "rb");
    if (!f) { std::perror(path); return false; }
    std::vector<unsigned char> b;
    unsigned char tmp[65536];
    size_t got;
    while ((got = std::fread(tmp, 1, sizeof tmp, f)) > 0) b.insert(b.end(), tmp, tmp + got);
    std::fclose(f);
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) {
        std::fprintf(stderr, "%s: not a RIFF/WAVE file\n", path);
        return false;
    }
    int fmt = 0, bits = 0;
    size_t pos = 12;
    while (pos + 8 <= b.size()) {
        const uint32_t len = rd32(&b[pos + 4]);
        const unsigned char* c = &b[pos + 8];
        if (!std::memcmp(&b[pos], "fmt ", 4)) {
            fmt = rd16(c);
            a.channels = rd16(c + 2);
            a.rate = int(rd32(c + 4));
            bits = rd16(c + 14);
            if (fmt == 0xFFFE && len >= 26) fmt = rd16(c + 24);   // WAVE_FORMAT_EXTENSIBLE sub-format
        } else if (!std::memcmp(&b[pos], "data", 4)) {
            const size_t avail = std::min<size_t>(len, b.size() - pos - 8);
            const int bytes = bits / 8;
            if (!a.channels || !bytes) break;
            const size_t count = avail / size_t(bytes);
            a.data.resize(count);
            for (size_t i = 0; i < count; ++i) {
                const unsigned char* s = c + i * size_t(bytes);
                float v = 0.f;
                if (fmt == 3 && bits == 32) { std::memcpy(&v, s, 4); }
                else if (bits == 16) v = float(int16_t(rd16(s))) / 32768.f;
                else if (bits == 24) { int32_t x = int32_t(s[0] | s[1] << 8 | s[2] << 16); if (x & 0x800000) x -= 0x1000000; v = float(x) / 8388608.f; }
                else if (bits == 32) v = float(int32_t(rd32(s))) / 2147483648.f;
                a.data[i] = v;
            }
            return true;
        }
        pos += 8 + len + (len & 1);
    }
    std::fprintf(stderr, "%s: unsupported or missing data (format %d, %d bits)\n", path, fmt, bits);
    return false;
}

bool writeWav(const char* path, const Audio& a) {
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::perror(path); return false; }
    const uint32_t dataBytes = uint32_t(a.data.size() * 3);
    auto w32 = [&](uint32_t v) { unsigned char p[4] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24) }; std::fwrite(p, 1, 4, f); };
    auto w16 = [&](uint16_t v) { unsigned char p[2] = { uint8_t(v), uint8_t(v >> 8) }; std::fwrite(p, 1, 2, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(1); w16(uint16_t(a.channels)); w32(uint32_t(a.rate));
    w32(uint32_t(a.rate * a.channels * 3)); w16(uint16_t(a.channels * 3)); w16(24);
    std::fwrite("data", 1, 4, f); w32(dataBytes);
    for (float v : a.data) {
        const double c = std::fmax(-1.0, std::fmin(1.0, double(v)));
        int32_t x = int32_t(std::lround(c * 8388607.0));
        unsigned char p[3] = { uint8_t(x), uint8_t(x >> 8), uint8_t(x >> 16) };
        std::fwrite(p, 1, 3, f);
    }
    std::fclose(f);
    return true;
}

bool setParam(engine::Engine& e, const std::string& arg) {
    const auto eq = arg.find('=');
    if (eq == std::string::npos) return false;
    const std::string id = arg.substr(0, eq), val = arg.substr(eq + 1);
    const int idx = params::indexOf(id.c_str());
    if (idx < 0) { std::fprintf(stderr, "unknown parameter id: %s\n", id.c_str()); return false; }
    float v = 0.f;
    if (!params::parseValue(params::kParams[idx], val.c_str(), v)) { std::fprintf(stderr, "bad value for %s: %s\n", id.c_str(), val.c_str()); return false; }
    e.params().set(static_cast<params::ParamId>(idx), v);
    if (idx == params::PitchCharacter) {
        // Choosing a vocal character writes its settings, as the interface does when you pick one.
        // (A saved session restores the written settings instead, so later edits are kept.)
        // Settings given after pitch.character on the command line override these.
        using namespace params;
        const auto& ch = modules::characterProfile(int(v + 0.5f));
        auto& s = e.params();
        s.set(PitchSpeed, ch.speed); s.set(PitchHumanize, ch.humanize); s.set(PitchTransition, ch.transition);
        s.set(PitchStrength, ch.strength); s.set(PitchMode, float(ch.mode)); s.set(PitchFormantKeep, ch.keepFormant ? 1.f : 0.f);
        s.set(FmtEnable, ch.formantOn ? 1.f : 0.f); s.set(FmtShift, ch.formantShift);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--list-presets") == 0) {
            for (int k = 0; k < presets::count(); ++k)
                std::printf("%-24s %-9s %s\n", presets::get(k).name, presets::get(k).category, presets::get(k).description);
            return 0;
        }
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s in.wav out.wav [--start sec] [--length sec] [--block n] [--tempo bpm] [--preset name] [id=value ...]\n       (--list-presets prints the factory presets; settings after --preset override it)\n", argv[0]);
        return 2;
    }
    Audio in;
    if (!readWav(argv[1], in)) return 1;
    double start = 0, length = -1, tempo = 120;
    int block = 256;
    auto eng = std::make_unique<engine::Engine>();
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--start" && i + 1 < argc) start = std::atof(argv[++i]);
        else if (a == "--length" && i + 1 < argc) length = std::atof(argv[++i]);
        else if (a == "--block" && i + 1 < argc) block = std::max(1, std::atoi(argv[++i]));
        else if (a == "--tempo" && i + 1 < argc) tempo = std::atof(argv[++i]);
        else if (a == "--preset" && i + 1 < argc) {
            const int pi = presets::find(argv[++i]);
            if (pi < 0) { std::fprintf(stderr, "unknown preset: %s\n", argv[i]); return 2; }
            presets::apply(eng->params(), pi);
        }

        else if (!setParam(*eng, a)) return 2;
    }
    const int ch = in.channels;
    const size_t frames = in.data.size() / size_t(ch);
    const size_t s0 = std::min(frames, size_t(start * in.rate));
    const size_t s1 = length > 0 ? std::min(frames, s0 + size_t(length * in.rate)) : frames;

    eng->setTempo(tempo);
    eng->prepare(in.rate, block);
    const int lat = eng->latencySamples();

    // Process with the latency removed: feed `lat` extra samples of silence and drop the first `lat`.
    const size_t n = s1 - s0, total = n + size_t(lat);
    std::vector<float> L(total, 0.f), R(total, 0.f);
    for (size_t i = 0; i < n; ++i) {
        L[i] = in.data[(s0 + i) * size_t(ch)];
        R[i] = in.data[(s0 + i) * size_t(ch) + (ch > 1 ? 1 : 0)];
    }
    double inPeak = 0, inSq = 0;
    for (size_t i = 0; i < n; ++i) { inPeak = std::fmax(inPeak, std::fabs(double(L[i]))); inSq += 0.5 * (double(L[i]) * double(L[i]) + double(R[i]) * double(R[i])); }

    double grSum[4] = {}, grMin[4] = {};
    long grN = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t pos = 0; pos < total; pos += size_t(block)) {
        const int m = int(std::min<size_t>(size_t(block), total - pos));
        float* io[2] = { L.data() + pos, R.data() + pos };
        eng->process(io, 2, m);
        auto& mt = eng->meters();
        const float g[4] = { mt.fet.read(), mt.opto.read(), mt.deEsser.read(), mt.limiter.read() };
        for (int k = 0; k < 4; ++k) { grSum[k] += double(g[k]); grMin[k] = std::fmin(grMin[k], double(g[k])); }
        ++grN;
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    Audio out;
    out.channels = 2;
    out.rate = in.rate;
    out.data.resize(n * 2);
    double outPeak = 0, outSq = 0;
    size_t clipped = 0;
    for (size_t i = 0; i < n; ++i) {
        const float l = L[i + size_t(lat)], r = R[i + size_t(lat)];
        out.data[2 * i] = l;
        out.data[2 * i + 1] = r;
        outPeak = std::fmax(outPeak, std::fmax(std::fabs(double(l)), std::fabs(double(r))));
        outSq += 0.5 * (double(l) * double(l) + double(r) * double(r));
        if (std::fabs(l) >= 1.f || std::fabs(r) >= 1.f) ++clipped;
    }
    if (!writeWav(argv[2], out)) return 1;

    auto db = [](double v) { return v > 0 ? 20 * std::log10(v) : -120.0; };
    std::printf("rendered %.1f s at %d Hz, latency %d samples, %.1fx faster than real time\n",
                double(n) / in.rate, in.rate, lat, (double(n) / in.rate) / secs);
    std::printf("input : peak %6.1f dBFS, RMS %6.1f dBFS\n", db(inPeak), db(std::sqrt(inSq / double(n))));
    std::printf("output: peak %6.1f dBFS, RMS %6.1f dBFS, clipped samples %zu\n", db(outPeak), db(std::sqrt(outSq / double(n))), clipped);
    const char* names[4] = { "FET", "Opto", "De-esser", "Limiter" };
    for (int k = 0; k < 4; ++k) std::printf("GR %-9s average %5.1f dB, deepest %5.1f dB\n", names[k], grSum[k] / double(grN), grMin[k]);
    return 0;
}
