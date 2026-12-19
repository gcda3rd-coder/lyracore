// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "lyricore/modules/DynamicsModules.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Denormals.h"

#include <cmath>

namespace lyricore::modules {

using namespace params;
using dsp::FilterType;
using dsp::SvfCoeffs;

namespace {
inline float clampf(float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
// Amount (0..1) -> threshold. The 0.7 power curve puts the low and middle settings where vocals
// actually sit (35% = about -19 dB on the FET, -24 dB on the opto); 0% is fully off.
inline float amountToThreshold(float amount01, float maxDepthDb) noexcept {
    return amount01 <= 0.f ? 0.f : -maxDepthDb * std::pow(amount01, 0.7f);
}
// Static reduction at a -12 dBFS reference level; half of it is restored as automatic makeup so
// turning up compression does not just make the vocal quieter.
inline float autoMakeupDb(float thresh, float ratio, float knee) noexcept {
    return -0.5f * dsp::compressorGain(-12.f, thresh, ratio, knee);
}
} // namespace

// ============================================================== FET
void FetCore::update(const ParamCache& c) noexcept {
    static constexpr float kRatios[5] = { 4.f, 8.f, 12.f, 20.f, 50.f };
    const bool allButtons = ratioIdx_ == 4;
    ratio_ = kRatios[ratioIdx_];
    knee_ = allButtons ? 2.f : 6.f;
    thresh_ = amountToThreshold(c.pct(FetAmount) * c.amount, 40.f);
    inGain_ = dsp::dbToGain(c[FetInput]);
    // More input drive -> more harmonic colour from the output stage. "All" mode adds grit.
    color_ = clampf(0.25f + (c[FetInput] + 12.f) / 36.f * 0.5f + (allButtons ? 0.25f : 0.f), 0.1f, 1.f);
    outGain_ = dsp::dbToGain(c[FetOutput] + (thresh_ < 0.f ? autoMakeupDb(thresh_, ratio_, knee_) : 0.f));
    mix_ = c.pct(FetMix);
    gr_.setTimes(sr_, c[FetAttack] * (allButtons ? 0.5f : 1.f), c[FetRelease]);
}

void FetCore::process(float* L, float* R, int n) noexcept {
    float deepest = 0.f;
    for (int i = 0; i < n; ++i) {
        const float xl = L[i] * inGain_, xr = R[i] * inGain_;
        const float level = dsp::fastDb(std::fmax(std::fabs(xl), std::fabs(xr)));
        const float g = gr_.process(dsp::compressorGain(level, thresh_, ratio_, knee_));
        deepest = std::fmin(deepest, g);
        const float gain = dsp::dbToGain(g);
        // Output stage: tanh soft saturation with unity small-signal slope; colour sets how early it bends.
        const float yl = std::tanh(color_ * xl * gain) / color_;
        const float yr = std::tanh(color_ * xr * gain) / color_;
        L[i] += mix_ * (yl * outGain_ - L[i]);
        R[i] += mix_ * (yr * outGain_ - R[i]);
    }
    blockGr_ = deepest;
}

// ============================================================== Opto
void OptoCore::update(const ParamCache& c) noexcept {
    ratio_ = limit_ ? 12.f : 3.f;
    thresh_ = amountToThreshold(c.pct(OptoAmount) * c.amount, 50.f);
    makeup_ = dsp::dbToGain(c[OptoGain] + (thresh_ < 0.f ? autoMakeupDb(thresh_, ratio_, 10.f) : 0.f));
    mix_ = c.pct(OptoMix);
    rmsA_ = dsp::timeCoeff(sr_, 5.f);
    attA_ = dsp::timeCoeff(sr_, 10.f);
    fastRelA_ = dsp::timeCoeff(sr_, 60.f);
    // Second release stage: 0.5 s after light use, up to 5 s after long, heavy reduction (photo-cell memory).
    slowRelA_ = dsp::timeCoeff(sr_, 500.f + 4500.f * hist_);
    histA_ = dsp::timeCoeff(sr_, 2000.f);
}

void OptoCore::process(float* L, float* R, int n) noexcept {
    float deepest = 0.f;
    for (int i = 0; i < n; ++i) {
        const float sq = 0.5f * (L[i] * L[i] + R[i] * R[i]);
        ms_ += rmsA_ * (sq - ms_);
        const float level = ms_ > 1e-12f ? 10.f * std::log10(ms_) : -120.f;
        const float t = dsp::compressorGain(level, thresh_, ratio_, 10.f);
        fast_ += (t < fast_ ? attA_ : fastRelA_) * (t - fast_);
        slow_ += (t < slow_ ? attA_ : slowRelA_) * (t - slow_);
        hist_ += histA_ * (clampf(-t / 10.f, 0.f, 1.f) - hist_);
        const float g = 0.4f * fast_ + 0.6f * slow_;
        deepest = std::fmin(deepest, g);
        const float gain = dsp::dbToGain(g) * makeup_;
        L[i] += mix_ * (L[i] * gain - L[i]);
        R[i] += mix_ * (R[i] * gain - R[i]);
    }
    fast_ = dsp::flushDenormal(fast_);
    slow_ = dsp::flushDenormal(slow_);
    blockGr_ = deepest;
}

// ============================================================== Compression slot
void Compression::prepare(const PrepareInfo& info) {
    fet_.prepare(info.sampleRate);
    opto_.prepare(info.sampleRate);
    fetOn_.prepare(info.sampleRate, 10.f);
    optoOn_.prepare(info.sampleRate, 10.f);
    reset();
}

void Compression::reset() noexcept {
    fet_.reset();
    opto_.reset();
    fetRunning_ = optoRunning_ = false;
}

void Compression::update(const ParamCache& c) noexcept {
    fetOn_.setTarget(c.on(FetEnable) ? 1.f : 0.f);
    optoOn_.setTarget(c.on(OptoEnable) ? 1.f : 0.f);
    fet_.update(c);
    opto_.update(c);
}

void Compression::process(float* L, float* R, int n) noexcept {
    float gf[engine::kControlBlock], go[engine::kControlBlock];
    for (int i = 0; i < n; ++i) { gf[i] = fetOn_.next(); go[i] = optoOn_.next(); }
    const bool fetLive = gf[0] > 0.f || gf[n - 1] > 0.f;
    const bool optoLive = go[0] > 0.f || go[n - 1] > 0.f;
    if (fetLive && !fetRunning_) fet_.reset();
    if (optoLive && !optoRunning_) opto_.reset();
    fetRunning_ = fetLive;
    optoRunning_ = optoLive;
    if (!fetLive && !optoLive) return;

    if (!parallel_) {
        if (fetLive) {
            for (int i = 0; i < n; ++i) { a_[0][i] = L[i]; a_[1][i] = R[i]; }
            fet_.process(a_[0], a_[1], n);
            for (int i = 0; i < n; ++i) { L[i] += gf[i] * (a_[0][i] - L[i]); R[i] += gf[i] * (a_[1][i] - R[i]); }
        }
        if (optoLive) {
            for (int i = 0; i < n; ++i) { a_[0][i] = L[i]; a_[1][i] = R[i]; }
            opto_.process(a_[0], a_[1], n);
            for (int i = 0; i < n; ++i) { L[i] += go[i] * (a_[0][i] - L[i]); R[i] += go[i] * (a_[1][i] - R[i]); }
        }
        return;
    }
    // Parallel: x + (wf*(fet - x) + wo*(opto - x)) / max(1, wf + wo)
    for (int i = 0; i < n; ++i) { a_[0][i] = b_[0][i] = L[i]; a_[1][i] = b_[1][i] = R[i]; }
    if (fetLive) fet_.process(a_[0], a_[1], n);
    if (optoLive) opto_.process(b_[0], b_[1], n);
    for (int i = 0; i < n; ++i) {
        const float norm = 1.f / std::fmax(1.f, gf[i] + go[i]);
        L[i] += (gf[i] * (a_[0][i] - L[i]) + go[i] * (b_[0][i] - L[i])) * norm;
        R[i] += (gf[i] * (a_[1][i] - R[i]) + go[i] * (b_[1][i] - R[i])) * norm;
    }
}

// ============================================================== Saturation
float Saturation::shape(int type, float x) noexcept {
    switch (type) {
        case 0: {   // Tube: asymmetric tanh (even + odd harmonics); DC removed afterwards
            constexpr float bias = 0.25f;
            static const float tb = std::tanh(bias);
            static const float slope = 1.f - tb * tb;
            return (std::tanh(x + bias) - tb) / slope;
        }
        case 1:     // Tape: smooth, gentle arctangent compression of peaks
            return 0.63661977f * std::atan(1.5707963f * x);
        case 2: {   // Console: cubic soft clip, unity slope, flat beyond +/-1.5
            if (x > 1.5f) return 1.f;
            if (x < -1.5f) return -1.f;
            return x - (4.f / 27.f) * x * x * x;
        }
        case 3: {   // Analog warmth: tanh with a touch of second harmonic
            const float t = std::tanh(x);
            return t + 0.12f * t * t;
        }
        case 4:     // Exciter: almost clean core; character comes from the harmonic generator
            return std::tanh(0.5f * x) * 2.f;
        default: {  // Soft clip: linear to 0.7, smooth knee to 1.0
            constexpr float k = 0.7f;
            const float a = std::fabs(x);
            if (a <= k) return x;
            const float y = k + (1.f - k) * std::tanh((a - k) / (1.f - k));
            return x < 0.f ? -y : y;
        }
    }
}

void Saturation::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    using Q = dsp::Oversampler::Quality;
    os_[0].prepare(2, info.maxBlock, 2, Q::LowLatency);
    os_[1].prepare(2, info.maxBlock, 4, Q::LowLatency);
    os_[2].prepare(2, info.maxBlock, 2, Q::HighQuality);
    os_[3].prepare(2, info.maxBlock, 4, Q::HighQuality);
    active_ = &os_[2];
    dcA_ = static_cast<float>(1.0 - 2.0 * 3.14159265358979 * 10.0 / sr_);
    msA_ = dsp::timeCoeff(sr_, 400.f);
    comp_.prepare(sr_, 50.f);
    comp_.setImmediate(1.f);
    reset();
}

void Saturation::reset() noexcept {
    for (auto& o : os_) o.reset();
    for (int ch = 0; ch < 2; ++ch) {
        excHpS_[ch].reset(); excPostS_[ch].reset(); toneS_[ch].reset();
        dcX_[ch] = dcY_[ch] = 0.f;
    }
    msIn_ = msOut_ = 0.f;
}

void Saturation::applyDiscrete(const ParamCache& c) noexcept {
    type_ = c.idx(SatType);
    autoGain_ = c.on(SatAutoGain);
    if (!autoGain_) comp_.setImmediate(1.f);
}

void Saturation::selectOversampling(const ParamCache& c) noexcept {
    // Auto = off in Tracking, high-quality 2x in Mix. Explicit 2x/4x use low-latency filters in Tracking.
    const int mode = c.idx(Oversample);
    int factor = 1;
    if (mode == 0) factor = c.tracking ? 1 : 2;
    else if (mode == 2) factor = 2;
    else if (mode == 3) factor = 4;
    active_ = factor == 1 ? nullptr : &os_[(c.tracking ? 0 : 2) + (factor == 4 ? 1 : 0)];
    if (active_) active_->reset();
    for (int ch = 0; ch < 2; ++ch) { excHpS_[ch].reset(); excPostS_[ch].reset(); toneS_[ch].reset(); }
}

void Saturation::update(const ParamCache& c) noexcept {
    drive_ = dsp::dbToGain(c[SatDrive]);
    mix_ = c.pct(SatMix) * c.amount;
    harmonics_ = c.pct(SatHarmonics) * (type_ == 4 ? 3.f : 1.f);
    const double osr = sr_ * (active_ ? active_->factor() : 1);
    excHp_ = SvfCoeffs::make(FilterType::HighPass, osr, 3000.f, 0.707f);
    excPost_ = SvfCoeffs::make(FilterType::HighPass, osr, 4500.f, 0.707f);
    tone_ = SvfCoeffs::make(FilterType::HighShelf, osr, 3000.f, 0.6f, c[SatTone] * 0.06f);   // +/-6 dB
}

void Saturation::process(float* L, float* R, int n) noexcept {
    float inMs = 0.f;
    for (int i = 0; i < n; ++i) inMs += 0.5f * (L[i] * L[i] + R[i] * R[i]);

    const float* in[2] = { L, R };
    float* io[2] = { L, R };
    float* const* buf = active_ ? active_->upsample(in, 2, n) : io;
    const int m = n * (active_ ? active_->factor() : 1);
    const float invDrive = 1.f / drive_;
    for (int ch = 0; ch < 2; ++ch) {
        float* x = buf[ch];
        for (int i = 0; i < m; ++i) {
            const float dry = x[i];
            float wet = shape(type_, dry * drive_);
            if (autoGain_) wet *= invDrive;   // static pre-compensation; the adaptive trim below finishes the job
                                              // (with Auto Gain off it gets louder with drive, like hardware)
            if (harmonics_ > 0.f) {
                const float hp = excHpS_[ch].process(dry, excHp_);
                wet += harmonics_ * 2.f * excPostS_[ch].process(hp * std::fabs(hp) * 4.f, excPost_);
            }
            wet = toneS_[ch].process(wet, tone_);
            x[i] = dry + mix_ * (wet - dry);
        }
    }
    if (active_) active_->downsample(io, 2, n);

    // DC blocker (tube and analog shapes create a little DC) and adaptive output compensation.
    float outMs = 0.f;
    for (int ch = 0; ch < 2; ++ch) {
        for (int i = 0; i < n; ++i) {
            const float x = io[ch][i];
            const float y = x - dcX_[ch] + dcA_ * dcY_[ch];
            dcX_[ch] = x;
            dcY_[ch] = dsp::flushDenormal(y);
            io[ch][i] = y;
            outMs += 0.5f * y * y;
        }
    }
    if (autoGain_) {
        const float a = 1.f - std::pow(1.f - msA_, float(n));
        msIn_ += a * (inMs / float(n) - msIn_);
        msOut_ += a * (outMs / float(n) - msOut_);
        if (msIn_ > 1e-8f && msOut_ > 1e-8f)
            comp_.setTarget(clampf(std::sqrt(msIn_ / msOut_), 0.25f, 4.f));   // +/-12 dB
        for (int i = 0; i < n; ++i) { const float g = comp_.next(); L[i] *= g; R[i] *= g; }
    }
}

// ============================================================== BodyShaper
void BodyShaper::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    rmsA_ = dsp::timeCoeff(sr_, 30.f);
    up_.setTimes(sr_, 100.f, 20.f);   // inverted use: "attack" = slow rise of boost, "release" = fast drop
    reset();
}

