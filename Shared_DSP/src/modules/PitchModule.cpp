// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/modules/PitchModule.h"
#include "lyricore/modules/WorldTune.h"

#include "lyricore/dsp/Dynamics.h"

#include <algorithm>
#include <cmath>

namespace lyricore::modules {

using namespace params;

namespace {
constexpr double kPi = 3.14159265358979323846;
inline float clampf(float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }

// Allowed semitones above the key root, one bit per semitone (order = ParamChoices kScale).
constexpr uint16_t kScaleMasks[11] = {
    0xFFF,                                                          // Chromatic
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   // Major
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),   // Minor
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),   // Harmonic minor
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),   // Melodic minor
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                         // Major pentatonic
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                        // Minor pentatonic
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),             // Blues
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),  // Dorian
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),  // Mixolydian
    (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),  // Phrygian
};

constexpr CharacterProfile kCharacters[14] = {
    //  speed  hum  trans strength mode keepF  fmtOn  fmtShift
    { 60.f, 60.f, 80.f, 70.f, 0, true, false, 0.f },    // Natural
    { 25.f, 30.f, 40.f, 90.f, 0, true, false, 0.f },    // Modern Rap
    { 10.f, 15.f, 25.f, 100.f, 0, true, false, 0.f },   // Melodic Rap
    { 0.f, 0.f, 0.f, 100.f, 0, true, false, 0.f },      // Hard Tune
    { 35.f, 45.f, 60.f, 90.f, 0, true, false, 0.f },    // R&B
    { 20.f, 25.f, 40.f, 95.f, 0, true, false, 0.f },    // Pop
    { 0.f, 0.f, 0.f, 100.f, 1, true, false, 0.f },      // Robotic
    { 80.f, 70.f, 120.f, 60.f, 0, true, false, 0.f },   // Vintage
    { 40.f, 40.f, 60.f, 90.f, 0, true, true, -3.f },    // Deep Vocal
    { 30.f, 35.f, 50.f, 90.f, 0, true, true, 2.f },     // Bright Vocal
    { 80.f, 40.f, 80.f, 70.f, 0, true, false, 0.f },    // Subtle: fixes the odd note
    { 40.f, 30.f, 60.f, 100.f, 0, true, false, 0.f },   // Smooth
    { 0.f, 0.f, 0.f, 100.f, 0, true, false, 0.f, 2 },   // Hard Snap: the T-Pain snap, Classic sound
    { 0.f, 0.f, 0.f, 100.f, 0, true, false, 0.f, 2, 0 },   // Classic 1998: Classic sound, chromatic (every semitone)
};
} // namespace

const CharacterProfile& characterProfile(int index) noexcept {
    return kCharacters[index < 0 ? 0 : (index > 13 ? 13 : index)];
}

// ============================================================== PitchDetector
void PitchDetector::prepare(int maxWindow) {
    for (int h = 0; h < 2; ++h) {
        const int M = h == 0 ? maxWindow : maxWindow / 2;   // window W = M; transform length N = 2M
        half_[h].fft.prepare(M);
        half_[h].cosN.assign(size_t(M + 1), 0.f);
        half_[h].sinN.assign(size_t(M + 1), 0.f);
        for (int k = 0; k <= M; ++k) {
            const double a = -2.0 * kPi * k / (2.0 * M);
            half_[h].cosN[size_t(k)] = float(std::cos(a));
            half_[h].sinN[size_t(k)] = float(std::sin(a));
        }
    }
    re_.assign(size_t(maxWindow + 1), 0.f);
    im_.assign(size_t(maxWindow + 1), 0.f);
    nsdf_.assign(size_t(maxWindow), 0.f);
}

