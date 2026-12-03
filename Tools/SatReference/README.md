# Saturation reference kit (Soundtoys Decapitator, black box)

`Source/DSP/SaturationModule.h` (the "Saturation" module) follows the installed Decapitator AU `aufx,"DEC ",SToy`,
measured from renders only: Tube = style T, Iron = style N, Tape = style A, Drive 0..100 % = Decapitator Drive 0..5,
Decapitator's Auto (gain) off and our output at unity small-signal gain instead.

## Model (2026-12-03, 1.0.34)

Decapitator's Drive is an input gain into **one fixed circuit per style**: T 2.4, N 3.0, A 3.35 dB per Drive unit
(`sat_fit.py --steps`; at the same circuit level Drive 0 / 2.5 / 5 give the same response to 0.01 dB). So each type is
one model driven harder, not a curve per Drive:

    v = G x -> [Iron: flux] -> u = v + bias(v) -> y = f(u) (residual ADAA1) -> z = y + hf(l) HP1(y) + lf(l) BP(y)
      -> style response -> / G          (l = u for Tube, a 10 ms envelope of |v| for Tape)

- **Tube bias** (`bias_trace.py T`): the per-cycle operating point on 1 kHz bursts jumps on a loud note, overshoots
  ~25 ms after the attack and settles by ~80 ms (the "dip after each attack"). b = k1 LP(g) - k2 LP(g) (14.8 / 19.4 ms)
  + a level term, g = max(|v| - 0.54, 0)^0.94.
- **Iron pulse** (`pulse_trace.py`, 1.2 s bursts): the operating point swings away over ~100 ms after an onset and back
  by ~250 ms while the note holds, sooner when louder, and saturates above circuit ~+4 dBFS. Its gain dip is 1.6 / 3.7 /
  6.9 / 7.6 dB at circuit -6 / -3 / 0 / +3 dBFS, ~0 at +9, 7 again at +15 (the bias's effect on gain depends on where it
  sits on the curve). b = -max tanh (gain (F - S) / max), F = 2 one-poles (33 ms) of max(|v| - 0.15, 0)^2.8, S = 3 more
  (25 ms) after F.
- **Iron held note** (`held_fit.py`, run after `sat_fit.py`): on a loud held note N's operating point moves away AGAIN
  after the pulse. Its H2 dips near 0.38 s, swings back up to a peak near 0.66 s and settles by ~1 s (same phase: the
  same direction as the pulse), and the fundamental compresses a little more (circuit +3 dBFS: steady H2 -16.7 dBc where
  curve + pulse give -23.5; gain -6.0 dB vs -4.8). b = -holdBias tanh(holdK LP(max(|v| - 1.17, 0)^1.21)), LP = 4 one-poles
  of 118 ms, fitted to the steady part (1.0-1.6 s) of 1.6 s tones with the first 0.5 s penalised for moving, on top of
  the curve (not refitted). A ONE-pole hold, as tried in 1.0.30, is already ~60 % up inside the dip's 300-500 ms window:
  that is what cut the dip; four poles keep it out.
- **Energy calibration** (`sat_calib.py iron|tube`, after `held_fit.py`): Iron since 1.0.32, Tube since 1.0.33 (Tube: ~1 dB
  short of T from 160 Hz to 2 kHz, 2-2.7 dB at Drive 0 -18 and Drive 100 -10 dBFS; bias kernel x0.86; penalties: dip,
  THD, the top's level shift). Iron: N's low-level even harmonics swing in sign over
  time (its operating point rings after an onset), so the time-domain least squares averages them toward zero and Iron
  distorted too little at low level (Drive 0 at -18 dBFS: 1-5 dB under N above 300 Hz) and at the hottest settings.
  The fitted residual's even and odd parts are rescaled by multipliers piecewise linear in |u| (0 / 0.25 / 0.5 / 1 / 2),
  and the flux amount x3.5, to match the distortion SPECTRA of the fit's sung windows (the held-out metric's measure),
  with the dip, the held note's H2 and the Drive 0 / 100 THD as penalties. A free bias per 20 ms window on one curve
  could not reproduce N's low-level H2 at all (circuit -10.5: -40 vs -32 dBc, no phase flip), so energy, not
  waveform, is what the curve can match there.