void BodyShaper::reset() noexcept {
    for (auto& b : bands_) { b.s[0].reset(); b.s[1].reset(); b.active = false; }
    ms_ = 0.f;
    up_.reset();
}

void BodyShaper::update(const ParamCache& c) noexcept {
    const float a = c.amount;
    const float thick = c.pct(BodyThickness) * a, chest = c.pct(BodyChest) * a, warm = c.pct(BodyWarmth) * a;
    const float pres = c.pct(BodyPresence) * a, air = c.pct(BodyAir) * a, clar = c.pct(BodyClarity) * a;
    const float bright = c.pct(BodyBrightness) * a;
    density_ = c.pct(BodyDensity) * a;
    struct Spec { FilterType t; float f, q, g; };
    const Spec spec[kBands] = {
        { FilterType::Bell,      220.f,   0.7f,  4.f * thick },   // thickness: low-mid weight
        { FilterType::Bell,      150.f,   1.2f,  5.f * chest },   // chest resonance
        { FilterType::Bell,      300.f,   0.8f,  3.f * warm },    // warmth: low-mid lift...
        { FilterType::HighShelf, 8000.f,  0.6f, -3.f * warm },    // ...with softened highs
        { FilterType::Bell,      3500.f,  0.9f,  5.f * pres },    // presence
        { FilterType::HighShelf, 12000.f, 0.6f,  6.f * air },     // air
        { FilterType::Bell,      450.f,   1.4f, -4.f * clar },    // clarity: remove boxiness...
        { FilterType::Bell,      2000.f,  1.0f,  2.f * clar },    // ...and lift articulation
        { FilterType::HighShelf, 4000.f,  0.5f,  4.f * bright },  // brightness tilt
    };
    for (int b = 0; b < kBands; ++b) {
        const bool need = std::fabs(spec[b].g) > 0.005f;
        if (need && !bands_[b].active) { bands_[b].s[0].reset(); bands_[b].s[1].reset(); }
        bands_[b].active = need;
        if (need) bands_[b].c = SvfCoeffs::make(spec[b].t, sr_, spec[b].f, spec[b].q, spec[b].g);
    }
}

