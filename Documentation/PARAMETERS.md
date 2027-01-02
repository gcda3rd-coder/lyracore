# Lyricore Vocal Suite - Parameter Reference

Generated from `Shared_Parameters/include/lyricore/params/Params.def` by `param_export md`. Do not edit by hand.

188 parameters. Flags: **A** automatable, **M** Sound Morph Wheel can move it, **X** paused in Tracking mode (value kept), **D** desktop edition only.

## Global

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 0 | `meter.view` | Meter View | In/Out, Gain Red, Spectrum | In/Out | - | Which meters the main screen shows (display only; safe for the MPC parameter-0 nudge) |
| 1 | `global.mode` | Mode | Tracking, Mix | Mix | A | Tracking = lowest latency and CPU; Mix = full quality. Switching keeps every setting |
| 2 | `global.inputGain` | Input Gain | -24dB to +24dB | +0.0dB | A | Gain before all processing |
| 3 | `global.autoInput` | Auto Input | Off / On | Off | A | Measures the vocal while it plays and sets the input level to about -18 dBFS RMS |
| 4 | `global.outputGain` | Output Gain | -24dB to +24dB | +0.0dB | A | Gain after all processing, before the limiter |
| 5 | `global.amount` | Vocal Amt | 0% to 100% | 100% | A | Overall processing depth: scales every module between neutral and its setting |
| 6 | `global.mix` | Dry/Wet | 0% to 100% | 100% | A | Latency-aligned blend of the unprocessed and processed vocal |
| 7 | `global.bypass` | Bypass | Off / On | Off | A | Bypass everything (crossfaded, latency-aligned) |
| 8 | `global.gainMatch` | Gain Match | Off / On | On | A | Level-match bypass so A/B comparisons are not fooled by loudness |
| 9 | `global.oversample` | Oversample | Auto, Off, 2x, 4x | Auto | A | Oversampling for nonlinear stages. Auto = off in Tracking, 2x in Mix |
| 10 | `global.chainOrder` | Chain Order | Standard, Comp>EQ, Tone First, DeEss Last, Custom | Standard | A | Module order. Custom = free order saved with the state (desktop editor) |

## Noise Reduction

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 11 | `nr.enable` | Cleanup | Off / On | Off | A | Noise reduction, hum removal and gate |
| 12 | `nr.amount` | Noise Red | 0% to 100% | 40% | A | Broadband noise reduction depth |
| 13 | `nr.sensitivity` | NR Sense | 0% to 100% | 50% | A | How much of the signal is treated as noise |
| 14 | `nr.hum` | Hum Freq | Off, 50 Hz, 60 Hz | Off | A | Mains hum fundamental to remove (with harmonics) |
| 15 | `nr.humAmount` | Hum Remove | 0% to 100% | 60% | A | Depth of the hum notches |
| 16 | `nr.room` | Room Noise | 0% to 100% | 0% | AX | Reduction of steady room tone and air-conditioner noise |
| 17 | `nr.artifact` | NR Smooth | 0% to 100% | 50% | A | Artifact control: higher = smoother, fewer watery artifacts |
| 18 | `nr.gateThresh` | Gate Thresh | -80dB to -20dB | -60dB | A | Downward expander threshold |
| 19 | `nr.gateRange` | Gate Range | +0.0dB to +40dB | +12dB | A | Maximum gate attenuation (0 = gate off) |

## De-Reverb

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 20 | `drv.enable` | De-Reverb | Off / On | Off | AX | Reduce room reflections |
| 21 | `drv.amount` | DeVerb Amt | 0% to 100% | 30% | AX | Reverb tail reduction depth |
| 22 | `drv.release` | DeVerb Tail | 20ms to 500ms (log) | 120ms | AX | Expected room decay: longer treats more of the tail as room |
| 23 | `drv.sensitivity` | DeVerb Sens | 0% to 100% | 50% | AX | How readily decaying energy is classed as reverb |

