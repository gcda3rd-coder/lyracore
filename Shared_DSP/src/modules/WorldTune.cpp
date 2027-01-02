// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Tune Sound "Best" (see WorldTune.h). Timeline: chunk k covers input samples [kC, (k+1)C). It is analysed once the
// input reaches (k+1)C + A (the look-ahead the analysis windows need), its frames go to WORLD's streaming
// synthesiser, and the synthesiser's output for a chunk is complete once the next chunk's frames are in. So a
// sample is ready 3C + A after it came in; one more chunk of margin absorbs the worker's timing.
#include "lyricore/modules/WorldTune.h"
#include "lyricore/modules/PitchModule.h"

#include "world/cheaptrick.h"
#include "world/d4c.h"
#include "world/synthesisrealtime.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace lyricore::modules {

namespace {
constexpr double kPeriodMs = 5.0;   // one analysis frame every 5 ms
constexpr int kPool = 512;          // frames kept for the synthesiser (2.56 s), reused in a ring
}

struct WorldTune::Impl {
    // fixed after prepare()
    double sr = 44100.0;
    int fs = 44100, C = 1024, A = 1536, B = 2048, W = 2048, ring = 1 << 17, mask = (1 << 17) - 1;
    int fftSize = 2048, bins = 1025, latency = 0;
    double frameSamples = 220.5;
    // input (audio thread writes, worker reads)
    std::vector<float> in;
    std::atomic<int64_t> written{0};
    // output (worker writes, audio thread reads)
    std::vector<float> out;
    std::atomic<int64_t> ready{0};
    int64_t readPos = 0;
    // worker state
    std::thread worker;
    std::mutex m;   // held by the worker while it works on a chunk, and by reset()
    std::condition_variable wake, done;
    std::atomic<bool> quit{false};
    int64_t nextChunk = 0, nextFrame = 0, synthBase = 0, synthPos = 0;
    bool synthOn = false;
    WorldSynthesizer synth{};
    std::vector<double> f0Pool, f0Orig;
    std::vector<std::vector<double>> specPool, aperPool;
    std::vector<double*> specPtr, aperPtr;
    std::vector<double> x;                 // the analysis buffer of a chunk
    std::vector<float> detBuf;
    PitchDetector det;
    CheapTrickOption cto{};
    D4COption d4o{};
    // correction state (worker)
    float curNote = -1.f, center = 0.f, corrSm = 0.f;
    int unvoicedFrames = 0;
    // settings
    std::mutex sm;
    Settings s, pending;
    std::atomic<bool> dirty{false};
    std::atomic<float>* outHz = nullptr;
    std::atomic<float>* outCents = nullptr;

    ~Impl() { stop(); freeSynth(); }

    void stop() {
        quit.store(true);
        wake.notify_all();
        if (worker.joinable()) worker.join();
        quit.store(false);
    }
    void freeSynth() { if (synthOn) { DestroySynthesizer(&synth); synthOn = false; } }

    void prepare(double rate) {
        stop();
        freeSynth();
        sr = rate;
        fs = int(std::lround(rate));
        const int scale = rate > 100000.0 ? 4 : (rate > 50000.0 ? 2 : 1);
        C = 1024 * scale; A = 1536 * scale; B = 2048 * scale; W = 2048 * scale;
        latency = 4 * C + A;
        ring = 1 << 17;
        while (ring < 16 * (B + C + A)) ring <<= 1;
        mask = ring - 1;
        in.assign(size_t(ring), 0.f);
        out.assign(size_t(ring), 0.f);
        frameSamples = kPeriodMs * 0.001 * rate;
        InitializeCheapTrickOption(fs, &cto);
        cto.f0_floor = 70.0;
        cto.fft_size = GetFFTSizeForCheapTrick(fs, &cto);
        fftSize = cto.fft_size;
        bins = fftSize / 2 + 1;
        InitializeD4COption(&d4o);
        f0Pool.assign(size_t(kPool), 0.0);
        f0Orig.assign(size_t(kPool), 0.0);
        specPool.assign(size_t(kPool), std::vector<double>(size_t(bins), 0.0));
        aperPool.assign(size_t(kPool), std::vector<double>(size_t(bins), 0.0));
        specPtr.resize(size_t(kPool));
        aperPtr.resize(size_t(kPool));
        for (int i = 0; i < kPool; ++i) { specPtr[size_t(i)] = specPool[size_t(i)].data(); aperPtr[size_t(i)] = aperPool[size_t(i)].data(); }
        x.assign(size_t(B + C + A), 0.0);
        detBuf.assign(size_t(W), 0.f);
        det.prepare(W);
        InitializeSynthesizer(fs, kPeriodMs, fftSize, 256, 64, &synth);
        synthOn = true;
        resetState();
        worker = std::thread([this] { run(); });
    }