- **Iron flux**: a soft limit on a 1-pole (143 Hz) low-passed copy, residual differentiated back.
- **Level-dependent response (Tube)**: Decapitator T's response moves with the instantaneous level, within the cycle:
  a loud 300 Hz, 1, 3 or 6 kHz note shifts an 11 kHz probe identically, already 2 ms after its onset. It is flat up to
  circuit -36 dBFS and starts at about -33; at -18 dBFS 11 kHz sits 0.54 dB lower and 3.6 deg later, 150 Hz 0.39 dB
  lower (re 1 kHz, re -60 dBFS): a ~9 kHz pole sliding down plus a deepening ~160 Hz bell. Modelled as depths hf(u),
  lf(u) (piecewise linear on 33 knots, 0 at rest) times a fixed one-pole high-pass (9 kHz) / band-pass (160 Hz, Q 0.9)
  of y, fitted (linear) on single tones at -42..0 dBFS with the curve (with only -24..-6 the depths leaked down to
  -48 dBFS: 11 kHz -0.30 dB at -36). Its phase lag grows a constant 1.3 deg per 6 dB while the magnitude plateaus;
  one depth on one high-pass ties the two, so ours carries about half the phase. Driving the same depths from an
  envelope matches T's tones almost exactly (-0.63 dB / -3.7 deg at -18) but costs VOX_1 at Drive 0 2.4 -> 3.9 dB:
  T's top really moves within the cycle.
- **Level-dependent response (Tape)**: Decapitator A's top is flat to circuit about -16 dBFS, then 11 kHz drops
  -0.23 / -0.56 / -0.90 dB at -12 / -6 / 0 (phase 2.5 deg per 6 dB) while 4 kHz rises 0.1 dB. Modelled as depths on a
  10 ms envelope of |v| (two one-poles, x pi/2: a sine reads its peak) times a 9 kHz one-pole high-pass and a 4.5 kHz
  band-pass (Q 0.7), solved per level on A's tone fundamentals at 4 / 8 / 10.9 / 14 kHz (`sat_fit.level_top`), the
  curve unchanged. A time-domain fit can't do it: at 48 kHz the hot 11 / 14 kHz tones' aliased harmonics are in the
  error, the depth trades the fundamental against them, and an instantaneous depth fakes the drop by intra-cycle mixing
  (vocals 0.5 -> 7 dB). Iron's response barely moves (< 0.15 dB).
- **ADAA**: the residual's ADAA1 average sits half a sample late; it is extrapolated back (1.5 r[n] - 0.5 r[n-1]), else
  the compression lands with a phase LEAD at high frequencies (+15 deg at 11 kHz under a loud note, at 96 kHz) where
  Decapitator lags. Alone this took VOX_1 -18 Tube 5.0/2.0/1.2 -> 4.7/1.7/0.9 dB.
- **Curve**: one per type, linear between 97 asinh-spaced knots, fitted by linear least squares in the time domain on
  tone bursts at Drive 0 / 2.5 / 5 plus three sung takes (Gloria, Natal, Dia at -18 and -10 dBFS RMS; VOX_1 held out),
  each sample weighted by its local level and each case by its own distortion energy, alternating with the depths.
  Steady 1 kHz tones (`TONEFIT`): Tube as time-domain cases (weight 3, circuit >= -21 dBFS); Iron as rows on their
  complex harmonics 1..6, each relative to its own size floored at -50 dBc (Decapitator N's harmonics swing 20 dB within
  1.5 dB of level, which time-domain rows don't notice; the fundamental pins the steady compression: without it Iron
  compressed a steady circuit +15 dBFS tone 11.3 dB where N does 17.7, now 14.9); Tape none (already within 10 %). A curvature penalty (slope
  change per unit u) keeps the dense knots near 0 smooth: without it the small-signal gain wandered (-0.05 dB at
  -63 dBFS, +0.29 at -40) and Tube's -42 dBFS THD was 23x Decapitator's (now 4x).
- **Response**: HP2 + 2 bells + high shelf fitted to -50 dBFS tones (unchanged). The fit's target uses Decapitator's
  true response: those sections + the extra latency below 2 kHz, the impulse response above 4 kHz.

Measurement traps found on the way (each one had biased an earlier fit):
- Decapitator's real latency is ~63 samples, ~0.9 sample more than it reports (62); with the reported value a
  time-domain fit can't get below -11 dB.
- Its impulse response must keep the oversampler's pre-ringing (-29 dB of energy before the reported latency);
  cutting it skews 10.9 kHz by ~0.5 dB. Below ~200 Hz the impulse response of N and A wiggles by 1-2 dB against
  steady tones, so the low end comes from tones.
- When padding an FFT, the wrapped pre-ringing must stay at negative time (at the end of the padded buffer).
- Level-response tones must be scored on their bodies only: in the gaps the level weighting is huge and any tail
  dominates the fit.

## Results (sung takes, distortion spectrum = output minus each one's linear response, 1/3 octaves, rms dB difference)

