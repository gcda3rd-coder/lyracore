// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "lyricore/modules/PitchModule.h"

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

constexpr CharacterProfile kCharacters[10] = {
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
};
} // namespace

const CharacterProfile& characterProfile(int index) noexcept {
    return kCharacters[index < 0 ? 0 : (index > 9 ? 9 : index)];
}

// ============================================================== PitchDetector
void PitchDetector::prepare(int maxWindow) {
    fft_[0].prepare(2 * maxWindow);
    fft_[1].prepare(maxWindow);
    re_.assign(size_t(2 * maxWindow), 0.f);
    im_.assign(size_t(2 * maxWindow), 0.f);
    nsdf_.assign(size_t(maxWindow), 0.f);
}

float PitchDetector::detect(const float* x, int W, double sr, float minHz, float maxHz, float& clarity) noexcept {
    clarity = 0.f;
    const int N = 2 * W;
    const dsp::Fft* fft = N == fft_[0].size() ? &fft_[0] : (N == fft_[1].size() ? &fft_[1] : nullptr);
    if (!fft) return 0.f;
    double energy = 0.0;
    for (int i = 0; i < W; ++i) energy += double(x[i]) * double(x[i]);
    if (energy / W < 1e-8) return 0.f;   // below about -80 dBFS: silence

    // autocorrelation r(tau) via |FFT|^2 (zero-padded to 2W, so it is not circular)
    for (int i = 0; i < N; ++i) { re_[size_t(i)] = i < W ? x[i] : 0.f; im_[size_t(i)] = 0.f; }
    fft->forward(re_.data(), im_.data());
    for (int i = 0; i < N; ++i) { re_[size_t(i)] = re_[size_t(i)] * re_[size_t(i)] + im_[size_t(i)] * im_[size_t(i)]; im_[size_t(i)] = 0.f; }
    fft->inverse(re_.data(), im_.data());

    // NSDF n(tau) = 2 r(tau) / m(tau), m(tau) = sum over the overlap of x_j^2 + x_{j+tau}^2
    const int half = W / 2;
    double m = 2.0 * energy;
    for (int tau = 0; tau < half; ++tau) {
        if (tau > 0) m -= double(x[tau - 1]) * double(x[tau - 1]) + double(x[W - tau]) * double(x[W - tau]);
        const double r = double(re_[size_t(tau)]) / N;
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
    const float den = a - 2.f * b + c;
    const float delta = std::fabs(den) > 1e-9f ? 0.5f * (a - c) / den : 0.f;
    clarity = b - 0.25f * (a - c) * delta;
    if (clarity < 0.7f) return 0.f;   // not periodic enough to be a sung or spoken pitch
    return float(sr / (double(tp) + double(delta)));
}

// ============================================================== PitchCorrector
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
    active_ = c.on(PitchEnable) || c.on(FmtEnable) || c.on(MorphEnable);
    tracking_ = c.tracking;
    const int scale = windowMix_ / 2048;
    window_ = tracking_ ? windowTrk_ : windowMix_;
    hop_ = (tracking_ ? 128 : 256) * scale;
    latency_ = tracking_ ? latencyTrk_ : latencyMix_;
    reset();
}

void PitchCorrector::update(const ParamCache& c) noexcept {
    key_ = c.idx(PitchKey);
    scale_ = c.idx(PitchScale);
    robotic_ = c.idx(PitchMode) == 1;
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
