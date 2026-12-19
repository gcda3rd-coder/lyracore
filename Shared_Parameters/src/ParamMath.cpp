// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - parameter value conversion and display text.
#include "lyricore/params/ParamDefs.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace lyricore::params {

const char* groupName(Group g) noexcept {
    switch (g) {
        case Group::Global:      return "Global";
        case Group::Cleanup:     return "Noise Reduction";
        case Group::DeReverb:    return "De-Reverb";
        case Group::Pitch:       return "Pitch Correction";
        case Group::Formant:     return "Formant";
        case Group::EQ:          return "EQ";
        case Group::DynEQ:       return "Dynamic EQ";
        case Group::DeEsser:     return "De-Esser";
        case Group::DeHarsh:     return "De-Harsher";
        case Group::FET:         return "FET Compressor";
        case Group::Opto:        return "Optical Compressor";
        case Group::Compression: return "Compression Routing";
        case Group::Saturation:  return "Saturation";
        case Group::Body:        return "Vocal Body Shaper";
        case Group::Rider:       return "Vocal Rider";
        case Group::Parallel:    return "Parallel Processing";
        case Group::Delay:       return "Delay";
        case Group::Reverb:      return "Reverb";
        case Group::Ducking:     return "Smart FX Ducking";
        case Group::Stereo:      return "Stereo";
        case Group::Output:      return "Output";
        case Group::Morph:       return "Sound Morph Wheel";
        case Group::Count:       break;
    }
    return "?";
}

namespace {

inline float clamp01(float x) noexcept { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }

// Skew: proportion p = (v-min)/(max-min), normalised n = p^k.
// k is chosen so that skewCentre (proportion c) lands at n = 0.5: c^k = 0.5.
inline float skewExponent(const ParamDef& d) noexcept {
    const float c = (d.skewCentre - d.minValue) / (d.maxValue - d.minValue);
    if (c <= 0.f || c >= 1.f) return 1.f;
    return std::log(0.5f) / std::log(c);
}

} // namespace

float clampPlain(const ParamDef& d, float v) noexcept {
    if (!std::isfinite(v)) v = d.defaultValue;
    if (v < d.minValue) v = d.minValue;
    if (v > d.maxValue) v = d.maxValue;
    if (d.isDiscrete()) v = std::round(v);
    return v;
}

float toNormalised(const ParamDef& d, float v) noexcept {
    v = clampPlain(d, v);
    const float range = d.maxValue - d.minValue;
    if (range <= 0.f) return 0.f;
    switch (d.scale) {
        case Scale::Log:
            return clamp01(std::log(v / d.minValue) / std::log(d.maxValue / d.minValue));
        case Scale::Skew: {
            const float p = (v - d.minValue) / range;
            return clamp01(std::pow(p, skewExponent(d)));
        }
        case Scale::Linear:
        case Scale::Integer:
        case Scale::Bool:
        case Scale::Choice:
            return clamp01((v - d.minValue) / range);
    }
    return 0.f;
}

float fromNormalised(const ParamDef& d, float n) noexcept {
    n = std::isfinite(n) ? clamp01(n) : toNormalised(d, d.defaultValue);
    const float range = d.maxValue - d.minValue;
    float v = d.minValue;
    switch (d.scale) {
        case Scale::Log:
            v = d.minValue * std::pow(d.maxValue / d.minValue, n);
            break;
        case Scale::Skew: {
            const float k = skewExponent(d);
            v = d.minValue + range * std::pow(n, 1.f / k);
            break;
        }
        case Scale::Bool:
            v = n >= 0.5f ? 1.f : 0.f;
            break;
        case Scale::Linear:
        case Scale::Integer:
        case Scale::Choice:
            v = d.minValue + range * n;
            break;
    }
    return clampPlain(d, v);
}