float PitchDetector::detect(const float* x, int W, double sr, float minHz, float maxHz, float& clarity) noexcept {
    clarity = 0.f;
    const int N = 2 * W, M = W;
    const Half* hf = M == half_[0].fft.size() ? &half_[0] : (M == half_[1].fft.size() ? &half_[1] : nullptr);
    if (!hf) return 0.f;
    double energy = 0.0;
    for (int i = 0; i < W; ++i) energy += double(x[i]) * double(x[i]);
    if (energy / W < 1e-8) return 0.f;   // below about -80 dBFS: silence

    // Autocorrelation r(tau) = IFFT_N(|FFT_N(x)|^2), x zero-padded to N = 2W (so it is not circular), with M-point
    // complex transforms. Forward: z[n] = x[2n] + j x[2n+1]; Z = FFT_M(z);
    //   X[k] = (Z[k] + Z*[M-k]) / 2 - j W^k (Z[k] - Z*[M-k]) / 2,  W^k = e^{-j 2 pi k / N},  k = 0..M.
    // Power P[k] = |X[k]|^2 is real and even (P[N-k] = P[k]). Inverse (unscaled, as before):
    //   z = IFFT_M(A + jB),  A[k] = P[k] + P[M-k],  B[k] = e^{+j 2 pi k / N} (P[k] - P[M-k]);  r[2n] = Re z, r[2n+1] = Im z.
    for (int n = 0; n < M; ++n) {
        const int a = 2 * n, b = 2 * n + 1;
        re_[size_t(n)] = a < W ? x[a] : 0.f;
        im_[size_t(n)] = b < W ? x[b] : 0.f;
    }
    hf->fft.forward(re_.data(), im_.data());
    re_[size_t(M)] = re_[0];
    im_[size_t(M)] = im_[0];
    // power spectrum P[0..M], stored in nsdf_ temporarily is not possible (size M); use a second pass over pairs
    for (int k = 0; k <= M / 2; ++k) {
        const int kk = M - k;
        // X[k] and X[M-k] from Z[k] and Z[M-k]
        auto power = [&](int i, int j) {
            const float zr = re_[size_t(i)], zi = im_[size_t(i)], cr = re_[size_t(j)], ci = -im_[size_t(j)];   // Z[i], Z*[j]
            const float er = 0.5f * (zr + cr), ei = 0.5f * (zi + ci);          // E = (Z[i] + Z*[j]) / 2
            const float dr = 0.5f * (zr - cr), di = 0.5f * (zi - ci);          // D = (Z[i] - Z*[j]) / 2
            const float wr = hf->cosN[size_t(i)], wi = hf->sinN[size_t(i)];    // W^i
            const float tr = wr * dr - wi * di, ti = wr * di + wi * dr;        // W^i D
            const float xr = er + ti, xi = ei - tr;                            // X = E - j W^i D
            return xr * xr + xi * xi;
        };
        const float pk = power(k, kk), pkk = power(kk, k);
        re_[size_t(k)] = pk;
        re_[size_t(kk)] = pkk;
    }
    // re_[0..M] now holds P[0..M] (real). Build A + jB in place for k = 0..M-1.
    for (int k = 0; k <= M / 2; ++k) {
        const int kk = M - k;
        const float pk = re_[size_t(k)], pkk = re_[size_t(kk)];
        // k
        {
            const float d = pk - pkk, c = hf->cosN[size_t(k)], sn = -hf->sinN[size_t(k)];   // e^{+j 2 pi k / N}
            im_[size_t(k)] = d * c;              // Im(jB) = Re(B) = d cos
            re_[size_t(k)] = (pk + pkk) - d * sn;   // Re(A + jB) = A - Im(B) = A - d sin
        }
        if (kk < M && kk != k) {
            const float d = pkk - pk, c = hf->cosN[size_t(kk)], sn = -hf->sinN[size_t(kk)];
            im_[size_t(kk)] = d * c;
            re_[size_t(kk)] = (pkk + pk) - d * sn;
        }
    }
    hf->fft.inverse(re_.data(), im_.data());
    // r[tau] (unscaled) at re_/im_ interleaved: r[2n] = re_[n], r[2n+1] = im_[n]. Unpack the lags we need into
    // nsdf_ first (tau < W/2 uses n < W/4 + 1), then compute the NSDF in place.
    for (int tau = W / 2 - 1; tau >= 0; --tau) nsdf_[size_t(tau)] = (tau & 1) ? im_[size_t(tau >> 1)] : re_[size_t(tau >> 1)];

    // NSDF n(tau) = 2 r(tau) / m(tau), m(tau) = sum over the overlap of x_j^2 + x_{j+tau}^2
    const int half = W / 2;
    double m = 2.0 * energy;
    for (int tau = 0; tau < half; ++tau) {
        if (tau > 0) m -= double(x[tau - 1]) * double(x[tau - 1]) + double(x[W - tau]) * double(x[W - tau]);
        const double r = double(nsdf_[size_t(tau)]) / N;
        nsdf_[size_t(tau)] = m > 1e-12 ? float(2.0 * r / m) : 0.f;
    }
    const int tauMin = std::max(2, int(sr / double(maxHz)));
    const int tauMax = std::min(half - 2, int(std::ceil(sr / double(minHz))));

    // key maxima: the highest point of each positive lobe after the zero-lag lobe
    int keyTau[64];
    float keyVal[64];
    int keys = 0;
    int tau = 1;
    while (tau < tauMax && nsdf_[size_t(tau)] > 0.f) ++tau;   // leave the zero-lag lobe
    float gmax = 0.f;
    while (tau < tauMax && keys < 64) {
        while (tau < tauMax && nsdf_[size_t(tau)] <= 0.f) ++tau;
        int best = -1;
        float bv = 0.f;
        while (tau < tauMax && nsdf_[size_t(tau)] > 0.f) {
            if (nsdf_[size_t(tau)] > bv) { bv = nsdf_[size_t(tau)]; best = tau; }
            ++tau;
        }
        if (best >= tauMin) { keyTau[keys] = best; keyVal[keys] = bv; ++keys; gmax = std::max(gmax, bv); }
    }
    if (keys == 0) return 0.f;
    const float threshold = 0.9f * gmax;
    int pick = 0;
    while (pick < keys && keyVal[pick] < threshold) ++pick;
    const int tp = keyTau[pick];
    const float a = nsdf_[size_t(tp - 1)], b = nsdf_[size_t(tp)], c = nsdf_[size_t(tp + 1)];
    // Only a true local maximum is a pitch. A lobe cut off by the search range (still rising at tauMax) has its
    // peak outside the range, and a parabola through its edge samples can put the vertex anywhere (seen as 35 Hz
    // with "clarity" 5 on a real recording, and as plausible-looking values just above the floor): unvoiced.
    if (a > b || c > b) return 0.f;
    const float den = a - 2.f * b + c;
    float delta = den < -1e-9f ? 0.5f * (a - c) / den : 0.f;
    delta = std::clamp(delta, -0.5f, 0.5f);
    clarity = std::min(1.f, b - 0.25f * (a - c) * delta);
    if (clarity < 0.7f) return 0.f;   // not periodic enough to be a sung or spoken pitch
    const float f0 = float(sr / (double(tp) + double(delta)));
    return (f0 >= minHz && f0 <= maxHz) ? f0 : 0.f;   // an interpolated peak just past either end is out of range
}