    void resetState() {
        std::fill(in.begin(), in.end(), 0.f);
        std::fill(out.begin(), out.end(), 0.f);
        written.store(0);
        ready.store(0);
        readPos = 0;
        nextChunk = nextFrame = synthBase = synthPos = 0;
        curNote = -1.f; center = 0.f; corrSm = 0.f; unvoicedFrames = 0;
        if (synthOn) RefreshSynthesizer(&synth);
    }

    void reset() {
        std::unique_lock<std::mutex> lk(m);   // waits for the chunk being worked on (a few ms)
        resetState();
    }

    float sample(int64_t pos) const { return pos < 0 ? 0.f : in[size_t(pos & mask)]; }

    int nearest(float mm, const Settings& st) const {
        const int base = int(std::lround(mm));
        const bool useMidi = st.midi && st.guide && st.guide->any();
        for (int d = 0; d <= 12; ++d)
            for (int sgn : { 1, -1 }) {
                const int n = base + sgn * d, other = base - sgn * d;
                const int cand = std::fabs(float(other) - mm) < std::fabs(float(n) - mm) ? other : n;
                for (int k : { cand, cand == n ? other : n }) {
                    bool ok;
                    if (useMidi) {
                        ok = false;
                        for (int oct = -5; oct <= 5 && !ok; ++oct) ok = st.guide->held(((k % 12) + 12) % 12 + 60 + 12 * oct);
                    } else {
                        ok = (st.scaleMask >> (((k - st.key) % 12 + 12) % 12)) & 1u;
                    }
                    if (ok) return k;
                }
                if (d == 0) break;
            }
        return base;
    }

    // the pitch a frame is moved to (Hz), from the pitch it was sung at
    double corrected(double hz, const Settings& st) {
        if (hz <= 0) {
            if (++unvoicedFrames > 30) { curNote = -1.f; corrSm *= 0.9f; }   // 150 ms of no voice: a new phrase
            return 0.0;
        }
        unvoicedFrames = 0;
        const float mm = 69.f + 12.f * float(std::log2(hz / 440.0));
        float corr = 0.f;
        if (st.tune) {
            if (curNote < 0.f || std::fabs(mm - curNote) > 0.62f) { curNote = float(nearest(mm, st)); center = mm; }
            const float ca = 1.f - std::exp(-float(kPeriodMs) / 150.f);   // the note's own centre, slowly
            center += (mm - center) * ca;
            const float hum = st.robotic ? 0.f : st.humanize;
            corr = ((curNote - center) + (1.f - hum) * (center - mm)) * st.strength;
        }
        const float speed = st.robotic ? 0.f : st.speedMs;
        const float a = speed <= 0.5f ? 1.f : 1.f - std::exp(-float(kPeriodMs) / speed);
        corrSm += (corr - corrSm) * a;
        if (outCents) outCents->store(corrSm * 100.f, std::memory_order_relaxed);
        return hz * std::pow(2.0, double(corrSm + st.transpose) / 12.0);
    }