void formatValue(const ParamDef& d, float v, char* buf, std::size_t size) noexcept {
    if (!buf || size == 0) return;
    v = clampPlain(d, v);
    if (d.scale == Scale::Bool) { std::snprintf(buf, size, "%s", v >= 0.5f ? "On" : "Off"); return; }
    if (d.scale == Scale::Choice) {
        const int i = static_cast<int>(v);
        std::snprintf(buf, size, "%s", (i >= 0 && i < d.numChoices) ? d.choices[i] : "?");
        return;
    }
    switch (d.unit) {
        case Unit::Decibel:
            if (std::fabs(v) < 0.05f) v = 0.f;   // no "-0.0"
            std::snprintf(buf, size, std::fabs(v) >= 10.f ? "%+.0fdB" : "%+.1fdB", double(v));
            break;
        case Unit::Hertz:
            if (v < 1000.f)       std::snprintf(buf, size, "%.0fHz", double(v));
            else if (v < 10000.f) std::snprintf(buf, size, "%.2fkHz", double(v / 1000.f));
            else                  std::snprintf(buf, size, "%.1fkHz", double(v / 1000.f));
            break;
        case Unit::Milliseconds:
            if (v < 1.f)          std::snprintf(buf, size, "%.0fus", double(v * 1000.f));
            else if (v < 10.f)    std::snprintf(buf, size, "%.1fms", double(v));
            else if (v < 1000.f)  std::snprintf(buf, size, "%.0fms", double(v));
            else                  std::snprintf(buf, size, "%.2fs", double(v / 1000.f));
            break;
        case Unit::Seconds:
            std::snprintf(buf, size, v < 10.f ? "%.2fs" : "%.1fs", double(v));
            break;
        case Unit::Percent:
            std::snprintf(buf, size, "%.0f%%", double(v));
            break;
        case Unit::Semitones:
            if (std::fabs(v) < 0.05f) v = 0.f;
            std::snprintf(buf, size, d.scale == Scale::Integer ? "%+.0fst" : "%+.1fst", double(v));
            break;
        case Unit::Cents:
            if (std::fabs(v) < 0.5f) v = 0.f;
            std::snprintf(buf, size, "%+.0fct", double(v));
            break;
        case Unit::Degrees:
            std::snprintf(buf, size, "%.0fdeg", double(v));
            break;
        case Unit::Ratio:
            std::snprintf(buf, size, "%.1f:1", double(v));
            break;
        case Unit::None:
            std::snprintf(buf, size, v < 10.f ? "%.2f" : "%.1f", double(v));
            break;
    }
}

bool parseValue(const ParamDef& d, const char* text, float& out) noexcept {
    if (!text) return false;
    while (std::isspace(static_cast<unsigned char>(*text))) ++text;
    if (!*text) return false;

    if (d.scale == Scale::Choice) {
        for (int i = 0; i < d.numChoices; ++i) {
            const char* a = d.choices[i];
            const char* b = text;
            while (*a && *b && std::tolower(static_cast<unsigned char>(*a)) == std::tolower(static_cast<unsigned char>(*b))) { ++a; ++b; }
            if (!*a && (!*b || std::isspace(static_cast<unsigned char>(*b)))) { out = float(i); return true; }
        }
        char* end = nullptr;
        const long idx = std::strtol(text, &end, 10);
        if (end != text && idx >= 1 && idx <= d.numChoices) { out = float(idx - 1); return true; }
        return false;
    }
    if (d.scale == Scale::Bool) {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(text[0])));
        if (c == '1' || c == 'y' || c == 't' || (c == 'o' && std::tolower(static_cast<unsigned char>(text[1])) == 'n')) { out = 1.f; return true; }
        if (c == '0' || c == 'n' || c == 'f' || c == 'o') { out = 0.f; return true; }
        return false;
    }

    char* end = nullptr;
    float v = std::strtof(text, &end);
    if (end == text || !std::isfinite(v)) return false;
    while (std::isspace(static_cast<unsigned char>(*end))) ++end;
    const char s0 = static_cast<char>(std::tolower(static_cast<unsigned char>(end[0])));
    const char s1 = s0 ? static_cast<char>(std::tolower(static_cast<unsigned char>(end[1]))) : 0;

    if (d.unit == Unit::Hertz && s0 == 'k') v *= 1000.f;
    if (d.unit == Unit::Milliseconds) {
        if (s0 == 's') v *= 1000.f;
        else if (s0 == 'u' && s1 == 's') v /= 1000.f;
    }
    if (d.unit == Unit::Seconds && s0 == 'm' && s1 == 's') v /= 1000.f;
    out = clampPlain(d, v);
    return true;
}

} // namespace lyricore::params
