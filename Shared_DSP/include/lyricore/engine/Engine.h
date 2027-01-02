// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// The Lyricore engine: the whole vocal chain behind one process() call.
// Both the desktop and the MPC wrappers drive this class and nothing else.
//
// Threading: params() may be written from any thread. prepare() and setCustomOrder() are for the
// non-audio thread (prepare allocates). process() is real-time safe. meters() is read from the UI.
#pragma once

#include "Module.h"

#include "lyricore/dsp/DelayLine.h"
#include "lyricore/dsp/Meters.h"
#include "lyricore/dsp/Smoothing.h"
#include "lyricore/dsp/Svf.h"
#include "lyricore/modules/DynamicsModules.h"
#include "lyricore/modules/EqModules.h"
#include "lyricore/modules/FxModules.h"
#include "lyricore/modules/IntelligentModules.h"
#include "lyricore/modules/PitchModule.h"
#include "lyricore/morph/MorphEngine.h"
#include "lyricore/engine/FloorGuard.h"
#include "lyricore/params/ParameterState.h"

#include <array>
#include <atomic>

namespace lyricore::engine {

// Wraps an insert module: crossfaded enable, click-free discrete changes, constant latency.
class Slot {
public:
    void init(Module* m, int enableParam) noexcept { module_ = m; enableParam_ = enableParam; }
    void prepare(const PrepareInfo& info, int maxLatency);   // maxLatency: the most this module can ever add
    void reset() noexcept;
    void markDiscreteChange() noexcept { pending_ = true; }
    void applyNow(const ParamCache& c) noexcept;           // apply discrete params immediately (output muted)
    void process(float* L, float* R, int n, const ParamCache& c) noexcept;
    int latency() const noexcept { return module_->latency(); }
    bool running() const noexcept { return running_; }
    Module* module() const noexcept { return module_; }

private:
    Module* module_ = nullptr;
    int enableParam_ = -1;   // -1 = always on (module manages its own sub-enables)
    dsp::LinearSmoother on_, trans_;
    bool running_ = false, pending_ = false;
    dsp::DelayLine dry_[2];
    float dL_[kControlBlock] = {}, dR_[kControlBlock] = {};
};

// Re-orderable inserts first (0..kNumOrderable-1), then the fixed-position slots.
enum SlotId : int {
    kSlotEq, kSlotDynEq, kSlotDeEss, kSlotDeHarsh, kSlotComp, kSlotSat, kSlotBody, kNumOrderable,
    kSlotCleanup = kNumOrderable, kSlotPitch, kSlotRider, kSlotPar, kNumSlots
};

struct EngineMeters {
    dsp::LevelMeter input, output;
    dsp::GainReductionMeter fet, opto, deEsser, limiter;
};

class Engine {
public:
    Engine();

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept;

    params::ParameterState& params() noexcept { return state_; }
    EngineMeters& meters() noexcept { return meters_; }

    void setTempo(double bpm) noexcept { tempo_.store(bpm, std::memory_order_relaxed); }
    // A host that knows when the track is being recorded or monitored live (Roomtune) asks for Tracking mode's
    // low latency then, without touching the saved Mode: the chain switches with the usual click-free transition.
    void setHostLive(bool live) noexcept { hostLive_.store(live, std::memory_order_relaxed); }
    bool hostLive() const noexcept { return hostLive_.load(std::memory_order_relaxed); }

    // Order of the seven re-orderable insert slots used when Chain Order = Custom.
    // Returns false (and changes nothing) unless it is a permutation of 0..6.
    bool setCustomOrder(const std::array<int, kNumOrderable>& order) noexcept;
    std::array<int, kNumOrderable> customOrder() const noexcept;

    // In-place processing. numChannels 1 or 2; mono is processed as dual mono and summed back.
    void process(float* const* io, int numChannels, int numSamples) noexcept;

    // Total plugin latency in samples for the current mode/oversampling. Report this to the host.
    int latencySamples() const noexcept { return latency_.load(std::memory_order_relaxed); }

