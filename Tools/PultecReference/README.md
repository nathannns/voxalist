# EQ 1A reference kit (IK T-RackS EQP-1A = MODERN, Waves PuigTec EQP1A = VINTAGE; black box)

EQ 1A (`Source/DSP/PultecModule.h`) is the Pulse Techniques EQP-1A passive network + tube make-up stage,
fitted 2026-11-29 to renders of the installed IK T-RackS EQP-1A AU (`aufx,Tr09,Ikmm`) only (no decompiling),
hosted by Threadline's `Tools/TimeFX` host. VINTAGE (2026-11-30) is the same circuit fitted to Waves PuigTec EQP1A
(`aufx,P1AM,ksWV`, mono AU). Its AU has no LowBoost parameter: LowBoost_0..10 are aliases of it, 0..1 = dial 0..11.

- `pultec_probe.py grid | sweeps | puig`: cross-spectrum responses (white noise, -24 dBFS RMS) for 143 + 48 settings
  -> `ik_grid.npz`, `ik_sweeps.npz` / `puig_grid.npz`, `puig_sweeps.npz`. `thd [name=value ..]`: harmonics vs level at 117 / 1013 / 4987 Hz (IK adds
  hum on the 50 Hz grid, so tones stay off it).
- `harm_measure.py ik|puig`: H2..H5 + gain at 7 off-grid frequencies x 8 levels -> `<name>_harm.npz`.
- `tube_fit.py` (VINTAGE tube curve), `tube_fit_ik.py` (MODERN) -> `tube_puig.npy`, `tube_ik.npy`. Both references' harmonics
  are the same from 63 Hz to 5 kHz.
- `pultec_fit.py ik|puig [fit|show|cpp]`: the network in closed form (topology: Barrera 2023, CC BY 4.0, see THIRD_PARTY_NOTICES.md;
  R3 fixed at 10k for scale), a free pot-law table per pot and the unit's chassis filters; least squares on
  log magnitude + phase over 20 Hz..20 kHz. Writes `fit_x.npy`, prints the constants pasted into the module.
- `puig_compare.py curves`: EQ 1A (vx_render) vs Waves PuigTec EQP1A vs IK on 60 settings -> `puig_curves.log`.
  PuigTec's AU has no LowBoost parameter: LowBoost_0..10 are aliases of it, 0..1 = dial 0..11.
- `warp_check.py`: the trapezoidal (bilinear) network vs analog per internal rate and prewarp choice.

```
python3 pultec_probe.py grid && python3 pultec_probe.py sweeps && python3 pultec_probe.py puig
python3 pultec_fit.py ik fit && python3 pultec_fit.py puig fit && python3 pultec_fit.py puig cpp
python3 harm_measure.py puig && python3 harm_measure.py ik && python3 tube_fit.py && python3 tube_fit_ik.py
```

What was learned (and is now in the module):
- Fit: magnitude median 0.07 dB, worst 0.18 dB rms per setting (186 settings). Pot laws: low Boost / Atten are
  audio taper (knob 5 = 10 % of the pot), high Boost / Atten / Bandwidth linear, as on the EQP-1R drawing.
  The LC branch of each high frequency does not resonate at the panel frequency (8 kHz setting: 6.9 kHz);
  IK shares capacitors between 3/4, 5/8 and 10/12 kHz like the hardware's switch.
- Bandwidth 0 = sharp (+19.7 dB at 8 kHz), 10 = broad (+12.0). Output 0..10 = -15..+15 dB, 3 dB per step.
- Flat, IK rolls off the low end (-1.8 dB at 20 Hz, +70 degrees): 2nd-order 9.2 Hz Q 1.35 + 1st-order 20.5 Hz
  high-pass, plus +0.24 dB at 20 kHz; and sits +0.13 dB at 1 kHz (not copied: EQ 1A is 0 dB flat at 1 kHz).
- Tube stage: H2 rises 1 dB per dB (-68 dBc at -18 dBFS RMS), flat over frequency; the odd part expands
  (+0.3 dB at 0 dBFS RMS). Above that IK keeps expanding (+6 dBFS RMS in -> +12 dB out, clipping at +-6.8);
  EQ 1A goes straight beyond +-1.5.
- Digital: the bilinear network cramps the top octave by up to 1.4 dB at 96 kHz and 0.4 dB at 176.4 kHz, so
  the slot runs EQ 1A at >= 176.4 kHz (4x at 44.1/48, 2x at 88.2/96); 38 samples of latency at 48 kHz (IK 34).
  The LC branch is prewarped in centre and slope, the atten capacitor at 0.75 x its frequency.

VINTAGE (PuigTec), 2026-11-30:
- PuigTec's reported latency is 4.8 us (0.23 samples) short: phase rising linearly to +34 degrees at 20 kHz. The fit
  takes that delay out first. Flat it sits +1.15 dB hot (not copied), has a +0.3 dB bump near 5 kHz (the unit's bell)
  and no low-end roll-off (1 Hz high-pass kept for DC). Fit: median 0.07, worst 0.40 dB rms (20/30 Hz low settings
  carry up to ~0.5 dB broad offsets). High boost much gentler than IK (sharp max +14.7 vs +21.5 dB).
- Tube: H2 -58.5 / H3 -62.8 dBc at -18 dBFS RMS, H2 rising ~0.8 dB per dB and saturating. Curve
  x + a2 x^2 (1 + (x/k2)^2)^-s2 + a3 x^3 (1 + (x/k3)^2)^-s3, tabulated in the module (two pow() per sample cost 1.2 %).
- No low-end "iron" (2026-11-30): the fixed-dBc low-end harmonics first measured here were a probe artifact. Removing the
  host's latency by shifting the output left zeros at the end of the analysis window (149 samples for PuigTec), which fakes
  level-independent harmonics, strongest at low frequencies. `render` now pads a tail; re-measured, PuigTec and IK both
  distort the same at 63 Hz as at 1 kHz. MODERN's tube was refitted on the clean data too (H3 had been ~3 dB off).
- CPU at 48 kHz (stereo, net of an empty rack): VINTAGE ~1.4 %, MODERN ~1.0 % (PuigTec 0.28 %, IK 1.15 %).