// ============================================================== PitchCorrector
PitchCorrector::PitchCorrector(const MidiGuide* guide) noexcept : guide_(guide) {}
PitchCorrector::~PitchCorrector() = default;

int PitchCorrector::maxLatency() const noexcept {
    return std::max({ latencyMix_, latencyClassic_, world_ ? world_->latency() : 0 });
}

void PitchCorrector::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    wetCoef_ = float(1.0 - std::exp(-1.0 / (0.02 * sr_)));   // 20 ms engage/disengage ramp
    const int scale = sr_ > 100000.0 ? 4 : (sr_ > 50000.0 ? 2 : 1);
    windowMix_ = 2048 * scale;      // >= 2 periods down to ~47 Hz
    windowTrk_ = 1024 * scale;
    // Latency must cover 1.5 periods of the lowest tracked pitch (grain + mark search) plus one detection hop.
    latencyMix_ = int(1.5 * sr_ / 70.0) + 256 * scale;
    latencyTrk_ = int(1.5 * sr_ / 100.0) + 128 * scale;
    ring_ = 16384 * scale;
    mask_ = ring_ - 1;
    for (auto* v : { &inL_, &inR_, &inM_, &accL_, &accR_ }) v->assign(size_t(ring_), 0.f);
    work_.assign(size_t(windowMix_), 0.f);
    detector_.prepare(windowMix_);
    tracking_ = false;
    window_ = windowMix_;
    hop_ = 256 * scale;
    latency_ = latencyMix_;
    classic_.prepare(sr_, 70.0, 1000.0);
    latencyClassic_ = classic_.latency();
    if (!world_) world_ = std::make_unique<WorldTune>();
    world_->prepare(sr_);
    reset();
}

