// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Tune Sound "Best": pitch correction by analysis and re-synthesis with the WORLD vocoder (M. Morise, modified BSD
// licence, third_party/world). Every 5 ms the voice is measured for its pitch (Lyricore's McLeod detector), its
// tone (spectral envelope, CheapTrick) and its breath (band aperiodicity, D4C); only the pitch is moved to the
// target note, and the voice is rebuilt with WORLD's streaming synthesiser. The tone stays the singer's own at any
// correction, which is why it sounds cleaner than moving the waveform.
//
// It needs to hear ahead, so it adds about 120 ms of latency (reported to the host, which compensates on
// playback): it is for mixing and playback. Tracking mode (live monitoring) uses the low-latency engine.
//
// The work runs on its own thread, a chunk (1024 samples at 44.1 kHz) at a time, with one chunk of margin; the
// audio thread only copies. If the analysis is late (a very busy computer), the audio thread waits up to 250 ms,
// which also makes offline rendering (faster than real time) exact; after that it plays the input unprocessed.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace lyricore::modules {

class MidiGuide;

class WorldTune {
public:
    struct Settings {
        int key = 0;
        uint16_t scaleMask = 0xFFF;   // bit k: pitch class key + k allowed
        bool midi = false;
        const MidiGuide* guide = nullptr;
        float speedMs = 40.f, humanize = 0.3f, strength = 1.f, transpose = 0.f;
        bool robotic = false, tune = true;   // tune = correct to notes (else only transpose / formant)
        float formantShift = 0.f;            // semitones
        bool keepFormant = true;             // off: the tone moves with the pitch (the "chipmunk" way)
        float minHz = 70.f, maxHz = 1000.f;
    };

    WorldTune();
    ~WorldTune();
    void prepare(double sampleRate);   // allocates, starts the worker
    void reset() noexcept;             // call only while the output is muted (the engine's config transition)
    int latency() const noexcept { return latency_; }
    void set(const Settings& s) noexcept;   // any thread
    // mono in (the voice), out = re-synthesised voice delayed by latency(); n <= 32
    void process(const float* in, float* out, int n) noexcept;
    float detectedHz() const noexcept { return outHz_.load(std::memory_order_relaxed); }
    float correctionCents() const noexcept { return outCents_.load(std::memory_order_relaxed); }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    int latency_ = 0;
    std::atomic<float> outHz_{0.f}, outCents_{0.f};
};

} // namespace lyricore::modules
