// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// FET + optical compression (serial or parallel), saturation, vocal body shaper, parallel bus.
#pragma once

#include <cmath>

#include "lyricore/dsp/Dynamics.h"
#include "lyricore/dsp/Oversampler.h"
#include "lyricore/dsp/Smoothing.h"
#include "lyricore/dsp/Svf.h"
#include "lyricore/engine/Module.h"

namespace lyricore::modules {

using engine::Module;
using engine::ParamCache;
using engine::PrepareInfo;

// ---------------------------------------------------------------- compressor curves (shared with the UI)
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
constexpr float kFetRatios[5] = { 4.f, 8.f, 12.f, 20.f, 50.f };
constexpr float kFetMaxDepthDb = 40.f, kOptoMaxDepthDb = 50.f, kOptoKneeDb = 10.f;

// ---------------------------------------------------------------- compressor cores
class FetCore {
public:
    void prepare(double sr) noexcept { sr_ = sr; reset(); }
    void reset() noexcept { gr_.reset(); blockGr_ = 0.f; }
    void setRatioIndex(int r) noexcept { ratioIdx_ = r < 0 ? 0 : (r > 4 ? 4 : r); }
    void update(const ParamCache& c) noexcept;
    void process(float* L, float* R, int n) noexcept;
    float blockGr() const noexcept { return blockGr_; }

private:
    double sr_ = 44100.0;
    int ratioIdx_ = 0;
    float inGain_ = 1.f, outGain_ = 1.f, thresh_ = 0.f, ratio_ = 4.f, knee_ = 6.f, color_ = 0.3f, mix_ = 1.f;
    dsp::GainReductionSmoother gr_;
    float blockGr_ = 0.f;
};

class OptoCore {
public:
    void prepare(double sr) noexcept { sr_ = sr; reset(); }
    void reset() noexcept { ms_ = 0.f; fast_ = slow_ = 0.f; hist_ = 0.f; blockGr_ = 0.f; }
    void setLimitMode(bool limit) noexcept { limit_ = limit; }
    void update(const ParamCache& c) noexcept;
    void process(float* L, float* R, int n) noexcept;
    float blockGr() const noexcept { return blockGr_; }

private:
    double sr_ = 44100.0;
    bool limit_ = false;
    float thresh_ = 0.f, ratio_ = 3.f, makeup_ = 1.f, mix_ = 1.f;
    float rmsA_ = 0.f, attA_ = 0.f, fastRelA_ = 0.f, slowRelA_ = 0.f, histA_ = 0.f;
    float ms_ = 0.f, fast_ = 0.f, slow_ = 0.f, hist_ = 0.f, blockGr_ = 0.f;
};

// The compression slot: FET then opto (serial) or both side by side (parallel), each with its own
// crossfaded enable.
class Compression final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override {
        parallel_ = c.idx(params::CompRouting) == 1;
        fet_.setRatioIndex(c.idx(params::FetRatio));
        opto_.setLimitMode(c.idx(params::OptoMode) == 1);
    }
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    float gainReductionDb() const noexcept override { return fet_.blockGr() + opto_.blockGr(); }
    float fetGr() const noexcept { return fetOn_.current() > 0.f ? fet_.blockGr() : 0.f; }
    float optoGr() const noexcept { return optoOn_.current() > 0.f ? opto_.blockGr() : 0.f; }

private:
    FetCore fet_;
    OptoCore opto_;
    dsp::LinearSmoother fetOn_, optoOn_;
    bool parallel_ = false, fetRunning_ = false, optoRunning_ = false;
    float a_[2][engine::kControlBlock], b_[2][engine::kControlBlock];
};

// ---------------------------------------------------------------- saturation
class Saturation final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    int latency() const noexcept override { return active_ ? active_->latencySamples() : 0; }
    // Oversampling changes latency, so the engine calls this only while the output is muted
    // (mode / oversampling switch), never from the slot's crossfade path.
    void selectOversampling(const ParamCache& c) noexcept;
    int oversamplingFactor() const noexcept { return active_ ? active_->factor() : 1; }

    static float shape(int type, float x) noexcept;   // public for tests

private:
    double sr_ = 44100.0;
    dsp::Oversampler os_[4];            // LowLatency 2x/4x, HighQuality 2x/4x, all allocated in prepare
    dsp::Oversampler* active_ = nullptr;
    int type_ = 0;
    bool autoGain_ = true;
    float drive_ = 1.f, mix_ = 1.f, harmonics_ = 0.f;
    dsp::SvfCoeffs excHp_, excPost_, tone_;
    dsp::Svf excHpS_[2], excPostS_[2], toneS_[2];
    float dcX_[2] = {}, dcY_[2] = {}, dcA_ = 0.f;
    float msIn_ = 0.f, msOut_ = 0.f, msA_ = 0.f;
    dsp::GainSmoother comp_;
};

// ---------------------------------------------------------------- body shaper
class BodyShaper final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;

private:
    static constexpr int kBands = 9;
    struct Band { dsp::SvfCoeffs c; dsp::Svf s[2]; bool active = false; };
    double sr_ = 44100.0;
    Band bands_[kBands];
    float density_ = 0.f, ms_ = 0.f, rmsA_ = 0.f;
    dsp::GainReductionSmoother up_;   // used with inverted sign for upward gain
};

// ---------------------------------------------------------------- parallel crush bus
class ParallelBus final : public Module {
public:
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void applyDiscrete(const ParamCache& c) noexcept override { tone_ = c.idx(params::ParTone); }
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    float gainReductionDb() const noexcept override { return blockGr_; }

private:
    double sr_ = 44100.0;
    int tone_ = 1;
    float blend_ = 0.f, drive_ = 1.f, thresh_ = -30.f, ratio_ = 10.f, makeup_ = 1.f, blockGr_ = 0.f;
    dsp::GainReductionSmoother gr_;
    dsp::SvfCoeffs t1_, t2_;
    dsp::Svf t1s_[2], t2s_[2];
};

} // namespace lyricore::modules
