# EQ 73 reference kit (BTQ = Waves Scheps 73, VNTG = IK T-RackS EQ-73; black box)

EQ 73 (`Source/DSP/Neve73Module.h`, tables in `Source/DSP/Neve73Tables.h`) is the Neve 1073 preamp + EQ as Waves models
it in Scheps 73 (mono AU `aufx,N73M,ksWV`, manual: `/Applications/Waves/Plug-Ins V16/Documents/Scheps 73.pdf`), fitted
2026-11-30 to renders only (no decompiling), hosted by Threadline's `Tools/TimeFX` host.

```
python3 n73_probe.py grid && python3 n73_probe.py dense     # EQ responses -> s73_grid.npz, s73_dense.npz (261 curves)
python3 eq_fit.py fit mid && python3 shelf_fit.py            # mid bells -> eq_sections_mid.json; shelves + HPF -> shelf_coeffs.json
python3 nl_measure.py && python3 nl_fit.py && python3 drive_fit.py   # H1..H9 vs level, 33 positions -> s73_nl.npz -> nl_fit.json
python3 harm_map.py && python3 couple_fit.py                 # harmonics vs frequency -> Drive's coupling corner
python3 gen_tables.py                                         # -> Source/DSP/Neve73Tables.h
python3 eq_model.py                                           # interpolation check vs s73_between.npz (in-between gains)
python3 n73_compare.py all                                    # the real module (build/CompReference/vx_render) vs Scheps
```
(`allpass.json` came from a one-off 64 s noise measurement at 0.18 Hz resolution; result: 1st-order + 2nd-order Q 1, both 10 Hz.)

What was measured (and is in the module):
- Path: Input -> PreAmp curve -> 10 Hz all-pass -> HPF / Low / Mid / High -> Phase -> Output. H2 follows the EQ at 2 f0
  (curve before the EQ); its phase at 40 Hz is the all-pass at 80 Hz (all-pass after the curve). Latency 65 samples.
- EQ sections are independent: combined settings = the product of single ones (0.00-0.08 dB). Mid at 0 dB is flat; Low and High
  at 0 dB are not (110 Hz Low at 0: -0.9 dB near 400 Hz; High at 0: +0.47 dB at 1 kHz), hence their real offs.