VOX_1 = its first 20 s (held out), Gloria = its densest 8 s; -18 / -10 dBFS active RMS of the whole file;
Drive 0 / 50 / 100; 1.0.29 -> 1.0.30 (C++ at 96 kHz):

| | VOX_1 -18 | VOX_1 -10 | Gloria -18 | Gloria -10 |
|---|---|---|---|---|
| Tube | 2.4/0.9/0.3 -> 2.5/0.9/0.3 | 0.7/0.5/0.9 -> same | 1.5/1.2/1.0 -> same | 1.0/1.2/1.9 -> same |
| Iron | 3.5/2.6/1.2 -> 3.7/2.6/1.1 | 2.4/1.0/0.8 -> 2.5/1.1/1.1 | 2.5/0.9/1.3 -> 2.5/0.8/1.6 | 0.8/1.1/3.8 -> 0.8/1.8/1.8 |
| Tape | 0.5/0.5/0.3 -> 0.5/0.4/0.4 | 0.6/0.4/0.3 -> 0.4/0.4/0.4 | 0.3/0.6/0.5 -> same | 0.7/0.5/0.3 -> 0.7/0.5/0.2 |

Held out (`sat_probe.py heldout`: 15 s of each take that no fit saw, 24 cases), total 1.0.29 -> 1.0.30: Tube 33.6 ->
33.5, Iron 37.7 -> 33.0 (worst 3.9 -> 3.0), Tape 9.1 -> 9.2.

1.0.34 (Tube calibration on 10 knots, `sat_calib.py tube --fine`, warm-started): held-out Tube 25.4 -> 22.9 (worst
2.2 -> 1.7), THD 0.93 / 3.18 / 9.78 % (T 0.93 / 2.62 / 9.42). The same for Iron overfit (training 21.3 -> 20.2, held-out
31.3 -> 32.0): Iron keeps 5 knots.

1.0.33 (Tube energy calibration): held-out Tube 33.5 -> 25.4 (worst 2.7 -> 2.2), -18 dBFS THD 1.01 / 3.16 / 10.41 ->
0.97 / 3.17 / 11.06 % (T 0.93 / 2.62 / 9.42), dip 3.7 -> 3.2 dB (T 3.9), top shift unchanged.

1.0.32 (Iron energy calibration): held-out Iron 32.8 -> 31.3 (worst 3.0 -> 2.5), Drive 50 -18 dBFS THD 1.44 -> 1.91 %
(0.55 -> 0.72x; H3 -54 -> -43 dBc, N -43), dip 5.7 -> 5.9 dB, held H2 -15.6 -> -16.4 dBc (N -16.7).

1.0.31 (Iron held note): held-out Iron 33.0 -> 32.8 (Tube / Tape unchanged), Iron dip 5.9 -> 5.7 dB, Drive 100 -12 dBFS
steady H2 -23.5 -> -15.6 dBc (Decapitator -16.7; new validation check), steady gain at circuit +3 / +6 / +9 dBFS
-4.8 / -7.3 / -9.9 -> -5.2 / -8.1 / -10.4 dB (Decapitator -6.0 / -9.1 / -12.4).

Steady -18 dBFS 1 kHz THD, ours / Decapitator: Tube 1.00 / 1.21 / 1.04 x (1.0.34), Iron 1.05 / 0.72 / 0.85 x (1.0.32), Tape 1.00 / 0.97 /
0.91 x at Drive 0 / 50 / 100. Dips (validation): Tube Drive 100 -9 dBFS 3.7 dB (Decapitator 3.9), Iron Drive 100
-12 dBFS 5.9 dB (7.1; was 4.7). Top vs level (`sat_probe.py level`, 10.9 kHz re 1 kHz minus small signal): Tube
-0.09 / -0.48 / -1.19 dB at Drive 0 -36 / -18 / -6 dBFS (Decapitator 0.00 / -0.54 / -1.51); Tape -0.22 / -0.53 /
-1.00 at -12 / -6 / 0 (-0.23 / -0.56 / -0.90), phase -1.6 / -3.9 / -5.6 deg (-1.8 / -4.3 / -6.7).

