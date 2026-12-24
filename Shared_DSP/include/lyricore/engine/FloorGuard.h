// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Floor Guard: keeps the processing from raising the background (mic hiss, mains hum, room tone) in the gaps
// between phrases. Compression with make-up gain and the parallel bus lift quiet sounds, and with them the noise
// floor (up to ~15 dB with the heavier presets). The guard compares the level going into the insert chain with
// the level coming out of it while the singer is silent, and pulls the gaps back down to where they were.
// While the vocal is present it does nothing, so the presets sound the same.
//
// Voice/gap detection runs on the chain's input, which is ahead of its output by the chain latency, so the guard
// opens before the first syllable comes out. It sits before the delay and reverb sends, so their tails are kept.
#pragma once
#include <cmath>

namespace lyricore::engine {

class NoiseFloorGuard {
public:
    void prepare(double sampleRate) noexcept { sr_ = sampleRate; reset(); }
    void reset() noexcept {
        inDb_ = outDb_ = detDb_ = -120.f; floorDb_ = -120.f; holdLeft_ = 0.f; voice_ = false;
        gainDb_ = targetDb_ = 0.f; gain_ = 1.f; started_ = false;
    }

    // Before the insert chain: the mean square of the chain's input for this control block.
    void analyseInput(const float* L, const float* R, int n) noexcept {
        const float dt = float(n / sr_);
        const float db = msDb(L, R, n);
        if (!started_) { inDb_ = detDb_ = floorDb_ = db; started_ = true; }
        inDb_ = follow(inDb_, db, 0.040f, dt);                       // level, for comparing with the output
        detDb_ = db > detDb_ ? db : follow(detDb_, db, 0.040f, dt);  // detector: instant up, so words open it at once
        // noise-floor tracker: follows dips within ~50 ms, creeps up 2 dB per second through the vocal
        floorDb_ = inDb_ < floorDb_ ? follow(floorDb_, inDb_, 0.050f, dt) : floorDb_ + 2.f * dt;
        if (floorDb_ < -110.f) floorDb_ = -110.f;
        const float above = detDb_ - floorDb_;
        if (above > 12.f || detDb_ > -36.f) { voice_ = true; holdLeft_ = 0.15f; }   // a loud signal is never a gap
        else if (above < 8.f) {
            holdLeft_ -= dt;
            if (holdLeft_ <= 0.f) voice_ = false;
        }
    }

    // After the insert chain, before the sends: measures, then applies the gap reduction in place.
    void process(float* L, float* R, int n, bool enabled) noexcept {
        const float dt = float(n / sr_);
        const float db = msDb(L, R, n);
        outDb_ = follow(outDb_, db, 0.040f, dt);
        float target = 0.f;
        if (enabled && !voice_ && inDb_ > -100.f) {
            const float rise = outDb_ - inDb_;                 // how much louder the chain made the gap
            if (rise > kAllowDb) target = -std::fmin(kMaxDb, rise - kAllowDb);
        }
        targetDb_ = target;
        // closing over ~50 ms sounds natural; opening at once never eats the start of a word
        const float tau = target < gainDb_ ? 0.050f : 0.0005f;
        const float startGain = gain_;
        gainDb_ = follow(gainDb_, target, tau, dt);
        gain_ = std::pow(10.f, gainDb_ / 20.f);
        if (startGain == 1.f && gain_ == 1.f) return;
        const float step = (gain_ - startGain) / float(n);
        float g = startGain;
        for (int i = 0; i < n; ++i) { g += step; L[i] *= g; R[i] *= g; }
    }

    float reductionDb() const noexcept { return gainDb_; }   // 0 or negative, for the meters
    bool voice() const noexcept { return voice_; }

    static constexpr float kAllowDb = 1.f;    // a gap may come out up to 1 dB louder than it went in
    static constexpr float kMaxDb = 30.f;     // most the guard ever takes off

private:
    static float msDb(const float* L, const float* R, int n) noexcept {
        double s = 0.0;
        for (int i = 0; i < n; ++i) s += double(L[i]) * L[i] + double(R[i]) * R[i];
        return 10.f * std::log10(float(s / (2.0 * n)) + 1e-14f);
    }
    static float follow(float y, float x, float tau, float dt) noexcept {
        return y + (x - y) * (1.f - std::exp(-dt / tau));
    }

    double sr_ = 48000.0;
    float inDb_ = -120.f, detDb_ = -120.f, outDb_ = -120.f, floorDb_ = -120.f, holdLeft_ = 0.f;
    bool voice_ = false, started_ = false;
    float gainDb_ = 0.f, targetDb_ = 0.f, gain_ = 1.f;
};

} // namespace lyricore::engine
