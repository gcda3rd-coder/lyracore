// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - shared parameter types.
// Used by both the desktop (JUCE) edition and the Akai MPC edition.
// C++17, no dependencies, no allocation.
#pragma once

#include <cstdint>

namespace lyricore::params {

enum class Group : uint8_t {
    Global, Cleanup, DeReverb, Pitch, Formant, EQ, DynEQ, DeEsser, DeHarsh,
    FET, Opto, Compression, Saturation, Body, Rider, Parallel, Delay, Reverb,
    Ducking, Stereo, Output, Morph,
    Count
};

// How a plain value maps to the 0..1 range that hosts use.
enum class Scale : uint8_t {
    Linear,   // straight line min..max
    Log,      // logarithmic; min must be > 0 (frequencies, times)
    Skew,     // power curve; skewCentre maps to 0.5 (ranges that start at 0)
    Integer,  // linear, rounded to whole numbers (semitones)
    Bool,     // 0 or 1
    Choice    // index 0..numChoices-1
};

// Display unit: decides how value text is formatted (max 8 chars for the MPC screen).
enum class Unit : uint8_t {
    None, Decibel, Hertz, Milliseconds, Seconds, Percent, Semitones, Cents,
    Degrees, Ratio
};

enum Flag : uint32_t {
    kAutomatable = 1u << 0,  // host may automate
    kDesktopOnly = 1u << 1,  // has no effect on the MPC edition (documented limitation)
    kMixOnly     = 1u << 2,  // module paused in Tracking mode; value is kept
    kMorphable   = 1u << 3,  // the Sound Morph Wheel may move this parameter
    kBipolar     = 1u << 4,  // UI hint: draw from the centre
};

struct ParamDef {
    const char* id;        // stable id string; NEVER rename once released (saved in projects)
    const char* name;      // short display name, <= 12 chars (MPC screen limit)
    Group group;
    Scale scale;
    float minValue;
    float maxValue;
    float defaultValue;
    float skewCentre;      // only for Scale::Skew
    Unit unit;
    const char* const* choices;  // only for Scale::Choice
    uint8_t numChoices;
    float smoothingMs;     // 0 = no smoothing (stepped params are crossfaded in DSP)
    uint32_t flags;
    const char* help;      // one-line description for docs and tooltips

    constexpr bool has(Flag f) const noexcept { return (flags & f) != 0; }
    constexpr bool isDiscrete() const noexcept {
        return scale == Scale::Bool || scale == Scale::Choice || scale == Scale::Integer;
    }
};

const char* groupName(Group g) noexcept;

} // namespace lyricore::params