## Pitch Correction

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 24 | `pitch.enable` | Pitch Corr | Off / On | Off | A | Pitch correction on/off |
| 25 | `pitch.key` | Key | C, C#, D, D#, E, F, F#, G, G#, A, A#, B | C | A | Root note of the key that notes are corrected to |
| 26 | `pitch.scale` | Scale | Chromatic, Major, Minor, Harm Min, Mel Min, Maj Pent, Min Pent, Blues, Dorian, Mixolyd, Phrygian | Chromatic | A | Scale (Chromatic = every semitone) |
| 27 | `pitch.speed` | Retune Spd | 0us to 400ms | 40ms | AM | Retune time: 0 = instant hard tune, higher = more natural |
| 28 | `pitch.humanize` | Humanize | 0% to 100% | 30% | AM | Lets sustained notes keep natural drift and vibrato |
| 29 | `pitch.transition` | Transition | 0us to 500ms | 60ms | AM | Glide time between target notes |
| 30 | `pitch.strength` | Strength | 0% to 100% | 100% | AM | How far toward the target pitch the voice is pulled |
| 31 | `pitch.formantKeep` | Formant Keep | Off / On | On | A | Preserve formants when correcting (avoids chipmunk/muffled tone) |
| 32 | `pitch.rangeLow` | Range Low | 50Hz to 500Hz (log) | 70Hz | A | Lowest pitch the detector tracks |
| 33 | `pitch.rangeHigh` | Range High | 200Hz to 1.60kHz (log) | 1.00kHz | A | Highest pitch the detector tracks |
| 34 | `pitch.mode` | Tune Mode | Natural, Robotic | Natural | A | Natural or robotic (stepped, vibrato-flattening) correction |
| 35 | `pitch.character` | Character | Natural, Modern Rap, Melodic Rap, Hard Tune, R&B, Pop, Robotic, Vintage, Deep Vocal, Bright Vocal, Subtle, Smooth, Hard Snap, Classic 1998 | Natural | A | Vocal-character setting: sets speed, humanize, transition and formant together |
| 36 | `pitch.midi` | MIDI Guide | Off / On | Off | AD | Correct to notes from MIDI input (desktop only: MPC effects receive no MIDI) |
| 37 | `pitch.transpose` | Transpose | -12st to +12st | +0st | A | Shift the corrected pitch by semitones |
| 38 | `pitch.detune` | Fine Tune | -50ct to +50ct | +0ct | A | Offset the tuning reference in cents |

## Formant

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 39 | `fmt.enable` | Formant | Off / On | Off | A | Formant shifting on/off |
| 40 | `fmt.shift` | Fmt Shift | -12.0st to +12.0st | +0.0st | AM | Move formants down (deeper, bigger) or up (smaller, brighter) without changing pitch |

