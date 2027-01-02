// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/engine/Engine.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Denormals.h"

#include <cmath>

namespace lyricore::engine {

using namespace params;

// ============================================================== Slot
void Slot::prepare(const PrepareInfo& info, int maxLatency) {
    module_->prepare(info);
    on_.prepare(info.sampleRate, 10.f);
    trans_.prepare(info.sampleRate, 8.f);
    dry_[0].prepare(maxLatency + kControlBlock + 4);
    dry_[1].prepare(maxLatency + kControlBlock + 4);
    reset();
}

void Slot::reset() noexcept {
    module_->reset();
    dry_[0].reset();
    dry_[1].reset();
    on_.setImmediate(0.f);
    trans_.setImmediate(1.f);
    running_ = false;
    pending_ = false;
}

void Slot::applyNow(const ParamCache& c) noexcept {
    if (!running_) return;   // discrete values are read again when the slot starts
    module_->applyDiscrete(c);
    pending_ = false;
}

void Slot::process(float* L, float* R, int n, const ParamCache& c) noexcept {
    const bool want = enableParam_ < 0 || c.on(static_cast<ParamId>(enableParam_));
    on_.setTarget(want ? 1.f : 0.f);

    // Latency-aligned copy of the input: used for crossfades and, when off, as the output
    // (so a switched-off module keeps the same latency and host compensation never changes).
    const int lat = module_->latency();
    for (int i = 0; i < n; ++i) { dry_[0].push(L[i]); dry_[1].push(R[i]); }
    for (int i = 0; i < n; ++i) {
        dL_[i] = dry_[0].read(lat + n - 1 - i);
        dR_[i] = dry_[1].read(lat + n - 1 - i);
    }

    if (!running_) {
        if (!want) {
            for (int i = 0; i < n; ++i) { L[i] = dL_[i]; R[i] = dR_[i]; }
            return;
        }
        module_->applyDiscrete(c);
        module_->reset();
        pending_ = false;
        trans_.setImmediate(1.f);
        running_ = true;
    }

    // Discrete change (filter type, ratio, saturation type...): fade to the dry signal, switch, fade back.
    if (pending_) {
        if (trans_.current() <= 0.f && !trans_.isSmoothing()) {
            module_->applyDiscrete(c);   // state is kept: modules reset only what the change invalidates
            pending_ = false;
            trans_.setTarget(1.f);
        } else {
            trans_.setTarget(0.f);
        }
    }

    module_->update(c);
    module_->process(L, R, n);
    for (int i = 0; i < n; ++i) {
        const float g = on_.next() * trans_.next();
        L[i] = dL_[i] + g * (L[i] - dL_[i]);
        R[i] = dR_[i] + g * (R[i] - dR_[i]);
    }
    if (!want && on_.current() <= 0.f && !on_.isSmoothing()) running_ = false;
}

// ============================================================== Engine
namespace {

constexpr int kOrders[4][kNumOrderable] = {
    { kSlotEq, kSlotDynEq, kSlotDeEss, kSlotDeHarsh, kSlotComp, kSlotSat, kSlotBody },   // Standard
    { kSlotComp, kSlotEq, kSlotDynEq, kSlotDeEss, kSlotDeHarsh, kSlotSat, kSlotBody },   // Comp>EQ
    { kSlotEq, kSlotBody, kSlotSat, kSlotDynEq, kSlotDeEss, kSlotDeHarsh, kSlotComp },   // Tone First
    { kSlotEq, kSlotDynEq, kSlotComp, kSlotSat, kSlotBody, kSlotDeHarsh, kSlotDeEss },   // DeEss Last
};

int slotForDiscrete(ParamId p) noexcept {
    switch (p) {
        case EqHpfSlope: case EqLpfSlope: case EqB1Type: case EqB2Type: case EqB3Type: case EqB4Type:
            return kSlotEq;
        case DssListen: return kSlotDeEss;
        case FetRatio: case OptoMode: case CompRouting: return kSlotComp;
        case SatType: case SatAutoGain: return kSlotSat;
        case ParTone: return kSlotPar;
        case NrHum: return kSlotCleanup;
        case RiderMode: return kSlotRider;
        default: return -1;
    }
}

constexpr int kMaxSlotLatency = 64;   // largest module latency (saturation, HQ 4x = 57)

} // namespace

Engine::Engine() {
    slots_[kSlotEq].init(&eq_, EqEnable);
    slots_[kSlotDynEq].init(&dynEq_, DeqEnable);
    slots_[kSlotDeEss].init(&deEss_, DssEnable);
    slots_[kSlotComp].init(&comp_, -1);   // FET and opto have their own enables inside
    slots_[kSlotSat].init(&sat_, SatEnable);
    slots_[kSlotBody].init(&body_, BodyEnable);
    slots_[kSlotPar].init(&par_, ParEnable);
    slots_[kSlotDeHarsh].init(&deHarsh_, DhEnable);
    slots_[kSlotCleanup].init(&cleanup_, -1);   // gate/hum/noise reduction/de-reverb have their own switches
    slots_[kSlotRider].init(&rider_, RiderEnable);
    slots_[kSlotPitch].init(&pitch_, -1);   // active when Pitch Corr, Formant or the Morph Wheel is on
    for (int i = 0; i < kNumOrderable; ++i) custom_[i].store(kOrders[0][i]);
}

void Engine::prepare(double sampleRate, int maxBlockSize) {
    sr_ = sampleRate;
    maxBlock_ = maxBlockSize;
    cache_.sampleRate = sr_;

    // Pick up the current parameter values without smoothing.
    state_.forEachChange([](ParamId, float) {});
    lastCharacter_ = state_.getInt(params::PitchCharacter);   // the current character is taken as already applied
    (void)state_.takeQuiet(params::PitchCharacter);
    for (int p = 0; p < kNumParams; ++p) {
        const ParamId id = static_cast<ParamId>(p);
        cache_.v[p] = state_.get(id);
        smooth_[p].prepare(sr_, kParams[p].smoothingMs);
        smooth_[p].setImmediate(cache_.v[p]);
    }
    cache_.amount = cache_.pct(Amount);
    appliedHostLive_ = hostLive_.load(std::memory_order_relaxed);
    tracking_ = cache_.idx(Mode) == 0 || appliedHostLive_;
    cache_.tracking = tracking_;
    selectOrder(cache_.idx(ChainOrder));

    guard_.prepare(sr_);
    const PrepareInfo info{ sr_, kControlBlock };
    for (int k = 0; k < kNumSlots; ++k) slots_[k].prepare(info, kMaxSlotLatency);
    slots_[kSlotCleanup].prepare(info, cleanup_.maxLatency());   // prepared again with its larger maximum
    slots_[kSlotPitch].prepare(info, pitch_.maxLatency());
    morph_.prepare(sr_);
    sat_.selectOversampling(cache_);
    cleanup_.selectConfig(cache_);
    pitch_.selectConfig(cache_);
    leveler_.prepare(sr_);

    ducker_.prepare(sr_);
    delay_.prepare(sr_);
    reverb_.prepare(sr_);
    stereo_.prepare(sr_);
    stereo_.applyDiscrete(cache_);
    limiter_.prepare(sr_, tracking_);

    const int maxLatency = kMaxSlotLatency * kNumSlots + cleanup_.maxLatency() + pitch_.maxLatency() + int(0.002 * sr_) + 64;
    dryDelay_[0].prepare(maxLatency + kControlBlock);
    dryDelay_[1].prepare(maxLatency + kControlBlock);

    globalFade_.prepare(sr_, 8.f);
    globalFade_.setImmediate(1.f);
    pendingGlobal_ = false;
    phase_ = GlobalPhase::Idle;
    inGain_.prepare(sr_, 20.f);
    autoGain_.prepare(sr_, 1000.f);
    autoGain_.setImmediate(1.f);
    outGain_.prepare(sr_, 20.f);
    matchGain_.prepare(sr_, 200.f);
    mix_.prepare(sr_, 5.f);
    bypass_.prepare(sr_, 20.f);
    inGain_.setImmediate(dsp::dbToGain(cache_[InputGain]));
    outGain_.setImmediate(dsp::dbToGain(cache_[OutputGain]));
    matchGain_.setImmediate(1.f);
    mix_.setImmediate(cache_.pct(Mix));
    bypass_.setImmediate(cache_.on(Bypass) ? 1.f : 0.f);

    // K-weighting approximation (ITU-R BS.1770 pre-filter shape): +4 dB shelf above ~1.5 kHz, HPF ~38 Hz.
    kShelf_ = dsp::SvfCoeffs::make(dsp::FilterType::HighShelf, sr_, 1500.f, 0.71f, 4.f);
    kHp_ = dsp::SvfCoeffs::make(dsp::FilterType::HighPass, sr_, 38.f, 0.5f);
    msA_ = dsp::timeCoeff(sr_, 3000.f);

    meters_.input.prepare(sr_);
    meters_.output.prepare(sr_);
    meters_.fet.prepare(sr_);
    meters_.opto.prepare(sr_);
    meters_.deEsser.prepare(sr_);
    meters_.limiter.prepare(sr_);

    latency_.store(computeLatency());
    prepared_ = true;
    reset();
}

void Engine::reset() noexcept {
    for (auto& s : slots_) s.reset();
    sat_.selectOversampling(cache_);
    cleanup_.selectConfig(cache_);
    pitch_.selectConfig(cache_);
    morph_.reset();
    leveler_.reset();
    guard_.reset();
    autoGain_.setImmediate(1.f);
    ducker_.reset();
    delay_.reset();
    reverb_.reset();
    stereo_.reset();
    limiter_.reset();
    dryDelay_[0].reset();
    dryDelay_[1].reset();
    for (int ch = 0; ch < 2; ++ch) { kDry_[ch].reset(); kProc_[ch].reset(); }
    msDry_ = msProc_ = 0.f;
}

bool Engine::setCustomOrder(const std::array<int, kNumOrderable>& order) noexcept {
    bool seen[kNumOrderable] = {};
    for (int v : order) {
        if (v < 0 || v >= kNumOrderable || seen[v]) return false;
        seen[v] = true;
    }
    for (int i = 0; i < kNumOrderable; ++i) custom_[i].store(order[size_t(i)], std::memory_order_relaxed);
    customDirty_.store(true, std::memory_order_release);
    return true;
}

std::array<int, kNumOrderable> Engine::customOrder() const noexcept {
    std::array<int, kNumOrderable> o{};
    for (int i = 0; i < kNumOrderable; ++i) o[size_t(i)] = custom_[i].load(std::memory_order_relaxed);
    return o;
}

void Engine::selectOrder(int idx) noexcept {
    if (idx >= 0 && idx < 4) {
        for (int i = 0; i < kNumOrderable; ++i) order_[i] = kOrders[idx][i];
    } else {
        for (int i = 0; i < kNumOrderable; ++i) order_[i] = custom_[i].load(std::memory_order_relaxed);
    }
}

int Engine::computeLatency() const noexcept {
    int total = limiter_.latency();
    for (const auto& s : slots_) total += s.latency();
    return total;
}

void Engine::drainParameterChanges() noexcept {
    if (hostLive_.load(std::memory_order_relaxed) != appliedHostLive_ && !pendingGlobal_) requestGlobalChange();
    if (customDirty_.exchange(false, std::memory_order_acquire) && cache_.idx(ChainOrder) == 4) requestGlobalChange();
    state_.forEachChange([this](ParamId p, float v) {
        const ParamDef& d = kParams[p];
        if (!d.isDiscrete()) { smooth_[p].setTarget(v); return; }
        cache_.v[p] = v;
        // These change latency, so they go through the flush-and-fade global transition.
        if (p == Mode || p == Oversample || p == ChainOrder || p == NrEnable || p == DrvEnable ||
            p == PitchEnable || p == FmtEnable || p == MorphEnable || p == PitchSound) { requestGlobalChange(); return; }
        if (p == PitchCharacter) {
            // Choosing a vocal character writes its settings into the pitch controls (lock-free; the host
            // sees the new values like any other change, and the user can edit them afterwards). Restoring
            // a session or loading a preset sets the character quietly, and re-sending the same character
            // writes nothing, so saved settings are never overwritten.
            const int c = int(v + 0.5f);
            const bool quiet = state_.takeQuiet(p);
            const bool changed = c != lastCharacter_;
            lastCharacter_ = c;
            if (quiet || !changed) return;
            const auto& ch = modules::characterProfile(int(v + 0.5f));
            state_.set(PitchSpeed, ch.speed);
            state_.set(PitchHumanize, ch.humanize);
            state_.set(PitchTransition, ch.transition);
            state_.set(PitchStrength, ch.strength);
            state_.set(PitchMode, float(ch.mode));
            state_.set(PitchFormantKeep, ch.keepFormant ? 1.f : 0.f);
            state_.set(FmtEnable, ch.formantOn ? 1.f : 0.f);
            state_.set(FmtShift, ch.formantShift);
            if (ch.sound >= 0) state_.set(PitchSound, float(ch.sound));
            if (ch.scale >= 0) state_.set(PitchScale, float(ch.scale));
            return;
        }
        if (p == PitchVoice) {
            // the quick voice range writes the two range controls (Custom leaves them); quiet = restored, untouched
            const int r = int(v + 0.5f);
            if (state_.takeQuiet(p) || r <= 0) return;
            static constexpr float lo[] = { 0.f, 50.f, 70.f, 150.f }, hi[] = { 0.f, 500.f, 1000.f, 1600.f };
            state_.set(PitchRangeLow, lo[std::min(r, 3)]);
            state_.set(PitchRangeHigh, hi[std::min(r, 3)]);
            return;
        }
        if (p == StMonoCheck) { stereo_.applyDiscrete(cache_); return; }
        const int s = slotForDiscrete(p);
        if (s >= 0) slots_[s].markDiscreteChange();
    });
}

void Engine::advanceControl(int n) noexcept {
    for (int p = 0; p < kNumParams; ++p)
        if (!kParams[p].isDiscrete()) cache_.v[p] = smooth_[p].skip(n);
    cache_.amount = cache_.pct(Amount);
    cache_.tracking = tracking_;
    const float hardTune = morph_.apply(cache_, n);   // the Morph Wheel layer on top of the user's values
    cache_.pitchEngage = cache_.on(PitchEnable) ? 1.f : hardTune;
}

void Engine::requestGlobalChange() noexcept {
    pendingGlobal_ = true;
    if (phase_ == GlobalPhase::Idle || phase_ == GlobalPhase::FadingIn) {
        phase_ = GlobalPhase::FadingOut;
        globalFade_.setTarget(0.f);
    }
}

void Engine::stepGlobalPhase(int n) noexcept {
    switch (phase_) {
        case GlobalPhase::Idle:
            break;
        case GlobalPhase::FadingOut:
            if (globalFade_.current() <= 0.f && !globalFade_.isSmoothing()) {
                phase_ = GlobalPhase::Flushing;
                phaseCount_ = latency_.load(std::memory_order_relaxed) + kControlBlock;
            }
            break;
        case GlobalPhase::Flushing:
            phaseCount_ -= n;
            if (phaseCount_ <= 0) {
                applyGlobalPending();
                phase_ = GlobalPhase::Settling;
                phaseCount_ = latency_.load(std::memory_order_relaxed) + kControlBlock;
            }
            break;
        case GlobalPhase::Settling:
            phaseCount_ -= n;
            if (phaseCount_ <= 0) {
                if (pendingGlobal_) { phase_ = GlobalPhase::Flushing; phaseCount_ = 0; break; }   // another change arrived
                phase_ = GlobalPhase::FadingIn;
                globalFade_.setTarget(1.f);
            }
            break;
        case GlobalPhase::FadingIn:
            if (globalFade_.current() >= 1.f && !globalFade_.isSmoothing()) phase_ = GlobalPhase::Idle;
            break;
    }
}

void Engine::applyGlobalPending() noexcept {
    appliedHostLive_ = hostLive_.load(std::memory_order_relaxed);
    tracking_ = cache_.idx(Mode) == 0 || appliedHostLive_;
    cache_.tracking = tracking_;
    selectOrder(cache_.idx(ChainOrder));
    sat_.selectOversampling(cache_);
    slots_[kSlotSat].applyNow(cache_);
    cleanup_.selectConfig(cache_);
    pitch_.selectConfig(cache_);
    limiter_.setTracking(tracking_);
    latency_.store(computeLatency(), std::memory_order_relaxed);
    pendingGlobal_ = false;
}

void Engine::process(float* const* io, int numChannels, int numSamples) noexcept {
    if (!prepared_ || numChannels < 1 || numSamples <= 0) return;
    dsp::ScopedNoDenormals noDenormals;
    drainParameterChanges();

    float* inL = io[0];
    float* inR = numChannels > 1 ? io[1] : io[0];
    for (int off = 0; off < numSamples; off += kControlBlock) {
        const int n = numSamples - off < kControlBlock ? numSamples - off : kControlBlock;
        for (int i = 0; i < n; ++i) { bufL_[i] = inL[off + i]; bufR_[i] = inR[off + i]; }
        processBlock(bufL_, bufR_, n);
        if (numChannels > 1) {
            for (int i = 0; i < n; ++i) { inL[off + i] = bufL_[i]; inR[off + i] = bufR_[i]; }
        } else {
            for (int i = 0; i < n; ++i) inL[off + i] = 0.5f * (bufL_[i] + bufR_[i]);
        }
    }
}

void Engine::processBlock(float* L, float* R, int n) noexcept {
    advanceControl(n);
    stepGlobalPhase(n);
    const ParamCache& c = cache_;

    // ---- input stage (the global fade is applied here and again at the output)
    inGain_.setTarget(dsp::dbToGain(c[InputGain]));
    {
        const float trim = leveler_.process(L, R, n, c.on(AutoInput));   // analyses the raw input
        autoGain_.setTarget(dsp::dbToGain(trim));
        autoTrimDb_.store(trim, std::memory_order_relaxed);
    }
    for (int i = 0; i < n; ++i) {
        const float fade = globalFade_.next();
        fadeVals_[i] = fade;
        L[i] *= fade;
        R[i] *= fade;
        dryDelay_[0].push(L[i]);
        dryDelay_[1].push(R[i]);
        const float g = inGain_.next() * autoGain_.next();
        L[i] *= g;
        R[i] *= g;
    }
    {
        const float* ch[2] = { L, R };
        meters_.input.process(ch, 2, n);
    }

    // ---- insert chain (the Floor Guard measures what goes in and what comes out)
    guard_.analyseInput(L, R, n);
    slots_[kSlotCleanup].process(L, R, n, c);
    slots_[kSlotPitch].process(L, R, n, c);
    for (int k = 0; k < kNumOrderable; ++k) slots_[order_[k]].process(L, R, n, c);
    slots_[kSlotRider].process(L, R, n, c);
    slots_[kSlotPar].process(L, R, n, c);
    guard_.process(L, R, n, c.on(FloorGuard));
    guardDb_.store(guard_.reductionDb(), std::memory_order_relaxed);

    // ---- send effects with smart ducking
    for (int i = 0; i < n; ++i) send_[i] = 0.5f * (L[i] + R[i]);
    ducker_.update(c);
    ducker_.process(send_, active_, n);
    delay_.setTempo(tempo_.load(std::memory_order_relaxed));
    delay_.update(c);
    delay_.process(send_, active_, dlyL_, dlyR_, n);
    reverb_.update(c);
    reverb_.process(send_, active_, revL_, revR_, n);
    for (int i = 0; i < n; ++i) { dlyL_[i] += revL_[i]; dlyR_[i] += revR_[i]; }

    // ---- stereo, output gain, limiter
    stereo_.update(c);
    stereo_.process(L, R, dlyL_, dlyR_, L, R, n);
    outGain_.setTarget(dsp::dbToGain(c[OutputGain]));
    for (int i = 0; i < n; ++i) { const float g = outGain_.next(); L[i] *= g; R[i] *= g; }
    limiter_.update(c);
    limiter_.process(L, R, n);

    // ---- latency-aligned dry, dry/wet, gain-matched bypass
    const int lat = latency_.load(std::memory_order_relaxed);
    mix_.setTarget(c.pct(Mix));
    bypass_.setTarget(c.on(Bypass) ? 1.f : 0.f);
    float sumDry = 0.f, sumProc = 0.f;
    for (int i = 0; i < n; ++i) {
        const float dl = dryDelay_[0].read(lat + n - 1 - i), dr = dryDelay_[1].read(lat + n - 1 - i);
        const float m = mix_.next();
        const float wl = dl + m * (L[i] - dl), wr = dr + m * (R[i] - dr);
        // K-weighted loudness of both paths (mono sum)
        const float kd = kDry_[1].process(kDry_[0].process(0.5f * (dl + dr), kShelf_), kHp_);
        const float kp = kProc_[1].process(kProc_[0].process(0.5f * (wl + wr), kShelf_), kHp_);
        sumDry += kd * kd;
        sumProc += kp * kp;
        const float bp = bypass_.next();
        const float mg = matchGain_.next();
        const float fade = fadeVals_[i];
        L[i] = (wl + bp * (dl * mg - wl)) * fade;
        R[i] = (wr + bp * (dr * mg - wr)) * fade;
    }
    const float a = 1.f - std::pow(1.f - msA_, float(n));
    msDry_ += a * (sumDry / float(n) - msDry_);
    msProc_ += a * (sumProc / float(n) - msProc_);
    if (!c.on(GainMatch)) matchGain_.setTarget(1.f);
    else if (msDry_ > 1e-7f && msProc_ > 1e-7f)   // hold the last match through silence
        matchGain_.setTarget(std::fmin(8.f, std::fmax(0.125f, std::sqrt(msProc_ / msDry_))));   // +/-18 dB

    // ---- meters
    {
        const float* ch[2] = { L, R };
        meters_.output.process(ch, 2, n);
    }
    meters_.fet.pushBlock(slots_[kSlotComp].running() ? comp_.fetGr() : 0.f, n);
    meters_.opto.pushBlock(slots_[kSlotComp].running() ? comp_.optoGr() : 0.f, n);
    meters_.deEsser.pushBlock(slots_[kSlotDeEss].running() ? deEss_.gainReductionDb() : 0.f, n);
    meters_.limiter.pushBlock(limiter_.blockGr(), n);
}

} // namespace lyricore::engine