    void work(int64_t k) {
        Settings st;
        { std::lock_guard<std::mutex> g(sm); st = s; }
        const int64_t c0 = k * C, c1 = c0 + C, b0 = c0 - B;
        const int xlen = B + C + A;
        for (int i = 0; i < xlen; ++i) x[size_t(i)] = double(sample(b0 + i));
        // the frames whose time falls in this chunk
        const int64_t j0 = nextFrame;
        int64_t j1 = j0;
        while (double(j1) * frameSamples < double(c1)) ++j1;
        const int nf = int(j1 - j0);
        if (nf <= 0) return;
        std::vector<double> times(static_cast<size_t>(nf)), f0(static_cast<size_t>(nf));
        for (int q = 0; q < nf; ++q) {
            const double centre = double(j0 + q) * frameSamples;   // samples, on the stream
            times[size_t(q)] = (centre - double(b0)) / sr;
            // pitch: McLeod detector on a window around the frame
            const int64_t w0 = int64_t(std::lround(centre)) - W / 2;
            double e = 0;
            for (int i = 0; i < W; ++i) { const float v = sample(w0 + i); detBuf[size_t(i)] = v; e += double(v) * v; }
            float clarity = 0.f;
            float hz = 0.f;
            if (std::sqrt(e / W) > 0.0018)   // about -55 dBFS: quieter is silence
                hz = det.detect(detBuf.data(), W, sr, st.minHz, st.maxHz, clarity);
            f0[size_t(q)] = (hz > 0.f && clarity > 0.7f) ? double(hz) : 0.0;
        }
        // tone and breath at the measured pitch, frame by frame, into the pool
        const int p0 = int(j0 % kPool);
        for (int q = 0; q < nf; ) {
            const int p = (p0 + q) % kPool;
            const int run = std::min(nf - q, kPool - p);   // contiguous in the pool
            CheapTrick(x.data(), xlen, fs, times.data() + q, f0.data() + q, run, &cto, specPtr.data() + p);
            D4C(x.data(), xlen, fs, times.data() + q, f0.data() + q, run, fftSize, &d4o, aperPtr.data() + p);
            for (int r = 0; r < run; ++r) {
                f0Orig[size_t(p + r)] = f0[size_t(q + r)];
                f0Pool[size_t(p + r)] = corrected(f0[size_t(q + r)], st);
                // the tone's frequency axis stretched: by the formant shift, and with Formant Keep off also by the
                // pitch move itself (then the tone travels with the pitch)
                double fmt = double(st.formantShift);
                if (!st.keepFormant) fmt += st.tune || st.transpose != 0.f ? double(corrSm + st.transpose) : 0.0;
                if (std::fabs(fmt) > 1e-3) {
                    auto& sp = specPool[size_t(p + r)];
                    std::vector<double> src(sp);
                    const double fac = std::pow(2.0, fmt / 12.0);
                    for (int b = 0; b < bins; ++b) {
                        const double pos = b / fac;
                        const int i0 = std::min(bins - 2, int(pos));
                        const double fr = std::min(1.0, pos - i0);
                        sp[size_t(b)] = pos >= bins - 1 ? src[size_t(bins - 1)] : src[size_t(i0)] * (1 - fr) + src[size_t(i0 + 1)] * fr;
                    }
                }
            }
            if (outHz) outHz->store(float(f0[size_t(q + run - 1)]), std::memory_order_relaxed);
            // to the synthesiser, then take everything it can make
            if (!AddParameters(f0Pool.data() + p, run, specPtr.data() + p, aperPtr.data() + p, &synth)) {
                RefreshSynthesizer(&synth);   // its queue was full: start it again from here
                synthBase = synthPos = int64_t(std::llround(double(j0 + q) * frameSamples));
                AddParameters(f0Pool.data() + p, run, specPtr.data() + p, aperPtr.data() + p, &synth);
            }
            q += run;
        }
        nextFrame = j1;
        while (Synthesis2(&synth)) {
            for (int i = 0; i < synth.buffer_size; ++i) out[size_t((synthPos + i) & mask)] = float(synth.buffer[i]);
            synthPos += synth.buffer_size;
        }
        if (IsLocked(&synth)) {
            RefreshSynthesizer(&synth);
            synthBase = synthPos = int64_t(std::llround(double(nextFrame) * frameSamples));
        }
        ready.store(synthPos, std::memory_order_release);
    }

    void run() {
        std::unique_lock<std::mutex> lk(m);
        while (!quit.load()) {
            const int64_t need = (nextChunk + 1) * C + A;
            if (written.load(std::memory_order_acquire) >= need) {
                work(nextChunk++);
                done.notify_all();
                continue;
            }
            wake.wait_for(lk, std::chrono::milliseconds(20));
        }
    }
};

WorldTune::WorldTune() : impl_(std::make_unique<Impl>()) { impl_->outHz = &outHz_; impl_->outCents = &outCents_; }
WorldTune::~WorldTune() = default;

void WorldTune::prepare(double sampleRate) {
    impl_->prepare(sampleRate);
    latency_ = impl_->latency;
}

void WorldTune::reset() noexcept { impl_->reset(); }

void WorldTune::set(const Settings& s) noexcept {
    std::unique_lock<std::mutex> g(impl_->sm, std::try_to_lock);
    if (g.owns_lock()) impl_->s = s;   // busy: the next block sets it
}

void WorldTune::process(const float* inp, float* outp, int n) noexcept {
    auto& d = *impl_;
    int64_t t = d.written.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) d.in[size_t((t + i) & d.mask)] = inp[i];
    t += n;
    d.written.store(t, std::memory_order_release);
    d.wake.notify_one();
    for (int i = 0; i < n; ++i) {
        const int64_t o = t - n + i - latency_;   // the stream sample this output is
        if (o < 0) { outp[i] = 0.f; continue; }
        if (o >= d.ready.load(std::memory_order_acquire)) {
            // not made yet: wait a little (offline rendering runs faster than real time)
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
            while (o >= d.ready.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < until) {
                d.wake.notify_one();
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
        }
        outp[i] = o < d.ready.load(std::memory_order_acquire) && o >= d.synthBase ? d.out[size_t(o & d.mask)] : d.sample(o);
    }
}

} // namespace lyricore::modules