## EQ

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 41 | `eq.enable` | EQ | Off / On | On | A | Subtractive EQ section on/off (filters and four bands) |
| 42 | `eq.hpfFreq` | Low Cut | 20Hz to 500Hz (log) | 80Hz | AM | High-pass filter frequency |
| 43 | `eq.hpfSlope` | LowCut Slope | 12 dB, 24 dB, 36 dB, 48 dB | 24 dB | A | High-pass slope |
| 44 | `eq.lpfFreq` | High Cut | 3.00kHz to 20.0kHz (log) | 20.0kHz | AM | Low-pass filter frequency (20 kHz = off) |
| 45 | `eq.lpfSlope` | HiCut Slope | 12 dB, 24 dB, 36 dB, 48 dB | 12 dB | A | Low-pass slope |
| 46 | `eq.b1Type` | B1 Type | Bell, Lo Shelf, Hi Shelf, Notch | Lo Shelf | A | Band 1 shape |
| 47 | `eq.b1Freq` | B1 Freq | 20Hz to 20.0kHz (log) | 120Hz | AM | Band 1 frequency |
| 48 | `eq.b1Gain` | B1 Gain | -18dB to +18dB | +0.0dB | AM | Band 1 gain |
| 49 | `eq.b1Q` | B1 Q | 0.10 to 18.0 (log) | 0.70 | A | Band 1 bandwidth |
| 50 | `eq.b2Type` | B2 Type | Bell, Lo Shelf, Hi Shelf, Notch | Bell | A | Band 2 shape |
| 51 | `eq.b2Freq` | B2 Freq | 20Hz to 20.0kHz (log) | 350Hz | AM | Band 2 frequency |
| 52 | `eq.b2Gain` | B2 Gain | -18dB to +18dB | +0.0dB | AM | Band 2 gain |
| 53 | `eq.b2Q` | B2 Q | 0.10 to 18.0 (log) | 1.00 | A | Band 2 bandwidth |
| 54 | `eq.b3Type` | B3 Type | Bell, Lo Shelf, Hi Shelf, Notch | Bell | A | Band 3 shape |
| 55 | `eq.b3Freq` | B3 Freq | 20Hz to 20.0kHz (log) | 2.50kHz | AM | Band 3 frequency |
| 56 | `eq.b3Gain` | B3 Gain | -18dB to +18dB | +0.0dB | AM | Band 3 gain |
| 57 | `eq.b3Q` | B3 Q | 0.10 to 18.0 (log) | 1.00 | A | Band 3 bandwidth |
| 58 | `eq.b4Type` | B4 Type | Bell, Lo Shelf, Hi Shelf, Notch | Hi Shelf | A | Band 4 shape |
| 59 | `eq.b4Freq` | B4 Freq | 20Hz to 20.0kHz (log) | 10.0kHz | AM | Band 4 frequency |
| 60 | `eq.b4Gain` | B4 Gain | -18dB to +18dB | +0.0dB | AM | Band 4 gain |
| 61 | `eq.b4Q` | B4 Q | 0.10 to 18.0 (log) | 0.70 | A | Band 4 bandwidth |

## Dynamic EQ

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 62 | `deq.enable` | Dynamic EQ | Off / On | Off | A | Dynamic EQ on/off |
| 63 | `deq.b1Freq` | DEQ1 Freq | 40Hz to 16.0kHz (log) | 300Hz | A | Dynamic band 1 frequency (default: low-mid mud) |
| 64 | `deq.b1Q` | DEQ1 Q | 0.30 to 12.0 (log) | 1.20 | A | Dynamic band 1 bandwidth |
| 65 | `deq.b1Thresh` | DEQ1 Thresh | -60dB to +0.0dB | -30dB | A | Band level where band 1 starts acting |
| 66 | `deq.b1Range` | DEQ1 Range | -18dB to +12dB | -6.0dB | AM | Maximum cut (negative) or boost (positive) for band 1 |
| 67 | `deq.b2Freq` | DEQ2 Freq | 40Hz to 16.0kHz (log) | 3.20kHz | A | Dynamic band 2 frequency (default: upper-mid bite) |
| 68 | `deq.b2Q` | DEQ2 Q | 0.30 to 12.0 (log) | 2.00 | A | Dynamic band 2 bandwidth |
| 69 | `deq.b2Thresh` | DEQ2 Thresh | -60dB to +0.0dB | -30dB | A | Band level where band 2 starts acting |
| 70 | `deq.b2Range` | DEQ2 Range | -18dB to +12dB | -4.0dB | AM | Maximum cut (negative) or boost (positive) for band 2 |
| 71 | `deq.attack` | DEQ Attack | 500us to 100ms (log) | 5.0ms | A | Dynamic EQ attack |
| 72 | `deq.release` | DEQ Release | 10ms to 1.00s (log) | 120ms | A | Dynamic EQ release |

