# Lyricore for MPC

The Lyricore vocal chain as an MPC effect plugin, built with the official MPC Plugin SDK. It runs the same
engine as the desktop plugin (copied in by `Akai_MPC/sync_shared.py`).

* 177 parameters: Meter View (parameter 0, display only), Preset (the 55 factory presets), then every
  shared parameter in the shared table's order. Projects save every parameter by id plus the custom chain
  order and morph slots.
* 17 touch pages: MAIN, MORPH, PITCH, CLEAN UP, EQ, EQ 2, DYN EQ, DE-ESS, HARSH, COMP, COLOUR, BODY, RIDER,
  DELAY, REVERB, SPACE, OUTPUT. Each row of four is one row of Q-Links.
* MPC Sample (Knob FX): Preset, Amount, Retune; with SHIFT: Reverb, Delay, Output.

Not available on the MPC: MIDI-guided pitch correction (MPC effects receive no MIDI; key and scale are
used), the drawn Morph Wheel (angle and depth are knobs), the spectrum display and the meters (the simple
skin format has no meters fed by the plugin).

Requires MPC OS 3.10.1 or later, with Preferences → Enhancements (Beta) → Enable Enhancements and
External Plugin Support turned on. Copy the `Lyricore - VST - Lyricore` folder into `VST2 Plugins` on a
USB drive or SD card. On an MPC Sample (firmware 1.4.0 or later), turn on MIDI Config → Dev Enhancements
(Beta) → Custom Plug-In Support and copy it to `VST2 Plugins` on the microSD card in SD Card Access mode.

Supported: 64-bit MPCs (MPC One G2, Live III, XL and other 64-bit models) and the MPC Sample. On 32-bit MPCs
(MPC X, Live, Live II, One, One+, Key 61, Key 37, Force) it loads, but it is untested there and the estimated CPU
is too high for comfortable use; if you try it, use Tracking mode and one instance. Measured CPU: about 4% of one
desktop core on average, 8.5% for the heaviest preset (Documentation/MPC_PLATFORM.md).

Tune Sound starts on Modern on the MPC. Best (WORLD re-synthesis, the desktop default) can be chosen, but it
needs far more CPU (about a fifth of a desktop core) and adds about 117 ms of latency, so it is for mixing, not
for tracking, and has not yet been tried on an MPC. In Tracking mode Best falls back to the Tracking sound.
Best uses the WORLD vocoder by Masanori Morise (modified BSD licence, included as Content/WORLD-LICENSE.txt in the plugin folder).

Not yet tested on an MPC: compatibility is claimed only after the on-device test.