    // For the UI: current Auto Input trim and Vocal Rider gain, in dB.
    float autoInputDb() const noexcept { return autoTrimDb_.load(std::memory_order_relaxed); }
    float riderGainDb() const noexcept { return rider_.gainDb(); }
    float pitchDetectedHz() const noexcept { return pitch_.detectedHz(); }
    float pitchTargetNote() const noexcept { return pitch_.targetNote(); }
    float pitchCorrectionCents() const noexcept { return pitch_.correctionCents(); }
    // For the visual EQ: the dynamic EQ bands' current gain and the de-esser bands' reduction, in dB.
    float dynEqGainDb(int band) const noexcept { return dynEq_.bandGainDb(band & 1); }
    float deEssLowDb() const noexcept { return deEss_.lowReductionDb(); }
    float deEssHighDb() const noexcept { return deEss_.highReductionDb(); }
    float floorGuardDb() const noexcept { return guardDb_.load(std::memory_order_relaxed); }   // 0 or negative

    // MIDI-guided correction (desktop). Any thread.
    void midiNoteOn(int note) noexcept { midi_.noteOn(note); }
    void midiNoteOff(int note) noexcept { midi_.noteOff(note); }
    void midiAllOff() noexcept { midi_.allOff(); }

    // Sound Morph Wheel saved positions and read-outs. Any thread.
    morph::MorphEngine& morph() noexcept { return morph_; }

    const ParamCache& cache() const noexcept { return cache_; }   // for tests

private:
    int lastCharacter_ = 0;   // last vocal character whose settings were written
    void drainParameterChanges() noexcept;
    void advanceControl(int n) noexcept;
    void applyGlobalPending() noexcept;
    void processBlock(float* L, float* R, int n) noexcept;
    int computeLatency() const noexcept;
    void selectOrder(int orderIndex) noexcept;

    params::ParameterState state_;
    ParamCache cache_;
    dsp::LinearSmoother smooth_[params::kNumParams];
    double sr_ = 44100.0;
    int maxBlock_ = 512;
    bool prepared_ = false;

    modules::SubtractiveEq eq_;
    modules::DynamicEq dynEq_;
    modules::DeEsser deEss_;
    modules::Compression comp_;
    modules::Saturation sat_;
    modules::BodyShaper body_;
    modules::ParallelBus par_;
    modules::Cleanup cleanup_;
    modules::DeHarsher deHarsh_;
    modules::VocalRider rider_;
    modules::InputLeveler leveler_;
    modules::MidiGuide midi_;
    modules::PitchCorrector pitch_{ &midi_ };
    morph::MorphEngine morph_;
    Slot slots_[kNumSlots];
    int order_[kNumOrderable] = { 0, 1, 2, 3, 4, 5, 6 };
    std::atomic<int> custom_[kNumOrderable];
    std::atomic<bool> customDirty_{false};
    bool tracking_ = false;

    modules::SmartDucker ducker_;
    modules::VocalDelay delay_;
    modules::VocalReverb reverb_;
    modules::StereoStage stereo_;
    modules::OutputLimiter limiter_;

    // Global transitions (mode, oversampling, chain order). Input and output fade together, the
    // pipeline is flushed with silence, the change is applied, the pipeline settles, then both fade
    // back in. Every junction between old and new settings happens in silence: about 25 ms dip.
    enum class GlobalPhase { Idle, FadingOut, Flushing, Settling, FadingIn };
    dsp::LinearSmoother globalFade_;
    GlobalPhase phase_ = GlobalPhase::Idle;
    int phaseCount_ = 0;
    bool pendingGlobal_ = false;
    float fadeVals_[kControlBlock] = {};
    void requestGlobalChange() noexcept;
    void stepGlobalPhase(int n) noexcept;

    dsp::GainSmoother inGain_, autoGain_, outGain_, matchGain_;
    std::atomic<float> autoTrimDb_{0.f};
    dsp::LinearSmoother mix_, bypass_;
    dsp::DelayLine dryDelay_[2];
    std::atomic<int> latency_{0};
    std::atomic<double> tempo_{120.0};
    std::atomic<bool> hostLive_{false};
    bool appliedHostLive_ = false;

    // gain-matched bypass: K-weighted loudness of dry and processed signals
    dsp::SvfCoeffs kShelf_, kHp_;
    dsp::Svf kDry_[2], kProc_[2];
    float msDry_ = 0.f, msProc_ = 0.f, msA_ = 0.f;
    NoiseFloorGuard guard_;
    std::atomic<float> guardDb_{ 0.f };

    EngineMeters meters_;
    float bufL_[kControlBlock], bufR_[kControlBlock];
    float send_[kControlBlock], active_[kControlBlock];
    float dlyL_[kControlBlock], dlyR_[kControlBlock], revL_[kControlBlock], revR_[kControlBlock];
};

} // namespace lyricore::engine