## De-Esser

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 73 | `dss.enable` | De-Esser | Off / On | On | A | De-esser on/off |
| 74 | `dss.lowFreq` | Lo Ess Freq | 2.00kHz to 7.00kHz (log) | 4.50kHz | A | Centre of the lower sibilance band (sh, ch) |
| 75 | `dss.lowThresh` | Lo Ess Thr | -60dB to +0.0dB | -28dB | A | Lower band threshold |
| 76 | `dss.lowRange` | Lo Ess Red | +0.0dB to +24dB | +6.0dB | AM | Lower band maximum reduction |
| 77 | `dss.highFreq` | Hi Ess Freq | 5.00kHz to 14.0kHz (log) | 8.00kHz | A | Centre of the upper sibilance band (s, t) |
| 78 | `dss.highThresh` | Hi Ess Thr | -60dB to +0.0dB | -30dB | A | Upper band threshold |
| 79 | `dss.highRange` | Hi Ess Red | +0.0dB to +24dB | +8.0dB | AM | Upper band maximum reduction |
| 80 | `dss.attack` | Ess Attack | 100us to 20ms (log) | 1.0ms | A | De-esser attack |
| 81 | `dss.release` | Ess Release | 10ms to 300ms (log) | 60ms | A | De-esser release |
| 82 | `dss.listen` | Ess Listen | Off, Low, High | Off | A | Solo the band a detector listens to, to find the sibilance frequency by ear |

## De-Harsher

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 83 | `dh.enable` | De-Harsh | Off / On | Off | A | Adaptive upper-mid harshness reduction |
| 84 | `dh.amount` | Harsh Amt | 0% to 100% | 30% | AM | Reduction depth |
| 85 | `dh.focus` | Harsh Focus | 1.50kHz to 8.00kHz (log) | 3.20kHz | A | Centre of the region watched for harshness |
| 86 | `dh.sensitivity` | Harsh Sens | 0% to 100% | 50% | A | How far a resonance must stand out before it is reduced |
| 87 | `dh.speed` | Harsh Speed | 0% to 100% | 50% | A | Reaction speed (higher = faster, more surgical) |

## FET Compressor

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 88 | `fet.enable` | FET Comp | Off / On | On | A | FET-style compressor on/off |
| 89 | `fet.amount` | FET Amount | 0% to 100% | 35% | AM | Compression amount (drive into the fixed threshold, auto-compensated) |
| 90 | `fet.input` | FET Input | -12dB to +24dB | +0.0dB | A | Input gain: more colour and grab |
| 91 | `fet.output` | FET Output | -24dB to +24dB | +0.0dB | A | Output gain |
| 92 | `fet.ratio` | FET Ratio | 4:1, 8:1, 12:1, 20:1, All | 4:1 | A | Ratio. All = all-buttons-in style aggressive mode |
| 93 | `fet.attack` | FET Attack | 20us to 800us (log) | 200us | A | Attack (20 us to 800 us) |
| 94 | `fet.release` | FET Release | 50ms to 1.10s (log) | 250ms | A | Release time: how fast the FET recovers after a peak |
| 95 | `fet.mix` | FET Mix | 0% to 100% | 100% | AM | Parallel blend of the FET stage |

## Optical Compressor

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 96 | `opto.enable` | Opto Comp | Off / On | On | A | Optical-style leveller on/off |
| 97 | `opto.amount` | Opto Amount | 0% to 100% | 35% | AM | Peak reduction |
| 98 | `opto.gain` | Opto Gain | -12dB to +24dB | +0.0dB | A | Makeup gain |
| 99 | `opto.mode` | Opto Mode | Compress, Limit | Compress | A | Compress or limit |
| 100 | `opto.mix` | Opto Mix | 0% to 100% | 100% | AM | Parallel blend of the opto stage |

## Compression Routing

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 101 | `comp.routing` | Comp Route | Serial, Parallel | Serial | A | Serial = FET then Opto; Parallel = side by side, summed |

