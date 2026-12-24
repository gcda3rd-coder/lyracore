// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "lyricore/morph/MorphEngine.h"

#include <cmath>

namespace lyricore::morph {

using namespace params;

namespace {
// Offsets are in normalised units at full depth (examples: +0.30 on Drive = +7.2 dB;
// +0.10 on Low Cut = 80 -> 110 Hz; -0.35 on High Cut = 20 -> 10 kHz; +0.60 on a body macro = +60%).
const MorphDestination kDest[kDestinations] = {
    { "Clean",      {{ { EqHpfFreq, 0.10f }, { SatDrive, -0.30f }, { BodyClarity, 0.40f }, { DhAmount, 0.30f },
                       { RevMix, -0.20f }, { DlyMix, -0.20f }, { FetAmount, -0.10f } }}, 7 },
    { "Warm",       {{ { BodyWarmth, 0.60f }, { BodyThickness, 0.30f }, { SatDrive, 0.20f }, { EqB4Gain, -0.10f },
                       { SatTone, -0.30f } }}, 5 },
    { "Thick",      {{ { BodyThickness, 0.70f }, { BodyChest, 0.50f }, { BodyDensity, 0.50f }, { ParBlend, 0.30f },
                       { OptoAmount, 0.20f } }}, 5 },
    { "Bright",     {{ { BodyBrightness, 0.60f }, { BodyAir, 0.40f }, { BodyPresence, 0.30f }, { SatTone, 0.30f },
                       { EqB4Gain, 0.10f } }}, 5 },
    { "Aggressive", {{ { FetAmount, 0.35f }, { SatDrive, 0.40f }, { BodyPresence, 0.40f }, { DssHighRange, 0.20f } }}, 4 },
    { "Airy",       {{ { BodyAir, 0.70f }, { RevMix, 0.15f }, { DlyMix, 0.10f }, { RevDecay, 0.15f }, { BodyClarity, 0.20f } }}, 5 },
    { "Vintage",    {{ { EqLpfFreq, -0.35f }, { EqHpfFreq, 0.25f }, { SatDrive, 0.35f }, { RevDamping, 0.30f },
                       { DlyWow, 0.40f }, { BodyWarmth, 0.30f } }}, 6 },
    { "Modern",     {{ { BodyAir, 0.40f }, { BodyPresence, 0.30f }, { FetAmount, 0.20f }, { OptoAmount, 0.20f },
                       { DssLowRange, 0.20f }, { StSpread, 0.20f } }}, 6 },
    { "Wide",       {{ { StWidth, 0.30f }, { StSpread, 0.60f }, { DlyWidth, 0.30f }, { RevWidth, 0.30f }, { DlyMix, 0.10f } }}, 5 },
    { "Intimate",   {{ { RevMix, -0.30f }, { DlyMix, -0.30f }, { BodyDensity, 0.40f }, { BodyChest, 0.30f },
                       { OptoAmount, 0.25f }, { StWidth, -0.20f } }}, 6 },
    { "Radio",      {{ { EqHpfFreq, 0.45f }, { EqLpfFreq, -0.30f }, { FetAmount, 0.30f }, { SatDrive, 0.30f },
                       { BodyPresence, 0.50f } }}, 5 },
    { "Hard Tune",  {{ { PitchSpeed, -1.f }, { PitchHumanize, -1.f }, { PitchTransition, -1.f }, { PitchStrength, 1.f },
                       { BodyPresence, 0.20f }, { BodyAir, 0.20f } }}, 6 },
};

inline float wrap360(float a) noexcept {
    a = std::fmod(a, 360.f);
    return a < 0.f ? a + 360.f : a;
}
} // namespace

const MorphDestination& destination(int index) noexcept {
    return kDest[((index % kDestinations) + kDestinations) % kDestinations];
}

void MorphEngine::storeSlot(int slot, float angleDeg, float depth01) noexcept {
    if (slot < 0 || slot >= kSlots) return;
    slotAngle_[slot].store(wrap360(angleDeg), std::memory_order_relaxed);
    slotDepth_[slot].store(depth01 < 0.f ? 0.f : (depth01 > 1.f ? 1.f : depth01), std::memory_order_relaxed);
    slotSet_[slot].store(true, std::memory_order_release);
}

bool MorphEngine::loadSlot(int slot, float& angleDeg, float& depth01) const noexcept {
    if (slot < 0 || slot >= kSlots || !slotSet_[slot].load(std::memory_order_acquire)) return false;
    angleDeg = slotAngle_[slot].load(std::memory_order_relaxed);
    depth01 = slotDepth_[slot].load(std::memory_order_relaxed);
    return true;
}

float MorphEngine::apply(ParamCache& c, int n) noexcept {
    const bool enabled = c.on(MorphEnable);
    float tAngle = c[MorphAngle], tDepth = c.pct(MorphDepth);
    const int slot = c.idx(MorphSlot) - 1;   // 0 = Live
    float sa, sd;
    if (slot >= 0 && loadSlot(slot, sa, sd)) { tAngle = sa; tDepth = sd; }
    if (!enabled) tDepth = 0.f;   // switching off glides back to the user's own sound
    if (!initialised_) { angle_ = wrap360(tAngle); depth_ = tDepth; initialised_ = true; }

    // glide: at least 20 ms even at Glide 0, so a jump across the wheel never clicks
    const float glideMs = std::fmax(20.f, c[MorphGlide]);
    const float a = 1.f - std::exp(-float(n) / float(sr_ * double(glideMs) * 0.001));
    float diff = wrap360(tAngle - angle_);
    if (diff > 180.f) diff -= 360.f;            // shortest way round
    angle_ = wrap360(angle_ + a * diff);
    depth_ += a * (tDepth - depth_);
    outAngle_.store(angle_, std::memory_order_relaxed);
    outDepth_.store(depth_, std::memory_order_relaxed);

    const float d = depth_ * c.pct(MorphIntensity);
    if (d < 1e-5f) return 0.f;
    const float seg = angle_ / 30.f;
    const int i = int(std::floor(seg)) % kDestinations;
    const int j = (i + 1) % kDestinations;
    const float f = seg - std::floor(seg);
    const float w[2] = { (1.f - f) * d, f * d };
    const int idx[2] = { i, j };

    // accumulate offsets per parameter, then apply once in normalised space
    ParamId touched[16];
    float sum[16];
    int count = 0;
    for (int k = 0; k < 2; ++k) {
        const MorphDestination& dest = kDest[idx[k]];
        for (int o = 0; o < dest.count; ++o) {
            const MorphOffset& off = dest.offsets[size_t(o)];
            int slotIdx = -1;
            for (int s = 0; s < count; ++s) if (touched[s] == off.param) { slotIdx = s; break; }
            if (slotIdx < 0 && count < 16) { slotIdx = count++; touched[slotIdx] = off.param; sum[slotIdx] = 0.f; }
            if (slotIdx >= 0) sum[slotIdx] += off.amount * w[k];
        }
    }
    for (int s = 0; s < count; ++s) {
        const ParamDef& def = kParams[touched[s]];
        float nrm = toNormalised(def, c.v[touched[s]]) + sum[s];
        nrm = nrm < 0.f ? 0.f : (nrm > 1.f ? 1.f : nrm);
        c.v[touched[s]] = fromNormalised(def, nrm);
    }
    float hard = (i == kHardTune ? w[0] : 0.f) + (j == kHardTune ? w[1] : 0.f);
    return hard > 1.f ? 1.f : hard;
}

} // namespace lyricore::morph
