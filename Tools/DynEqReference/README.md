# Dynamic EQ reference kit (FabFilter Pro-Q 4, black box)

`Source/DSP/DynamicEQModule.h` reproduces Pro-Q 4's dynamic band with Attack/Release at 50% (automatic)
and a fixed Threshold (Dynamics Auto off). Fitted 2026-11-26 from renders of the installed AU
`aumf,FQ4p,FabF` only: no decompiling.

What was measured (1 kHz unless noted; levels are sine RMS):
- Static: cut and lift are mirror images. |gain| = (dB over Threshold + 3), i.e. the band's peak is
  held at Threshold (lift: +1 dB per dB), limited to Range, through a quadratic knee centred at the
  peak = Threshold with half-width h = 1.535 + 0.0233 R^2 dB (+ 4 ln(1.12 / Q) below Q 1.12).
  Frequency doesn't matter except a ~1 dB shallower curve at 8 kHz (a Pro-Q quirk, not modelled).
- Timing acts on the gain, not the level (release curves match across Ranges): attack ~1.8 ms + 0.3
  band cycles; release ~74 ms after short bursts, two S-shaped ~0.33 s stages once the band has been
  held (memory charges ~40 ms, forgets ~5 s). Fitted by Nelder-Mead to 39 Pro-Q gain tracks (100 Hz -
  8 kHz, 20 ms - 1 s bursts, Range -12/-18/-30): 0.45 dB RMS.

```
./build.sh                                   # build/DynEqReference/deq_render (VoxalistValidation built first)
python3 deq_probe.py static timing           # Pro-Q 4 / Voxalist side by side
TAKES=a.wav:b.wav python3 deq_probe.py vocal # 3 kHz band on real takes
```

2026-11-30: the detector reads the band's PEAK (analytic envelope of the band-pass, caught at once, let go over
~0.65 ms + 2 cycles), not its power: two tones or a harmonic stack in the band act on their summed peak in Pro-Q 4
(2-5 dB harder than a power reading). And Pro-Q 4's bell Q is the knob / sqrt 2 (measured: x0.707 at Q 0.5 / 1.4 / 2 / 4),
the same law as Pro-Q 2 (`CurveEq::designQ`); the Dynamic EQ's bells were sqrt 2 too narrow. Two-tone / harmonic-stack
probes within 0.06-0.27 dB (one 2x pair 1.1 dB); unseen takes (Gloria, Dia lahir, Natal, VOX_1 60 s; level in
f/1.5..1.5f per 10 ms frame, 4 settings each) median |d| 0.00-0.10 dB, p95 0.13-0.72 (was 0.40-1.41 / 0.78-3.0).
Tone timing 0.47 -> 0.50 dB rms (attack a little quick now), statics within 0.05 dB.

Results at fit time: static within 0.15 dB; timing tests mean RMS difference 0.47 dB; real takes
(VOX_1, Denganmu Tuhan vocals) median |Pro-Q - Voxalist| 0.47 / 0.53 dB while the band is active,
95th percentile 2.2 / 1.6 dB. Pro-Q renders go through Threadline's `Tools/TimeFX` host (`kit.render`).
