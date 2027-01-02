// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Pitch correction and formant shifting.
//
//   PitchDetector   McLeod Pitch Method (normalised square difference, McLeod & Wyvill 2005), FFT-based.
//   PitchCorrector  key/scale/MIDI targeting with retune speed, humanize, transition and strength;
//                   pitch-synchronous overlap-add (TD-PSOLA, Moulines & Charpentier 1990) re-spaces
//                   single voice cycles, so formants stay where they are unless Formant Keep is off
//                   or a formant shift is set (grains are then resampled).
// Original implementations of published methods; no third-party code.
#pragma once

#include "lyricore/dsp/Fft.h"
#include "lyricore/engine/Module.h"
#include "lyricore/modules/ClassicTune.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <cstdint>
#include <vector>

namespace lyricore::modules {

using engine::Module;
using engine::ParamCache;
using engine::PrepareInfo;

class PitchDetector {
public:
    void prepare(int maxWindow);
    // x: `window` samples, oldest first. Returns the fundamental in Hz, or 0 if unvoiced.
    float detect(const float* x, int window, double sampleRate, float minHz, float maxHz, float& clarity) noexcept;

private:
    // The autocorrelation of a real window of W samples (zero-padded to N = 2W) is computed with half-size complex
    // FFTs (M = W points), packing even and odd samples into the real and imaginary parts: about half the work of
    // N-point transforms, same result. One FFT size per window size (the Mix window and the Tracking window).
    struct Half { dsp::Fft fft; std::vector<float> cosN, sinN; };   // twiddles e^{-j 2 pi k / N}, k = 0..M
    Half half_[2];
    std::vector<float> re_, im_, nsdf_;
};

// Notes the MIDI guide may target (desktop only; MPC effects receive no MIDI). Thread-safe.
class MidiGuide {
public:
    void noteOn(int note) noexcept { if (note >= 0 && note < 128) bits_[note >> 5].fetch_or(1u << (note & 31), std::memory_order_relaxed); }
    void noteOff(int note) noexcept { if (note >= 0 && note < 128) bits_[note >> 5].fetch_and(~(1u << (note & 31)), std::memory_order_relaxed); }
    void allOff() noexcept { for (auto& b : bits_) b.store(0u, std::memory_order_relaxed); }
    bool held(int note) const noexcept { return note >= 0 && note < 128 && (bits_[note >> 5].load(std::memory_order_relaxed) >> (note & 31)) & 1u; }
    bool any() const noexcept { for (auto& b : bits_) if (b.load(std::memory_order_relaxed)) return true; return false; }

private:
    std::atomic<uint32_t> bits_[4] = {};
};

class WorldTune;

class PitchCorrector final : public Module {
public:
    explicit PitchCorrector(const MidiGuide* guide = nullptr) noexcept;
    ~PitchCorrector() override;
    void prepare(const PrepareInfo& info) override;
    void reset() noexcept override;
    void update(const ParamCache& c) noexcept override;
    void process(float* L, float* R, int n) noexcept override;
    int latency() const noexcept override { return active_ ? latency_ : 0; }
    int maxLatency() const noexcept;
    // Latency-changing: called by the engine only while its output is muted.
    void selectConfig(const ParamCache& c) noexcept;

    // UI read-outs
    float detectedHz() const noexcept { return outHz_.load(std::memory_order_relaxed); }
    float targetNote() const noexcept { return outNote_.load(std::memory_order_relaxed); }      // MIDI note number, -1 = none
    float correctionCents() const noexcept { return outCents_.load(std::memory_order_relaxed); }

private:
    struct Mark { double pos; float period; };   // fractional: marks are aligned to a fraction of a sample
    struct Entry { int64_t time; float ratio, period; bool voiced; };

    float readInterp(const std::vector<float>& ring, double pos) const noexcept;
    void runDetection() noexcept;
    const Entry& entryAt(int64_t time) const noexcept;
    void addGrain() noexcept;
    int nearestAllowedNote(float midi) const noexcept;

    const MidiGuide* guide_;
    double sr_ = 44100.0;
    bool active_ = false, tracking_ = false;
    int latency_ = 0, latencyMix_ = 0, latencyTrk_ = 0;
    int ring_ = 16384, mask_ = 16383;
    int window_ = 2048, windowMix_ = 2048, windowTrk_ = 1024, hop_ = 256, hopCount_ = 0;
    std::vector<float> inL_, inR_, inM_, accL_, accR_, work_;
    PitchDetector detector_;
    int64_t t_ = 0;                       // samples written so far
    // analysis marks
    static constexpr int kMarks = 64;
    Mark marks_[kMarks] = {};
    int markHead_ = 0, markCount_ = 0;
    double lastMark_ = 0.0;
    float markCorr(double ref, double pos, int half, int stride) const noexcept;
    // detection history (ratio/period by time)
    static constexpr int kEntries = 64;
    Entry entries_[kEntries] = {};
    int entryHead_ = 0, entryCount_ = 0;
    double nextSynth_ = 0.0;
    // correction state (semitones)
    float minHz_ = 60.f, maxHz_ = 1000.f, curNote_ = -1.f, noteSm_ = -1.f, mAvg_ = 0.f, corrSm_ = 0.f;
    bool wasVoiced_ = false;
    // parameters
    int key_ = 0, scale_ = 0;
    bool robotic_ = false, keepFormant_ = true, midi_ = false;
    float speedMs_ = 40.f, humanize_ = 0.3f, transitionMs_ = 60.f, strength_ = 1.f, transpose_ = 0.f, detune_ = 0.f;
    float formantShift_ = 0.f, engage_ = 0.f;
    bool pitchOn_ = false;
    // Tune Sound Natural / Classic (Mix mode): the classic correction, written into accL_/accR_ in time with the
    // input so the rest of the path (wet ramp, latency) is shared
    classictune::Corrector classic_;
    int sound_ = 0, latencyClassic_ = 0;
    bool useClassic_ = false;
    // Tune Sound Best (Mix mode): WORLD re-synthesis on its own thread (WorldTune.h)
    std::unique_ptr<WorldTune> world_;
    bool useWorld_ = false;
    // Wet amount: 0 = the delayed input passes through untouched (Morph Wheel on but not at Hard Tune,
    // Formant at 0 st), 1 = resynthesised. Ramped so engaging never clicks.
    float wet_ = 0.f, wetTarget_ = 0.f, wetCoef_ = 0.f;
    std::atomic<float> outHz_{0.f}, outNote_{-1.f}, outCents_{0.f};
};

// Vocal character settings (pitch.character): values written into the parameters when chosen.
struct CharacterProfile { float speed, humanize, transition, strength; int mode; bool keepFormant; bool formantOn; float formantShift;
                          int sound = -1, scale = -1; };   // sound / scale: -1 = leave as set
const CharacterProfile& characterProfile(int index) noexcept;

} // namespace lyricore::modules