## Saturation

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 102 | `sat.enable` | Saturation | Off / On | On | A | Saturation on/off |
| 103 | `sat.type` | Sat Type | Tube, Tape, Console, Analog, Exciter, SoftClip | Tube | A | Saturation character |
| 104 | `sat.drive` | Drive | +0.0dB to +24dB | +3.0dB | AM | Drive into the saturator |
| 105 | `sat.tone` | Sat Tone | -100% to 100% | 0% | AM | Darker or brighter saturation |
| 106 | `sat.harmonics` | Harmonics | 0% to 100% | 20% | AM | Upper harmonic enhancement |
| 107 | `sat.mix` | Sat Mix | 0% to 100% | 100% | AM | Saturation blend |
| 108 | `sat.autoGain` | Sat AutoGn | Off / On | On | A | Output compensation for drive |

## Vocal Body Shaper

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 109 | `body.enable` | Body Shaper | Off / On | On | A | Vocal tone and body shaping on/off |
| 110 | `body.thickness` | Thickness | 0% to 100% | 0% | AM | Low-mid weight |
| 111 | `body.chest` | Chest | 0% to 100% | 0% | AM | Chest resonance |
| 112 | `body.warmth` | Warmth | 0% to 100% | 0% | AM | Gentle low-mid lift with softened highs |
| 113 | `body.presence` | Presence | 0% to 100% | 0% | AM | Forward upper-mid focus |
| 114 | `body.air` | Air | 0% to 100% | 0% | AM | High shelf air |
| 115 | `body.clarity` | Clarity | 0% to 100% | 0% | AM | Cuts boxiness and lifts articulation |
| 116 | `body.brightness` | Brightness | 0% to 100% | 0% | AM | Broad top-end tilt |
| 117 | `body.density` | Density | 0% to 100% | 0% | AM | Upward compression for a denser, fuller sound |

## Vocal Rider

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 118 | `rider.enable` | Vocal Rider | Off / On | Off | A | Automatic level riding |
| 119 | `rider.mode` | Rider Mode | Auto, Hold, Manual | Auto | A | Auto rides; Hold freezes the current gain; Manual uses Rider Gain |
| 120 | `rider.target` | Rider Tgt | -30dB to -6.0dB | -18dB | A | Target vocal level |
| 121 | `rider.sensitivity` | Rider Sense | 0% to 100% | 50% | A | Ignores signal below this activity level (breaths, bleed) |
| 122 | `rider.speed` | Rider Speed | 0% to 100% | 50% | A | Riding speed |
| 123 | `rider.range` | Rider Range | +0.0dB to +12dB | +6.0dB | A | Maximum boost or cut |
| 124 | `rider.manual` | Rider Gain | -12dB to +12dB | +0.0dB | A | Manual override gain (Manual mode) |

## Parallel Processing

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 125 | `par.enable` | Parallel | Off / On | Off | A | Parallel crush bus on/off |
| 126 | `par.blend` | Par Blend | 0% to 100% | 25% | AM | Level of the parallel bus |
| 127 | `par.crush` | Par Crush | 0% to 100% | 60% | AM | Compression depth on the parallel bus |
| 128 | `par.tone` | Par Tone | Dark, Neutral, Bright, Air | Neutral | A | Tone of the parallel bus |
| 129 | `par.drive` | Par Drive | +0.0dB to +24dB | +6.0dB | AM | Saturation on the parallel bus |

## Delay

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 130 | `dly.enable` | Delay | Off / On | Off | A | Delay on/off |
| 131 | `dly.mode` | Delay Mode | Slap, Stereo, PingPong | Stereo | A | Slap, stereo or ping-pong |
| 132 | `dly.sync` | Delay Sync | Off / On | On | A | Sync to host tempo |
| 133 | `dly.time` | Delay Time | 1.0ms to 2.00s (log) | 120ms | A | Delay time when not synced |
| 134 | `dly.division` | Delay Div | 1/32, 1/16T, 1/16, 1/16D, 1/8T, 1/8, 1/8D, 1/4T, 1/4, 1/4D, 1/2, 1/1 | 1/4 | A | Note value when synced |
| 135 | `dly.feedback` | Feedback | 0% to 95% | 25% | AM | Amount of each repeat fed back into the delay |
| 136 | `dly.hpf` | Delay LoCut | 20Hz to 2.00kHz (log) | 300Hz | A | High-pass in the delay path |
| 137 | `dly.lpf` | Delay HiCut | 1.00kHz to 20.0kHz (log) | 6.00kHz | AM | Low-pass in the delay path |
| 138 | `dly.mix` | Delay Mix | 0% to 100% | 15% | AM | Delay level |
| 139 | `dly.duck` | Delay Duck | 0% to 100% | 40% | AM | How far the delay is lowered while the vocal is active |
| 140 | `dly.width` | Delay Width | 0% to 100% | 100% | AM | Stereo width of the repeats |
| 141 | `dly.wow` | Delay Wow | 0% to 100% | 0% | AM | Tape-style time modulation |