void PitchCorrector::reset() noexcept {
    for (auto* v : { &inL_, &inR_, &inM_, &accL_, &accR_ }) std::fill(v->begin(), v->end(), 0.f);
    t_ = 0;
    hopCount_ = 0;
    markHead_ = markCount_ = 0;
    lastMark_ = 0.0;
    entryHead_ = entryCount_ = 0;
    nextSynth_ = 0.0;
    curNote_ = noteSm_ = -1.f;
    mAvg_ = corrSm_ = 0.f;
    wasVoiced_ = false;
    wet_ = wetTarget_;   // after a reset (inside a muted transition) start at the current setting
    outHz_.store(0.f);
    outNote_.store(-1.f);
    outCents_.store(0.f);
}

void PitchCorrector::selectConfig(const ParamCache& c) noexcept {
    // The Morph Wheel's Hard Tune sector can tune with Pitch Corr off, so with the wheel on the corrector (and its
    // latency) is kept ready in Mix. Tracking favours latency: there the sector needs Pitch Corr on (Phase 8).
    active_ = c.on(PitchEnable) || c.on(FmtEnable) || (c.on(MorphEnable) && !c.tracking);
    tracking_ = c.tracking;
    const int scale = windowMix_ / 2048;
    window_ = tracking_ ? windowTrk_ : windowMix_;
    hop_ = (tracking_ ? 128 : 256) * scale;
    latency_ = tracking_ ? latencyTrk_ : latencyMix_;
    // Natural and Classic need a little more look-ahead than Modern: Mix mode only (Tracking keeps its low latency)
    useClassic_ = (c.idx(PitchSound) == 1 || c.idx(PitchSound) == 2) && !tracking_;
    if (useClassic_) latency_ = std::max(latency_, latencyClassic_);
    // Best: WORLD re-synthesis, Mix mode only (Tracking is for live monitoring and keeps its low latency)
    useWorld_ = c.idx(PitchSound) == 3 && !tracking_ && world_;
    if (useWorld_) { latency_ = std::max(latency_, world_->latency()); world_->reset(); }
    if (useClassic_) classic_.prepare(sr_, 70.0, 1000.0);   // only inside the muted transition (allocates nothing new)
    reset();
}

