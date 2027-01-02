// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Lyricore Vocal Suite - choice lists for Choice parameters.
// Labels are kept short for the MPC screen (aim <= 8 chars, never > 12).
// Order is part of the saved-state format: append new entries, never reorder.
#pragma once

namespace lyricore::params::choices {

inline constexpr const char* kMeterView[]   = { "In/Out", "Gain Red", "Spectrum" };
inline constexpr const char* kMode[]        = { "Tracking", "Mix" };
inline constexpr const char* kOversample[]  = { "Auto", "Off", "2x", "4x" };
inline constexpr const char* kChainOrder[]  = { "Standard", "Comp>EQ", "Tone First", "DeEss Last", "Custom" };

inline constexpr const char* kHum[]         = { "Off", "50 Hz", "60 Hz" };

inline constexpr const char* kKey[]         = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
inline constexpr const char* kScale[]       = { "Chromatic", "Major", "Minor", "Harm Min", "Mel Min",
                                                "Maj Pent", "Min Pent", "Blues", "Dorian", "Mixolyd",
                                                "Phrygian" };
inline constexpr const char* kPitchMode[]   = { "Natural", "Robotic" };
inline constexpr const char* kTuneSound[]   = { "Modern", "Natural", "Classic", "Best" };
inline constexpr const char* kVoiceRange[]  = { "Custom", "Low", "Mid", "High" };
inline constexpr const char* kCharacter[]   = { "Natural", "Modern Rap", "Melodic Rap", "Hard Tune", "R&B",
                                                "Pop", "Robotic", "Vintage", "Deep Vocal", "Bright Vocal",
                                                "Subtle", "Smooth", "Hard Snap", "Classic 1998" };

inline constexpr const char* kSlope[]       = { "12 dB", "24 dB", "36 dB", "48 dB" };
inline constexpr const char* kBandType[]    = { "Bell", "Lo Shelf", "Hi Shelf", "Notch" };

inline constexpr const char* kListen[]      = { "Off", "Low", "High" };
inline constexpr const char* kFetRatio[]    = { "4:1", "8:1", "12:1", "20:1", "All" };
inline constexpr const char* kOptoMode[]    = { "Compress", "Limit" };
inline constexpr const char* kCompRouting[] = { "Serial", "Parallel" };

inline constexpr const char* kSatType[]     = { "Tube", "Tape", "Console", "Analog", "Exciter", "SoftClip" };

inline constexpr const char* kRiderMode[]   = { "Auto", "Hold", "Manual" };
inline constexpr const char* kParTone[]     = { "Dark", "Neutral", "Bright", "Air" };

inline constexpr const char* kDelayMode[]   = { "Slap", "Stereo", "PingPong" };
inline constexpr const char* kDivision[]    = { "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D",
                                                "1/4T", "1/4", "1/4D", "1/2", "1/1" };
inline constexpr const char* kReverbType[]  = { "Room", "Plate", "Hall", "Chamber", "Ambient", "Vintage", "Shimmer" };
inline constexpr const char* kDuckOverride[]= { "Auto", "Force Duck", "Force Open" };

inline constexpr const char* kMorphSlot[]   = { "Live", "Slot 1", "Slot 2", "Slot 3", "Slot 4",
                                                "Slot 5", "Slot 6", "Slot 7", "Slot 8" };

} // namespace lyricore::params::choices