Open:
- Iron at Drive 50 steady -18 dBFS (circuit -10.5) runs 0.72x Decapitator's THD (1.0.32; H2 -35 vs -32 dBc, H3 matches).
  Forcing it into 25 % in the calibration (0.84x) cost held-out vocals 31.3 -> 32.6: N builds that H2 up on HELD tones,
  which a static curve can only follow by distorting vocals more too. N's steady low-level harmonics are erratic in level (H2 -53 / -45 / -35 / -32 / -34 dBc at circuit -15 / -13.5 /
  -12 / -10.5 / -9) and the H2 null moves from about circuit -8 at the onset to -14.5 once held. That looks like two
  stages with a coupling cap re-biasing the second, which one curve can't follow. Tried on 2026-12-03, all worse on
  held-out vocals: a held bias at low level (H2 vs bias on this curve is erratic: no bias within +-0.2 reaches -32 at
  circuit -10.5); a held second table y = f(u) + h e(u) (38-69); refitting the curve on 1.5 s steady tones (45.7, dip
  3.5) or on whole 1.6 s harmonic trajectories (52-62); refitting with the held bias inside (30.4 but dip 4.1).
  Two stages (asymmetric tanh, one-pole coupling cap re-biasing a fitted second curve, free amount and time constant):
  no better than one curve on the trajectories (-1.28 vs -1.17 dB), circuit -10.5 H2 worse. What N's low-level H2 does
  (complex, re its onset value): its operating point RINGS after an onset - the pulse's way (H2 flips phase at
  circuit -10.5, so a far larger bias than our pulse gives there), the other way at ~260 ms, near rest at ~380 ms, and
  settles on the side opposite the pulse; at hot levels it settles on the pulse's side (the 1.0.31 held bias).
- Iron as a circuit model (tried 2026-12-03): N is "based on the Neve 1057 input channel" = 7524 input transformer + B100
  preamp (Neve D/10,001: AC107 + NKT216 germanium, shunt feedback, DC servo) + B104 line amp (Neve D10004, technicalaudio.com:
  BC109 + NKT216/OC36 germanium Darlington into an LO1166, DC servo from the OC36 emitter). In ngspice the chain shows N's
  kinds of behaviour (smooth B100 H2, a level-dependent H2 phase flip, a slow bias drift when hot), but fitted to N's tones
  (input level, staging, both servos, R9, source impedance) it scored 0.91 against today's Iron 0.71: the real 1057 is
  high-feedback, nearly clean below clipping (circuit -21 dBFS H2 -61 vs N -46 dBc) and then clips square (+3 dBFS H3 -1 vs
  N -13 dBc). Decapitator's N is a softened character model, not the circuit at its real levels.
- Tube's top refit on T's tone fundamentals (2026-12-03, computed as the module runs: 96 kHz, ADAA, TPT filters, which
  reproduces the plugin's measured top to 0.03 dB): magnitude AND phase then track T from circuit -42 to +6 dBFS (+6:
  -1.48 dB / -9.6 deg vs T -1.45 / -9.3; before -4.56 / +27), 150 Hz within 0.05 dB. Not kept: the larger instantaneous
  depths modulate the treble within each cycle, which adds harmonics (-18 dBFS THD 1.3x / 1.36x T at Drive 0 / 50, held-out
  vocals no better). sat_fit.py's time-domain fit keeps the depths small because it sees that side effect.
- Tube's level-dependent phase is about half of Decapitator's, and above circuit -6 dBFS the depth overshoots (11 kHz
  -2.3 dB at 0 where T plateaus at -1.6); see the Tube paragraph above.
- Above circuit ~+5 dBFS (Drive 100 with a hot input) 11 kHz tones read too low with a phase lead in all three styles
  (-4.7 dB / +32 deg at +17 for Tape): the curve at 96 kHz with ADAA1 on a 9-sample-per-cycle tone. No vocal goes there.

```
python3 sat_fit.py && python3 held_fit.py && python3 sat_calib.py iron && python3 sat_calib.py tube \
  && python3 sat_calib.py tube --fine && python3 gen_tables.py   # ~3.5 h
python3 bias_trace.py T                       # Tube: per-cycle bias on Decapitator's bursts + the kernel fitted to it
python3 pulse_trace.py                        # Iron: per-cycle bias on 1.2 s bursts + the pulse kernel
./build.sh                                    # build/SatReference/sat_render (VoxalistValidation built first)
python3 sat_probe.py tones vocal              # harmonics at 100 Hz / 1 / 4 kHz, and a real take, vs Decapitator
python3 sat_probe.py level heldout            # the top vs level; the vocal metric on segments no fit saw
```

Decapitator renders go through Threadline's `Tools/TimeFX` host (`kit.render`). Quirks:
- its parameters appear only after AudioUnitInitialize (the host prepares once when the list is empty);
- a Style change finishes on the message thread while audio runs: `--preroll 500` (silence with the message loop
  pumped), else E/N/T/P render as bit-exact bypass;
- Style takes the letters A/E/N/T/P; reported latency 62 samples (real ~63). Params used: Style, Drive, AutoGain=Off,
  Mix=100, Punish=Off, LowCut=20, HighCut=20000, Tone=0, LowThump=Off.