void PitchCorrector::update(const ParamCache& c) noexcept {
    key_ = c.idx(PitchKey);
    scale_ = c.idx(PitchScale);
    robotic_ = c.idx(PitchMode) == 1;
    sound_ = c.idx(PitchSound);
    classic_.sound = sound_ == 2 ? classictune::Corrector::classic : classictune::Corrector::natural;
    classic_.speedMs = robotic_ ? 0.0 : double(c[PitchSpeed]);
    classic_.humanize = robotic_ ? 0.0 : double(c.pct(PitchHumanize));
    classic_.strength = double(c.pct(PitchStrength));
    classic_.transpose = c.on(PitchEnable) ? std::round(double(c[PitchTranspose])) : 0.0;
    classic_.setScale(c.idx(PitchKey), kScaleMasks[std::clamp(c.idx(PitchScale), 0, 10)]);
    keepFormant_ = c.on(PitchFormantKeep);
    midi_ = c.on(PitchMidi);
    speedMs_ = c[PitchSpeed];
    humanize_ = c.pct(PitchHumanize);
    transitionMs_ = c[PitchTransition];
    strength_ = c.pct(PitchStrength);
    pitchOn_ = c.on(PitchEnable);
    transpose_ = pitchOn_ ? c[PitchTranspose] : 0.f;
    detune_ = c[PitchDetune];
    engage_ = c.pitchEngage;
    formantShift_ = c.on(FmtEnable) ? c[FmtShift] : 0.f;
    wetTarget_ = std::max(engage_, std::fabs(formantShift_) > 1e-4f ? 1.f : 0.f);
    if (world_) {
        WorldTune::Settings ws;
        ws.key = key_;
        ws.scaleMask = kScaleMasks[std::clamp(scale_, 0, 10)];
        ws.midi = midi_;
        ws.guide = guide_;
        ws.speedMs = speedMs_;
        ws.humanize = humanize_;
        ws.strength = strength_ * engage_;
        ws.transpose = transpose_ + detune_ / 100.f;
        ws.robotic = robotic_;
        ws.tune = pitchOn_ || engage_ > 0.f;
        ws.formantShift = formantShift_;
        ws.keepFormant = keepFormant_;
        ws.minHz = std::max(c[PitchRangeLow], 60.f);
        ws.maxHz = c[PitchRangeHigh];
        world_->set(ws);
    }
    // The analysis window decides the lowest pitch that can be tracked (70 Hz in Mix, 100 Hz in Tracking).
    minHz_ = std::max(c[PitchRangeLow], tracking_ ? 100.f : 70.f);
    maxHz_ = std::max(c[PitchRangeHigh], minHz_ * 2.f);
}

float PitchCorrector::readInterp(const std::vector<float>& ring, double pos) const noexcept {
    const int64_t newest = t_ - 1, oldest = t_ - ring_ + 4;
    if (pos > double(newest)) pos = double(newest);
    if (pos < double(oldest)) return 0.f;
    const int64_t i = int64_t(std::floor(pos));
    const float f = float(pos - double(i));
    const float a = ring[size_t(i & mask_)], b = ring[size_t((i + 1) & mask_)];
    return a + f * (b - a);
}

int PitchCorrector::nearestAllowedNote(float m) const noexcept {
    const int base = int(std::lround(m));
    const bool useMidi = midi_ && guide_ && guide_->any();
    for (int d = 0; d <= 12; ++d) {
        for (int s : { 1, -1 }) {
            const int n = base + s * d;
            // prefer whichever side is actually closer
            const int other = base - s * d;
            const int cand = std::fabs(float(other) - m) < std::fabs(float(n) - m) ? other : n;
            for (int k : { cand, cand == n ? other : n }) {
                bool ok;
                if (useMidi) {
                    ok = false;
                    for (int oct = -5; oct <= 5 && !ok; ++oct) ok = guide_->held(((k % 12) + 12) % 12 + 60 + 12 * oct);
                } else {
                    ok = (kScaleMasks[scale_] >> (((k - key_) % 12 + 12) % 12)) & 1u;
                }
                if (ok) return k;
            }
            if (d == 0) break;
        }
    }
    return base;
}

const PitchCorrector::Entry& PitchCorrector::entryAt(int64_t time) const noexcept {
    static const Entry kNone{ 0, 1.f, 0.f, false };
    if (entryCount_ == 0) return kNone;
    // newest first
    for (int k = 0; k < entryCount_; ++k) {
        const Entry& e = entries_[(entryHead_ - 1 - k + kEntries) % kEntries];
        if (e.time <= time) return e;
    }
    return entries_[(entryHead_ - entryCount_ + kEntries) % kEntries];   // oldest
}

