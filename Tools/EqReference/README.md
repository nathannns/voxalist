# EQ reference kit (FabFilter Pro-Q 2, black box)

`Source/DSP/VisualEQModule.h` (the "EQ" module) follows the installed Pro-Q 2 AU `aumf,FQ2p,FabF`, measured
2026-11-30 from impulse responses only (no decompiling).

Found:
- Bell, low/high shelf and the 12 / 24 dB/oct cuts at Q 1 are exactly TptSvf's analog prototypes (fit 0.000 dB rms
  in Natural Phase mode); only the Q knob scale differs. Bell: internal Q = Q / sqrt 2. Shelf: internal Q =
  Q^0.46975 / sqrt 2 (Pro-Q's 0.025..40 maps geometrically onto 0.125..4, 1 -> 0.707). Same at every gain.
  `CurveEq::designQ` applies it for the DSP, both EQ screens and band solo.
- Pro-Q 2's 12/24 dB cuts at Q 1 = Butterworth (0.7071; 0.5412 + 1.3066), same as Voxalist's.
- Zero Latency mode vs analog, 20 Hz - 20 kHz: Pro-Q worst 1.3 dB (low-pass 14 kHz 24 dB near 20 kHz), Voxalist's
  matched designs worst 0.44 dB (a +12 dB 15 kHz bell around 5-10 kHz, where Pro-Q is 0.11). A least-squares
  numerator did not lower the worst case (the impulse-invariant poles limit it), so the 3-point fit stays.

```
./build.sh                          # build/EqReference/eq_render (VoxalistValidation built first)
python3 eq_probe.py proto compare   # Q law fit + same-knob Voxalist vs Pro-Q 2 (Zero Latency / Natural Phase)
```

Pro-Q 2 renders go through Threadline's `Tools/TimeFX` host (`kit.render`). Pro-Q 2 params: `Band 1 State=1` (on),
`Shape` 0 Bell / 1 Low Shelf / 2 Low Cut / 3 High Shelf / 4 High Cut, `Slope` 1 = 12 / 3 = 24 dB/oct,
`Processing Mode` 0 Zero Latency / 1 Natural Phase (320 samples latency at 48k).