- Fits per position and 1.5 dB knot: mid = one bell, low / high = 3rd-order rational in polynomial coefficients (pole/zero
  roots swap between equivalent assignments near 0 dB; coefficients don't), HPF = 3rd-order high-pass x first-order shelf
  (-1.6 dB tail just above the corner). Fit <= 0.03 dB rms; in-between gains median 0.008 dB rms, worst 0.2 dB (upper mids
  above 16 kHz: Scheps' own top-octave cramp at 48 kHz). Low +15 dB carries a pure ~16-20 us delay in Scheps (all-pass quirk,
  taken out before fitting).
- PreAmp on: magnitude flat to 0.5 Hz, phase +23 deg at 100 Hz, +540 deg toward DC: a 3rd-order Butterworth-phase all-pass at 10 Hz
  (lead form, (s - a) / (s + a)). The "-3 dB at 10 Hz" a 16k-point FFT shows is resolution, not a roll-off.
- PreAmp curve: memoryless (harmonics identical 31 Hz .. 6 kHz). A soft rectifier (H2 rises, then holds a fixed dBc above
  ~-30 dBFS; H4 14 dB under it, H6 21 dB, as |x| gives) plus a saturating expansion (gain +0.9 dB at -80 M; the odd hump).
  0 L: H2 -96 dBc, -20 M: -46, -80 M: -31. Fit 0.15-0.3 dB rms on H2..H5, gain < 0.01 dB.
- Drive: the same pre-curve (own parameters) -> coupling cap -> +5 dB per step from -20 M -> one asymmetric rail (+-0.356):
  all steps meet the same output (fundamental ~-10 dBFS RMS, H3 -10 dBc). The coupling's DC shift (it grows with level) keeps
  H2 at -16 dBc in hard clipping. Fit 0.1-0.5 dB at 1 kHz; on bass notes H2 runs ~3 dB hot (coupling corner 30 Hz is a compromise:
  Scheps' H2 dips to -38 dBc at 45 Hz). Scheps leaves Drive's DC offset in its output; EQ 73 blocks it (5 Hz).

Measurement trap: removing the host's latency by shifting the output leaves zeros at the end of the
analysis window. That gap fakes level-independent harmonics, equal H2..H5, strongest at low frequencies. `n73_probe.render`
pads the input with a tail (so does Tools/PultecReference `pultec_probe.render` since 1.0.19; EQ 1A's old VINTAGE "iron" was this artifact).

## VNTG: IK T-RackS EQ-73 (AU `aufx,Tr26,Ikmm`), fitted 2026-11-30 (manual: T-RackS 6 Module Processors Manual, ch. 26)

```
python3 ik_probe.py dense                     # curves at -30 dBFS (Line, Gain 0), knots -16..16 in 1.6 dB -> ik_dense.npz (ik_data.py)
python3 ik_fit.py                             # mid bells, low / high shelves, HPF -> ik_coeffs.json (seeded from the previous one)
python3 ik_lh.py                              # Low x High interaction: 440 combos + singles -> ik_lh.npz -> ik_lh.json, off-grid check
python3 ik_even.py                            # even term vs f0 (15 Hz..8 kHz) -> ik_even.npz -> ik_even.json
python3 ik_lf.py && python3 ik_base_fit.py    # 64 s noise (0.09 Hz) -> ik_lf.npz; preamp low end + EQ-in low part -> ik_base.json
python3 ik_hf_fit.py                          # EQ-in high part (bell x 2nd-order low-pass) from a 96 kHz render (ik_hf96.npz) -> ik_base.json
python3 ik_nl.py && python3 ik_nl_fit.py      # H1..H9 vs level, Line / Mic -> ik_nl.npz; free-form curves -> ik_nl.json
python3 ik_oob.py                             # every section's gain above 22 kHz (the module runs at >= 176.4 kHz)
python3 gen_tables.py                         # both voicings -> Source/DSP/Neve73Tables.h (namespace Vntg)
```

What was measured (and is in the module):
- Surface: Mic (Line / Mic), Gain (IN, -20..+20 in 2 dB: a pure gain in front of the curve, so EQ 73's Input does it continuously),
  HPF, Low, Presence 360 Hz..7.2 kHz (no 10 kHz), High 12 kHz (always in), Eq, Phase, Output (pure gain). Gains +-16 dB like IK's
  knobs since 1.0.28 (knots every 1.6 dB; BTQ stays +-15 and its card clamps a VNTG +-16 back to +-15).
- Path: Gain -> curve -> preamp low end -> EQ -> even term -> Output. The EQ is after the clip (a +15 dB Low boost does not clip earlier)
  and the even term after the EQ (its dBc does not move with Low +-15).
- Preamp low end: a resonant ~2nd-order high-pass, -0.7 dB at 10 Hz, +1.0 dB at 15-20 Hz, +0.14 dB at 100 Hz. Mic: the same, +3.0 dB.
- EQ in (Low off, High 0) vs out: +0.9 dB under 30 Hz, +0.3..0.7 dB through the mids, -1.4 dB at 22 kHz, -3.8 dB at 30 kHz (the same
  below 22 kHz at a 96 kHz host: IK's own roll-off, not 48 kHz cramping) and a 4.8 us pure delay (left out).
- Sections in series: product within 0.11 dB, except Low x High: up to ~1.75 dB at +-16 dB both (0.3 dB at +-9), centred
  ~0.4-1.5 kHz; the sign follows the High, the size grows ~quadratically with |Low|. Modelled (1.0.28, ik_lh.py) as two bells
  after the High with a fixed shape per Low position and gains per (Low, High) knot (3.2 dB grid, bilinear): grid worst
  0.33-0.62 dB (median 0.05-0.10), off-grid 0.2-0.38 dB worst (was 0.9-1.35). Neither "sum" nor a cross-term mix fits. Presence at 0 is exactly flat; Low at 0 is not (to 0.3 dB).
- HPF: 3rd order (~18 dB/oct; the manual's "12 dB/oct" is wrong), -1.84 dB pass band, a small bump at the corner.
- Fits: mid <= 0.05 dB rms (worst 0.26 near the top octave), shelves <= 0.1 dB rms, HPF <= 0.08 dB rms, preamp low end 0.06 dB rms,
  EQ-in 0.07 dB rms (high part 0.05 dB worst to 22 kHz).
- Line curve: clean, a soft odd knee from ~-14 dBFS RMS, then an abrupt asymmetric clip from ~0.85 peak (-4 dBFS RMS; right at that
  level 1 kHz clips and 117 Hz does not). Fit: gain within 0.2 dB, H2..H5 within ~1 dB through the clip.
- Mic curve: +3 dB, a near-hard knee at ~-29 dBFS RMS (H3 -95 -> -63 dBc over 4 dB), H2 and H3 rising, then the same clip.
  Fit: within ~3 dB on H2 / H3 from -22 dBFS up (H3 at -24 dBFS: 7 dB low).
- Even term: the same dBc at EVERY level (-30 vs -50 dBFS: 0.0 dB), in or out of EQ. At 1 kHz H2 -62.2 / H4 -69.4 / H6 -73.0 dBc;
  H2 by frequency: -55 (15 Hz), -67.8 (300 Hz, lowest), -55.7 (8 kHz); its shape goes from smooth (low f0) to sawtooth-like.
  Not r |y| (H4 / H6 14 / 21 dB under H2), not |y| through a filter (fits under ~300 Hz only): sgn(y) x (y through a one-pole
  low-pass, 3.6 kHz) through a fixed filter F (biquad x a pole held at 40 kHz), DC removed (ik_even.py, 1.0.28): H2..H8 within
  0.50 dB rms of IK from 30 Hz to 20 kHz (worst 2.5 dB: H2 at 16 kHz). Real, not the latency gap: the renders are padded.
- Low-level data under ~8 Hz is the even term's own low end (its DC through the preamp high-pass), not the linear response.
