// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// CPU of the MPC edition per preset, Mix and Tracking, 44.1 kHz, 128-frame blocks, on a vocal recording
// (stereo float32 raw at 44.1 kHz). Prints % of one core of the machine it runs on.
//   bench_mpc <vocal.f32> [seconds]
#include <cstddef>
#include "../Lyricore/src/LyricoreMPC.cpp"

#include <chrono>
#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: bench_mpc vocal.f32 [seconds]\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<float> in((std::istreambuf_iterator<char>(f)), {});
    std::vector<float> data(in.size() / 4 * 0);
    {   std::ifstream g(argv[1], std::ios::binary | std::ios::ate); const auto sz = size_t(g.tellg()); g.seekg(0);
        data.resize(sz / 4); g.read(reinterpret_cast<char*>(data.data()), std::streamsize(sz)); }
    const double seconds = argc > 2 ? std::atof(argv[2]) : 10.0;
    const int frames = std::min(int(data.size() / 2), int(seconds * 44100));
    const int B = 128;
    std::vector<float> L(B), R(B);
    float* io[2] = { L.data(), R.data() };
    double worstMix = 0, worstTrk = 0, sumMix = 0, sumTrk = 0;
    std::string worstMixName, worstTrkName;
    std::printf("%-28s %8s %8s\n", "preset", "Mix %", "Track %");
    const char* only = std::getenv("PRESET");   // optional: one preset by name (for profiling)
    for (int pr = 0; pr < lpre::count(); ++pr) {
        if (only != nullptr && std::strcmp(only, lpre::get(pr).name) != 0) continue;
        double pct[2] = { 0, 0 };
        for (int mode = 1; mode >= 0; --mode) {   // 1 = Mix, 0 = Tracking
            LyricoreMPC p;
            p.internalSetSampleRate(44100.0); p.internalSetBlockSize(B); p.internalResume();
            p.set(LyricoreMPC::kPreset, float(pr));
            p.set(LyricoreMPC::mpcOf(lp::Mode), float(mode));
            for (int w = 0; w < 200; ++w) { std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); p.internalProcess(io, io, B); }
            const auto t0 = std::chrono::steady_clock::now();
            for (int pos = 0; pos + B <= frames; pos += B) {
                for (int i = 0; i < B; ++i) { L[size_t(i)] = data[size_t(2 * (pos + i))]; R[size_t(i)] = data[size_t(2 * (pos + i) + 1)]; }
                p.internalProcess(io, io, B);
            }
            const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            pct[mode] = 100.0 * el / (double(frames) / 44100.0);
        }
        std::printf("%-28s %8.2f %8.2f\n", lpre::get(pr).name, pct[1], pct[0]);
        sumMix += pct[1]; sumTrk += pct[0];
        if (pct[1] > worstMix) { worstMix = pct[1]; worstMixName = lpre::get(pr).name; }
        if (pct[0] > worstTrk) { worstTrk = pct[0]; worstTrkName = lpre::get(pr).name; }
    }
    if (only != nullptr) return 0;
    std::printf("\naverage: Mix %.2f%%, Tracking %.2f%%\nworst:   Mix %.2f%% (%s), Tracking %.2f%% (%s)\n",
                sumMix / lpre::count(), sumTrk / lpre::count(), worstMix, worstMixName.c_str(), worstTrk, worstTrkName.c_str());
    return 0;
}