void BodyShaper::process(float* L, float* R, int n) noexcept {
    for (auto& b : bands_) {
        if (!b.active) continue;
        for (int i = 0; i < n; ++i) { L[i] = b.s[0].process(L[i], b.c); R[i] = b.s[1].process(R[i], b.c); }
    }
    if (density_ <= 0.f && up_.current() > -0.001f) return;
    // Density: gentle upward compression between -60 and -20 dBFS (lifts quiet detail, not noise).
    const float maxBoost = 8.f * density_, ratio = 1.f + 2.f * density_;
    for (int i = 0; i < n; ++i) {
        ms_ += rmsA_ * (0.5f * (L[i] * L[i] + R[i] * R[i]) - ms_);
        const float lvl = ms_ > 1e-12f ? 10.f * std::log10(ms_) : -120.f;
        float boost = 0.f;
        if (lvl < -20.f) boost = std::fmin(maxBoost, (-20.f - lvl) * (1.f - 1.f / ratio)) * clampf((lvl + 60.f) / 10.f, 0.f, 1.f);
        const float g = dsp::dbToGain(-up_.process(-boost));
        L[i] *= g;
        R[i] *= g;
    }
}

// ============================================================== ParallelBus
void ParallelBus::prepare(const PrepareInfo& info) {
    sr_ = info.sampleRate;
    gr_.setTimes(sr_, 1.f, 80.f);
    reset();
}