## Reverb

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 142 | `rev.enable` | Reverb | Off / On | Off | A | Reverb on/off |
| 143 | `rev.type` | Reverb Type | Room, Plate, Hall, Chamber, Ambient, Vintage, Shimmer | Plate | A | Reverb algorithm |
| 144 | `rev.decay` | Decay | 0.20s to 12.0s (log) | 1.60s | AM | Reverb decay time (RT60) |
| 145 | `rev.predelay` | Pre-Delay | 0us to 250ms | 30ms | AM | Gap before the reverb starts, keeps the vocal upfront |
| 146 | `rev.damping` | Damping | 0% to 100% | 50% | AM | High-frequency damping in the tail |
| 147 | `rev.lowCut` | Rev LoCut | 20Hz to 1.00kHz (log) | 200Hz | A | High-pass on the reverb |
| 148 | `rev.highCut` | Rev HiCut | 1.00kHz to 20.0kHz (log) | 9.00kHz | AM | Low-pass on the reverb |
| 149 | `rev.mix` | Reverb Mix | 0% to 100% | 12% | AM | Reverb level |
| 150 | `rev.duck` | Reverb Duck | 0% to 100% | 40% | AM | How far the reverb is lowered while the vocal is active |
| 151 | `rev.width` | Rev Width | 0% to 100% | 100% | AM | Stereo width of the reverb |
| 152 | `rev.shimmer` | Shimmer | 0% to 100% | 0% | AMX | Octave-up feedback in the tail (any reverb type; Shimmer type starts high) |

## Smart FX Ducking

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 153 | `duck.enable` | Smart Duck | Off / On | On | A | Lower delay and reverb while the vocal is active |
| 154 | `duck.amount` | Duck Amount | 0% to 100% | 100% | AM | Master scale for the delay and reverb duck depths |
| 155 | `duck.threshold` | Duck Thresh | -60dB to +0.0dB | -30dB | A | Vocal level that counts as active |
| 156 | `duck.sensitivity` | Duck Sense | 0% to 100% | 50% | A | Detector speed and knee: higher reacts to quieter, shorter phrases |
| 157 | `duck.release` | Duck Rel | 50ms to 2.00s (log) | 400ms | A | How quickly effects swell back between phrases |
| 158 | `duck.override` | Duck Mode | Auto, Force Duck, Force Open | Auto | A | Manual override: always ducked or always open |

## Stereo

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 159 | `st.enable` | Stereo | Off / On | On | A | Stereo enhancement on/off |
| 160 | `st.width` | Width | 0% to 200% | 100% | AM | Side-signal width (100% = unchanged) |
| 161 | `st.spread` | Spread | 0% to 100% | 0% | AM | Mono-compatible decorrelated spread |
| 162 | `st.monoBass` | Mono Below | 20Hz to 500Hz (log) | 120Hz | A | Everything below this stays mono |
| 163 | `st.center` | Centre Lock | 0% to 100% | 100% | AM | Protects the lead vocal in the centre from widening |
| 164 | `st.midGain` | Mid Gain | -12dB to +12dB | +0.0dB | A | Level of the centre (mid) signal |
| 165 | `st.sideGain` | Side Gain | -12dB to +12dB | +0.0dB | A | Level of the stereo (side) signal |
| 166 | `st.monoCheck` | Mono Check | Off / On | Off | A | Monitor the output in mono |