void PitchCorrector::runDetection() noexcept {
    const int W = window_;
    for (int k = 0; k < W; ++k) {
        const int64_t p = t_ - W + k;
        work_[size_t(k)] = p >= 0 ? inM_[size_t(p & mask_)] : 0.f;
    }
    float clarity = 0.f;
    const float f0 = detector_.detect(work_.data(), W, sr_, minHz_, maxHz_, clarity);
    const bool voiced = f0 > 0.f;
    const float dt = float(hop_ / sr_);
    auto coeff = [dt](float ms) { return ms <= 0.5f ? 1.f : 1.f - std::exp(-dt / (ms * 0.001f)); };

    float ratio = 1.f;
    if (voiced) {
        const float m = 69.f + 12.f * std::log2(f0 / (440.f * std::pow(2.f, detune_ / 1200.f)));
        const float speed = robotic_ ? 0.f : speedMs_, hum = robotic_ ? 0.f : humanize_;
        const float trans = robotic_ ? 0.f : transitionMs_, strength = robotic_ ? 1.f : strength_;
        const int target = nearestAllowedNote(m);
        // hysteresis: stay on the current note until the voice is clearly closer to another
        if (curNote_ < 0.f || std::fabs(m - curNote_) > 0.65f || nearestAllowedNote(curNote_) != int(curNote_)) curNote_ = float(target);
        if (!wasVoiced_ || noteSm_ < 0.f) { noteSm_ = curNote_; mAvg_ = m; }
        noteSm_ += coeff(trans) * (curNote_ - noteSm_);
        mAvg_ += coeff(150.f) * (m - mAvg_);
        // Humanize keeps the singer's own movement (vibrato, drift) around the average pitch.
        const float corr = (noteSm_ - ((1.f - hum) * m + hum * mAvg_)) * strength;
        corrSm_ += coeff(speed) * (corr - corrSm_);
        const float shift = corrSm_ * engage_ + transpose_;
        ratio = clampf(std::pow(2.f, shift / 12.f), 0.5f, 2.f);
        outHz_.store(f0, std::memory_order_relaxed);
        outNote_.store(curNote_, std::memory_order_relaxed);
        outCents_.store(corrSm_ * engage_ * 100.f, std::memory_order_relaxed);
    } else {
        outHz_.store(0.f, std::memory_order_relaxed);
        outNote_.store(-1.f, std::memory_order_relaxed);
        outCents_.store(0.f, std::memory_order_relaxed);
    }
    wasVoiced_ = voiced;
    Entry& e = entries_[entryHead_];
    e.time = t_ - W / 2;   // the analysis window is centred half a window back
    e.ratio = ratio;
    e.period = voiced ? float(sr_ / double(f0)) : 0.f;
    e.voiced = voiced;
    entryHead_ = (entryHead_ + 1) % kEntries;
    entryCount_ = std::min(entryCount_ + 1, kEntries);
}

void PitchCorrector::addGrain() noexcept {
    double c = nextSynth_;
    const Entry& e = entryAt(int64_t(c));
    const float unvoicedPeriod = float(sr_ * 0.005);
    float F = std::pow(2.f, formantShift_ / 12.f);
    if (!keepFormant_ && e.voiced) F *= e.ratio;   // formants follow the pitch ("chipmunk" when shifted up)
    F = clampf(F, 0.5f, 2.f);

    double center = c;
    float Ta = unvoicedPeriod, ratio = 1.f;
    if (e.voiced && markCount_ > 0) {
        // nearest analysis mark to c
        int best = -1;
        double bestDist = 1e30;
        for (int k = 0; k < markCount_; ++k) {
            const Mark& mk = marks_[(markHead_ - 1 - k + kMarks) % kMarks];
            const double d = std::fabs(mk.pos - c);
            if (d < bestDist) { bestDist = d; best = (markHead_ - 1 - k + kMarks) % kMarks; }
        }
        Ta = marks_[best].period;
        ratio = e.ratio;
        center = marks_[best].pos;
    }
    const double halfOut = double(Ta) / double(F);
    const double spacing = double(Ta) / double(ratio);
    const float scale = float(spacing / halfOut);
    const int64_t o = t_ - 1 - latency_;
    int64_t j0 = int64_t(std::ceil(c - halfOut)), j1 = int64_t(std::floor(c + halfOut));
    if (j0 <= o) j0 = o + 1;                     // never write into samples already sent out
    if (j1 > o + ring_ - 8) j1 = o + ring_ - 8;
    for (int64_t j = j0; j <= j1; ++j) {
        const double d = double(j) - c;
        const float w = float(0.5 + 0.5 * std::cos(kPi * d / halfOut)) * scale;
        const double ip = center + d * double(F);
        accL_[size_t(j & mask_)] += w * readInterp(inL_, ip);
        accR_[size_t(j & mask_)] += w * readInterp(inR_, ip);
    }
    nextSynth_ = c + spacing;
}