void ParallelBus::reset() noexcept {
    gr_.reset();
    for (int ch = 0; ch < 2; ++ch) { t1s_[ch].reset(); t2s_[ch].reset(); }
}

void ParallelBus::update(const ParamCache& c) noexcept {
    const float crush = c.pct(ParCrush);
    blend_ = c.pct(ParBlend) * c.amount;
    drive_ = dsp::dbToGain(c[ParDrive]);
    thresh_ = -10.f - 30.f * crush;
    ratio_ = 4.f + 16.f * crush;
    makeup_ = dsp::dbToGain(-dsp::compressorGain(-18.f, thresh_, ratio_, 6.f));   // bus sits near input level
    switch (tone_) {
        case 0:  t1_ = SvfCoeffs::make(FilterType::LowPass, sr_, 4000.f, 0.707f);
                 t2_ = SvfCoeffs::make(FilterType::Bell, sr_, 250.f, 0.8f, 2.f); break;           // Dark
        case 2:  t1_ = SvfCoeffs::make(FilterType::HighPass, sr_, 150.f, 0.707f);
                 t2_ = SvfCoeffs::make(FilterType::HighShelf, sr_, 3000.f, 0.6f, 4.f); break;     // Bright
        case 3:  t1_ = SvfCoeffs::make(FilterType::HighPass, sr_, 250.f, 0.707f);
                 t2_ = SvfCoeffs::make(FilterType::HighShelf, sr_, 10000.f, 0.6f, 6.f); break;    // Air
        default: t1_ = SvfCoeffs::make(FilterType::HighPass, sr_, 60.f, 0.707f);
                 t2_ = SvfCoeffs::make(FilterType::Bell, sr_, 1000.f, 1.f, 0.f); break;           // Neutral
    }
}

void ParallelBus::process(float* L, float* R, int n) noexcept {
    float deepest = 0.f;
    const float invDrive = 1.f / drive_;
    for (int i = 0; i < n; ++i) {
        // Drive into tanh, scaled back so small signals keep their level; the compressor does the rest.
        float bl = std::tanh(L[i] * drive_) * invDrive;
        float br = std::tanh(R[i] * drive_) * invDrive;
        const float lvl = dsp::fastDb(std::fmax(std::fabs(bl), std::fabs(br)));
        const float g = gr_.process(dsp::compressorGain(lvl, thresh_, ratio_, 6.f));
        deepest = std::fmin(deepest, g);
        const float gain = dsp::dbToGain(g) * makeup_;
        bl = t2s_[0].process(t1s_[0].process(bl * gain, t1_), t2_);
        br = t2s_[1].process(t1s_[1].process(br * gain, t1_), t2_);
        L[i] += blend_ * bl;
        R[i] += blend_ * br;
    }
    blockGr_ = deepest;
}

} // namespace lyricore::modules