## Output

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 167 | `out.limiter` | Limiter | Off / On | On | A | Output limiter on/off |
| 168 | `out.ceiling` | Ceiling | -12dB to +0.0dB | -1.0dB | A | Limiter ceiling |
| 169 | `out.release` | Lim Release | 10ms to 500ms (log) | 80ms | A | Limiter release |

## Sound Morph Wheel

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 170 | `morph.enable` | Morph | Off / On | Off | A | Sound Morph Wheel on/off. In Tracking mode its Hard Tune sector tunes only while Pitch Corr is on (no added latency) |
| 171 | `morph.angle` | Morph Angle | 0deg to 360deg | 0deg | A | Position around the wheel (which characters are blended) |
| 172 | `morph.depth` | Morph Depth | 0% to 100% | 0% | A | Distance from the centre (how far toward the characters) |
| 173 | `morph.intensity` | Morph Int | 0% to 200% | 100% | A | Scales every morph offset |
| 174 | `morph.glide` | Morph Glide | 0us to 2.00s | 150ms | A | Glide time when the wheel jumps |
| 175 | `morph.slot` | Morph Slot | Live, Slot 1, Slot 2, Slot 3, Slot 4, Slot 5, Slot 6, Slot 7, Slot 8 | Live | A | Recall a saved wheel position (Live = use Angle/Depth) |

## EQ

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 176 | `eq.b5Type` | B5 Type | Bell, Lo Shelf, Hi Shelf, Notch | Bell | AD | Band 5 shape |
| 177 | `eq.b5Freq` | B5 Freq | 20Hz to 20.0kHz (log) | 700Hz | AD | Band 5 frequency |
| 178 | `eq.b5Gain` | B5 Gain | -18dB to +18dB | +0.0dB | AD | Band 5 gain |
| 179 | `eq.b5Q` | B5 Q | 0.10 to 18.0 (log) | 1.00 | AD | Band 5 bandwidth |
| 180 | `eq.b6Type` | B6 Type | Bell, Lo Shelf, Hi Shelf, Notch | Bell | AD | Band 6 shape |
| 181 | `eq.b6Freq` | B6 Freq | 20Hz to 20.0kHz (log) | 5.00kHz | AD | Band 6 frequency |
| 182 | `eq.b6Gain` | B6 Gain | -18dB to +18dB | +0.0dB | AD | Band 6 gain |
| 183 | `eq.b6Q` | B6 Q | 0.10 to 18.0 (log) | 1.00 | AD | Band 6 bandwidth |

## Global

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 184 | `global.floorGuard` | Floor Guard | Off / On | On | A | Keeps compression from raising background hiss and hum between phrases |

## Pitch Correction

| # | ID | Name | Range | Default | Flags | Description |
|---|---|---|---|---|---|---|
| 185 | `pitch.sound` | Tune Sound | Modern, Natural, Classic, Best | Best | A | How the correction is made: Best (the voice is rebuilt with only its pitch changed, WORLD vocoder: the cleanest; about 130 ms of latency, which hosts make up for on playback), Modern (keeps your tone, PSOLA), Natural (classic method that keeps your tone) or Classic (the 1997 hard-tune sound: the voice's tone moves with the pitch). Natural, Classic and Best work in Mix mode; Tracking (live) always uses Modern |
| 186 | `pitch.voice` | Voice Range | Custom, Low, Mid, High | Custom | A | Quick voice range: Low (50-500 Hz) for deep voices, Mid (70-1000 Hz), High (150-1600 Hz) for high ones; sets Range Low and Range High. Custom leaves them as set |
| 187 | `pitch.followKey` | Follow Key | Off / On | On | AD | In Roomtune Studio Suite: Key and Scale follow the song's key (the Key box) whenever it changes. Other hosts don't share their key, so it does nothing there |