float PitchCorrector::markCorr(double ref, double pos, int half, int stride) const noexcept {
    float xy = 0.f, xx = 1e-12f, yy = 1e-12f;
    for (int k = -half; k <= half; k += stride) {
        const float a = readInterp(inM_, pos + k), b = readInterp(inM_, ref + k);
        xy += a * b; xx += a * a; yy += b * b;
    }
    return xy / std::sqrt(xx * yy);
}

void PitchCorrector::process(float* L, float* R, int n) noexcept {
    if (!active_) return;
    if (useWorld_) {
        // Best: the voice (mid) is re-synthesised by WORLD; the side (stereo width, if any) passes delayed
        float mono[32], tuned[32];
        for (int i = 0; i < n; ++i) mono[i] = 0.5f * (L[i] + R[i]);
        world_->process(mono, tuned, n);
        const int lw = world_->latency();
        for (int i = 0; i < n; ++i) {
            const size_t w = size_t(t_ & mask_);
            inL_[w] = L[i];
            inR_[w] = R[i];
            const int64_t src = t_ - lw;
            if (src >= 0) {
                const size_t sw = size_t(src & mask_);
                const float side = 0.5f * (inL_[sw] - inR_[sw]);
                accL_[sw] = tuned[i] + side;
                accR_[sw] = tuned[i] - side;
            }
            ++t_;
            const int64_t o = t_ - 1 - latency_;
            if (o >= 0) {
                const size_t rr = size_t(o & mask_);
                wet_ += (wetTarget_ - wet_) * wetCoef_;
                if (std::fabs(wetTarget_ - wet_) < 1e-5f) wet_ = wetTarget_;
                L[i] = wet_ * accL_[rr] + (1.f - wet_) * inL_[rr];
                R[i] = wet_ * accR_[rr] + (1.f - wet_) * inR_[rr];
                accL_[rr] = accR_[rr] = 0.f;
            } else {
                L[i] = R[i] = 0.f;
            }
        }
        outHz_.store(world_->detectedHz(), std::memory_order_relaxed);
        outCents_.store(world_->correctionCents(), std::memory_order_relaxed);
        return;
    }
    if (useClassic_) {
        // the classic correction: its output (classic latency) goes into the ring where the input it came from
        // was written, and is read out at the shared latency with the same wet ramp as Modern
        const int lc = classic_.latency();
        for (int i = 0; i < n; ++i) {
            const size_t w = size_t(t_ & mask_);
            inL_[w] = L[i];
            inR_[w] = R[i];
            float l = L[i], r = R[i];
            classic_.process(&l, &r, 1);
            const int64_t src = t_ - lc;
            if (src >= 0) { accL_[size_t(src & mask_)] = l; accR_[size_t(src & mask_)] = r; }
            ++t_;
            const int64_t o = t_ - 1 - latency_;
            if (o >= 0) {
                const size_t rr = size_t(o & mask_);
                wet_ += (wetTarget_ - wet_) * wetCoef_;
                if (std::fabs(wetTarget_ - wet_) < 1e-5f) wet_ = wetTarget_;
                L[i] = wet_ * accL_[rr] + (1.f - wet_) * inL_[rr];
                R[i] = wet_ * accR_[rr] + (1.f - wet_) * inR_[rr];
                accL_[rr] = accR_[rr] = 0.f;
            } else {
                L[i] = R[i] = 0.f;
            }
        }
        outHz_.store(float(classic_.detectedHz()), std::memory_order_relaxed);
        outCents_.store(float(classic_.correctionCents()), std::memory_order_relaxed);
        return;
    }
    const float unvoicedPeriod = float(sr_ * 0.005);
    for (int i = 0; i < n; ++i) {
        const size_t w = size_t(t_ & mask_);
        inL_[w] = L[i];
        inR_[w] = R[i];
        inM_[w] = 0.5f * (L[i] + R[i]);
        ++t_;
        if (++hopCount_ >= hop_) { hopCount_ = 0; runDetection(); }

        // analysis marks, one per period, snapped to the waveform peak; a grain needs one period after its mark
        for (;;) {
            const Entry& e = entryAt(int64_t(lastMark_));
            const float per = e.voiced ? e.period : unvoicedPeriod;
            double pos = lastMark_ + double(per);
            if (pos + double(per) > double(t_ - 1)) break;
            if (e.voiced) {
                // Align each mark with the previous one by waveform similarity (normalised cross-correlation
                // over one period, sampled sparsely to bound the cost), refined to a fraction of a sample.
                // Snapping to the highest sample instead flips between two near-equal peaks when a harmonic
                // is strong; whole-sample alignment lets small errors add up and detunes the output.
                const int half = int(per * 0.5f);
                const int stride = std::max(1, half / 32);
                const bool haveRef = markCount_ > 0 && lastMark_ - half >= double(t_ - ring_ + 8);
                const int64_t c0 = int64_t(std::lround(pos)), r = int64_t(per * 0.25f);
                if (haveRef) {
                    float best = -1e30f;
                    int64_t bp = c0;
                    for (int64_t q = c0 - r; q <= c0 + r; ++q) {
                        const float v = markCorr(lastMark_, double(q), half, stride);
                        if (v > best) { best = v; bp = q; }
                    }
                    const float ym = markCorr(lastMark_, double(bp - 1), half, 1);
                    const float y0 = markCorr(lastMark_, double(bp), half, 1);
                    const float yp = markCorr(lastMark_, double(bp + 1), half, 1);
                    const float den = ym - 2.f * y0 + yp;
                    double frac = den < -1e-9f ? double(0.5f * (ym - yp) / den) : 0.0;
                    frac = std::clamp(frac, -0.5, 0.5);
                    pos = double(bp) + frac;
                } else {
                    float best = -1e30f;
                    for (int64_t q = c0 - r; q <= c0 + r; ++q) {
                        const float v = inM_[size_t(q & mask_)];
                        if (v > best) { best = v; pos = double(q); }
                    }
                }
                if (pos <= lastMark_ + 0.5 * double(per)) pos = lastMark_ + double(per);
            }
            marks_[markHead_] = Mark{ pos, per };
            markHead_ = (markHead_ + 1) % kMarks;
            markCount_ = std::min(markCount_ + 1, kMarks);
            lastMark_ = pos;
        }

        // synthesis: place grains just before they are needed
        const int64_t o = t_ - 1 - latency_;
        int guard = 0;
        while (nextSynth_ - sr_ / double(minHz_) <= double(o + 1) && guard++ < 8) addGrain();
        if (o >= 0) {
            const size_t r = size_t(o & mask_);
            wet_ += (wetTarget_ - wet_) * wetCoef_;
            if (std::fabs(wetTarget_ - wet_) < 1e-5f) wet_ = wetTarget_;
            if (wet_ >= 1.f) {
                L[i] = accL_[r];
                R[i] = accR_[r];
            } else if (wet_ <= 0.f) {
                L[i] = inL_[r];
                R[i] = inR_[r];
            } else {
                L[i] = wet_ * accL_[r] + (1.f - wet_) * inL_[r];
                R[i] = wet_ * accR_[r] + (1.f - wet_) * inR_[r];
            }
            accL_[r] = accR_[r] = 0.f;
        } else {
            L[i] = R[i] = 0.f;
        }
    }
}

} // namespace lyricore::modules
