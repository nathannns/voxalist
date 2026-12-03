# Dynamics reference kit (Waves CLA-76 / CLA-2A / CLA-3A / dbx-160 / SSLComp, FabFilter Pro-C 2 / Pro-DS, black box)

FET 76 (`Source/DSP/FetCompressorModule.h`) and Opto 2A (`OptoCompressorModule.h`) are voiced after
Waves CLA-76 (Bluey = Blue, Blacky = Black) and CLA-2A, fitted 2026-11-27 from renders of the
installed AUs only (`aufx,76CS,ksWV`, `aufx,LA2S,ksWV`): no decompiling. IK Black 76 / White 2A are
installed too and used only as a cross-check. Pro-style plugins render through Threadline's
`Tools/TimeFX` host binary (Waves prints to stdout, so the latency line is parsed with a regex).

- `vx_render.cpp`: one Voxalist module in slot 1 of the real processor at 1x, offline.
- `comp_probe.py`: identical stimuli through CLA / IK / Voxalist; tests `static timing harmonics
  response` (FET) and `ostatic otiming ohf oharm oresponse` (opto); `export` / `oexport` write the
  CLA targets for the fitters.
- `fet_fit.cpp`, `opto_fit.cpp`: run our real modules on the same stimuli and Nelder-Mead the
  Voicing (static curves first, then timing; the FET's attack window is weighted up). They print
  the Voicing initialiser to paste into the module.

```
./build.sh vx_render; ./build.sh fet_fit; ./build.sh opto_fit   # after building VoxalistValidation + Voxalist
python3 comp_probe.py export && ../../build/CompReference/fet_fit fet_targets.bin 1   # 0 = Blue, 1 = Black
python3 comp_probe.py oexport CLA2A && ../../build/CompReference/opto_fit opto_targets.bin 2a
python3 comp_probe.py oexport CLA3A && ../../build/CompReference/opto_fit opto3_targets.bin 3a
python3 comp_probe.py ostatic CLA3A VXOPTO3   # 3A: peak / gain given on 0..100, the 0..10 dials get a tenth
python3 comp_probe.py vexport && ../../build/CompReference/bus_fit bus_targets.bin   # Bus Comp vs SSLComp (VOCAL=take.wav)
python3 comp_probe.py cexport && ../../build/CompReference/comp_fit comp_targets.bin  # Comp vs Pro-C 2 Clean (VOCAL=take.wav)
python3 comp_probe.py dsexport && ../../build/CompReference/ds_fit ds_targets.bin      # De-Esser vs Pro-DS (VOCAL=take.wav)
python3 comp_probe.py vrexport && ../../build/CompReference/rider_fit rider_targets.bin    # Rider vs Vocal Rider (VRSEG=t0,t1,t2 = other vocal parts)
python3 comp_probe.py rvstatic; python3 comp_probe.py rvexport && ../../build/CompReference/rvox_fit rvox_targets.bin 300   # Rebirth vs RVox (+ check rvox_unseen.bin)
python3 comp_probe.py static        # default targets: CLA76B VXFETB CLA76U VXFETU
python3 comp_probe.py ostatic CLA2A IK2A VXOPTO
```

What was learned (and is now in the modules):
- CLA-76 Input moves the threshold 1 dB per dB (our Input 0 = CLA Input -30); Bluey is ~5.7 dB more
  sensitive; higher ratios raise the threshold (+2..6 dB); its Output knob is not true dB (ours is).
- CLA-76 attack is much slower than the 1176 spec (63 % in ~1.3-8 ms), release up to ~3-4 s at 1.
- CLA-76 harmonics follow only the level after the gain cell (not GR, not Output, not ALL): H2 and H3
  both rise 1 dB per dB through a ~250 Hz high-pass; low-frequency H3 from the output iron grows
  ~1 dB per dB. A peak detector's twice-per-cycle gain ripple adds bass H3 CLA doesn't have: the FET
  detector reads the analytic envelope (`AnalyticEnvelope`, 90-degree all-pass pair) instead.
- CLA-76's detector is a full-wave PEAK reader (2026-11-30): waves of equal peak read alike (pulses of either
  polarity, h2 at +-90 degrees, 100 Hz = 1 kHz; all within ~0.4 dB). The analytic envelope above read them up to
  1.8 dB apart, which on vocals left ~1 dB of slow gain drift vs CLA. FET 76 now reads a held true peak
  (`HeldTruePeak`: 6 ms hold, no ripple above ~83 Hz) of the signal BEFORE the gain cell (a hold inside the
  feedback loop sees stale pre-reduction peaks and overshoots; the old "output + reduction" level is the same).
  That also fixed the EXT key path, which added the reduction to a key that never had any. Unseen takes (Gloria,
  Dia lahir, Natal; 10 ms windows, offset removed): Black 0.17-0.34 dB (was 0.24-1.07), Blue 0.19-0.38
  (0.20-0.71), ALL 0.36-0.84 (0.41-1.18), voicings unchanged. A refit with vocal in the cost only traded statics
  (0.32 -> 0.70 dB) for a little vocal, so it was not kept.
- CLA-76 roll-off is a bilinear low-pass near Nyquist (Black 22.7 kHz Q 0.43; Blue 20.2 kHz Q 0.40
  plus a 29 kHz one-pole): matched within 0.03 / 0.19 dB. It moves with the session rate, so 44.1 and
  96 kHz have their own fits (`FetCompressorModule::RollOff`, 2026-11-29, within 0.2-0.5 dB to 20 kHz):
  at 96 kHz Blue is a gentle first-order slope (-1.8 dB at 15 kHz, -2.95 at 20k). Waves ignores
  `Revision=Bluey` by name at 44.1 kHz (renders Blacky): set `Revision=0` / `1` there.
- CLA-2A Gain is an audio taper (table in the module, 32 = unity); its harmonics follow the output
  level, flat across frequency (H2 -54.4 / H3 -60.9 dBc at Gain 40, -24 dBFS in); bass gets gritty
  only while compressing (opto ripple), so the opto keeps a rectifying detector.
- CLA-2A Hi Freq: an emphasised sidechain path (high shelf) plus a flat path Hi Freq mixes in, then
  a low-pass ~10-14 kHz; Limit steepens with level up to a ~30 dB ceiling.
- CLA-3A (`aufx,LA3S,ksWV`, Opto 3A, fitted 2026-11-27): Gain linear 5 dB per step (unity 4.08) and
  after the detector; Peak Reduction moves the 1 dB point 10 dB per step at the bottom, ~2 near 10
  (PR 5 = -21.5 dBFS RMS at 1 kHz; 0 = off), reduction tops out ~35.6 dB; ~0.75 dB per dB above
  the knee, Limit steeper. Hi Freq crossfades the sidechain from HF-emphasised (0) to flat (100)
  with 1 kHz sensitivity unchanged (opposite of the CLA-2A's). Slower than CLA-2A (63 % attack
  10-13 ms). Harmonics follow the output level (after Gain) but only from the iron: H2/H3 rise
  1 dB per dB, fall ~11 dB per octave above 50 Hz (H3 -67 dBc at 100 Hz, Gain 5.5, -24 dBFS), clean
  mids; +1.4 dB at 20 kHz. Its cell speeds up with its light (2026-11-29, `opto_fit opto3_targets.bin 3a joint`):
  the attack's time constant runs ~6.5 ms far from the target to ~25 ms near it (attack x 10^(0.64 x error / 20)),
  the fast release speeds up with the reduction (x 10^(0.83 x GR / 20)), so the release slows as it recovers and
  bass ripple grows ~1 dB per dB of reduction (100 Hz H3 -39.7 / -32.4 dBc at 8 / 16 dB GR; was a flat -46), and the
  slow memory adds 0.35 x itself to the target (the ~0.7 dB creep over 5 s). Statics, timing and the speed laws
  must be fitted together (`joint`): the speeds move the steady state. Heavy-reduction cases = OPTO_RIPPLE
  (kind 5, run at Gain 5.5 like the probe). Attack 63 % 10 / 11 / 12 ms (CLA 10 / 12 / 13).
- Opto 2A joint refit (2026-11-30, `opto_fit opto_targets.bin 2a joint`, `fit_opto2a_joint.*`): the 2A now uses the 3A's
  light-dependent cell speeds too (releaseCurve 0.62, memoryAdd 0.78; attackCurve 0). Static 0.80 -> 0.55, Hi Freq
  0.88 -> 0.86, timing 0.30 -> 0.23 dB rms; unseen takes PR 60 / 80 / Limit 0.22-0.37 / 0.24-0.38 / 0.30-0.55 dB
  (were 0.35-0.50 / 0.42-0.58 / 0.48-0.75).
- dbx-160 (`aufx,VN5S,ksWV`, VCA 160, 2026-11-27): Threshold in volts (0.1 V = 1 dB at -39.6 dBFS RMS,
  ~10 dB per half decade), Compression dial = 3.8 / 8.3 / 15:1 at 4 / 10 / 40, hard knee, +0.31 dB gain.
  Detector = one true-RMS pole of 36 ms (attack 19.5 / 7.5 / 3.5 ms to 63 % at 10 / 20 / 30 dB over,
  ~90 dB/s release, 100 Hz H3 -47.5 dBc ripple); H2 -69.5 / H3 -78 dBc after the VCA, before Output
  (fitted in Python, constants in the module). Voxalist keeps true dBFS threshold / true ratios.
- SSLComp (`aufx,SLCS,ksWV`, Bus Comp, `bus_fit`): Thresh knob tapered (-15 / 0 / +15 = 1 dB at -46.8 /
  -27.3 / -9.4 dBFS RMS); Voxalist's Threshold = the sine peak where 4:1 reaches 1 dB (Thresh 0 = -24.33).
  Per-ratio curves (2:1 starts ~15 dB early and steepens, 10:1 near hard), reduction stops when the
  input peaks at 0 dBFS. Timing behaves like an RC: attack charges only while the target is above the
  reduction, release always discharges (tau ~0.085 / 0.116 / 0.264 / 0.569 s for the 0.1 / 0.3 / 0.6 / 1.2 s
  switch), so a held tone settles at target x release / (attack + release): 30 ms attack holds ~40 % less,
  longer releases hold more, exactly as SSLComp does. Auto = two capacitors in series (fast discharges into a
  slow one that charges while loud). Square reads ~1.5 dB hotter than a sine; the rectifier reads true peak.
  Each ratio has its own knee position (10:1 sits ~3.6 dB above 4:1, then a straight 0.92 dB per dB, near-hard) and
  its own charge speed: SSLComp's held reduction with a slow attack grows with the ratio (30 vs 1 ms attack keeps 54 /
  64 / 78 % at 2:1 / 4:1 / 10:1), i.e. the timing cap charges ~1.4x slower at 2:1 and ~3x faster at 10:1 than at 4:1
  (`ratioAttackScale`). Fit (2026-11-29, `fit_bus_rscale.*`, + 10:1 vocal / deep static / hold cases): static 0.16,
  timing 0.08, crest 0.18, vocal 0.12 dB rms; unseen vocal (`check bus_unseen.bin`) medians within 0.25 dB at every
  ratio (10:1 was +1.1..+2.3); ripple H3 still ~4 dB off SSLComp at heavy reduction; 44.1 kHz alias -81 dBc (SSLComp -57).
- Pro-C 2 Clean (`aumf,FC2p,FabF`, Comp, `comp_fit`; Logic's Platinum Digital can't be hosted outside Logic,
  so the closest installed clean digital compressor stands in, same controls, Knee 0..1 = 0..18 dB): ratios
  read ~5 % softer, Attack / Release knobs = ~0.49 x a dB-domain time constant, Auto halves the release after
  short peaks; Pro-C's release slows near the end and a long attack charges less of that tail (modelled as a
  ~6 % slower second stage). Detector on the true peak (sample power aliased: 44.1 kHz -59 dBc; now -80, Pro-C
  -66). The fitter weighs ripple (H3) as its own term. Fit (2026-11-29): static 0.12, tones 0.21, crest 0.33,
  ripple 2.8, vocal 0.23 dB rms; unseen vocal medians 0.12-0.20 dB. Pro-C's release tail grows with how long the
  reduction was held (100 ms after the end, release 50: -0.23 dB after a 30 ms hit, -1.85 after 3 s): a memory
  charges from the held reduction in ~0.64 s (slower under a long attack) and floors a manual release at 45 % of
  itself (`fit_comp_mem.*`, 2026-11-29, burst-length tracks added): 3 s holds now -2.20 / -2.78 dB at 100 ms
  (Pro-C -1.85 / -2.86; was ~0.6-0.8 dB fast), unseen vocal unchanged (`check comp_unseen.bin`, medians <= 0.14 dB).
  Left: after short hits ours releases ~0.2-0.5 dB slower than Pro-C at 100 ms.
- Pro-DS (`aumf,FPSr,FabF`, De-Esser, `ds_fit`, user chose a clone over Voxalist's old level-independent
  sib/vowel detector): Threshold is absolute; the cut = Range x a ramp in dB from ~8 dB under Threshold to
  a fixed top (~-6 dBFS detector), so higher Thresholds ramp steeper; detection band = HP / LP ~36 dB/oct
  (LP matched to analog), a wider band reads lower (~4.8 dB per doubling of its width in octaves);
  detector ~peak (charge instant, ~3 ms hold); Single Vocal = the band against the region below ~0.9 kHz
  (a vowel ~8 dB under the "s" already removes most of the cut), Allround = band only; cut ramps in
  linearly over ~11 ms (with the 10 ms lookahead ~90 % is there at the onset), ~7 ms release; Split =
  dynamic high shelf at ~0.35 x High-Pass. Fit 0.24 / 0.43 / 0.47 / 0.27 / 0.52 dB rms (static, timing,
  tones, vocal, split); unseen vocal medians within 0.1-0.75 dB, onset leak 0.16 dB (Pro-DS 0.0). The
  renders' last 10 ms are latency padding: fit_common skips targets below -100 dB in tracks / vocal.
  2026-11-29 rework (`fit_ds_plan.*`, `ds_data.py`: every "s" event of the takes, 60 s each, VOX_1 + Natal for training,
  Gloria + Dia lahir held out; "s" windows weighted 10x):
  * Pro-DS plans its cut: the deepest cut of the last 10 ms of detection is held, then box-averaged in linear gain
    (~7 ms) with a light smoothing. With Lookahead the detector runs 10 ms ahead (an abrupt "s" ~90 % cut at its start,
    a gradual one met half-way, the cut held to its end); without Lookahead Pro-DS does exactly the same 10 ms later
    (`PRODS0` renders: every point of its onset / release = the Lookahead curve shifted 10 ms), so the planner runs in
    both modes. The old ramp led real "s" onsets by ~5 ms (2-4 dB too much cut in their first 5 ms).
  * Single Vocal masks on level, not voicing (low-band noise masks harder than a harmonic vowel): the cut is scaled
    by 1 - logistic ((vowel - band - centre) / width), vowel = lowpass ~1 kHz, both detectors held ~7 ms
    (`ds_mask_fit.py` ranks candidate bands / holds against Pro-DS's measured masking).
  * Detection band edges are 4th-order (24 dB/oct; Pro-DS starts cutting ~1 octave under its High-Pass), measured with
    tones swept across 7 High-Pass / Low-Pass settings (`ds_data.export_bands`; 5 trained, 2 held out: 0.78 -> 0.52 dB).
  Unseen singers (cut windows, median |d|): Single Vocal 0.10-0.28 dB (was 0.18-0.50), Allround 0.06-0.16 (0.11-0.24),
  Shelf 0.17-0.22 (bias +0.08..+0.13), Lookahead off the same.
- Waves Renaissance DeEsser (`aufx,RDSS,ksWV`, 2026-11-29: the De-Esser's BELL option): its Split processing is either a
  gentle high shelf (FilterType HighPass, like Pro-DS's split) or a dynamic bell (BandPass): an RBJ peaking cut, Q 0.75
  (0.67-0.79, wider when deeper), centred on its Frequency (`Graph` 0..1000 normalised: 0.5 = 3.2 kHz, 0.667 = 4.5 kHz,
  0.8 = 5.8 kHz, 0.9 = 7.1 kHz; set it as "#0.667", its text parsing is broken). Voxalist: WIDE | SHELF | BELL (`dsBand`);
  BELL = that bell at the High-Pass frequency, with Pro-DS's detection and timing.
- fit_common.h: case format + measurements + Nelder-Mead shared by bus_fit, comp_fit, ds_fit and rvox_fit;
  `vocalReport` + each fitter's `check <unseen.bin>` mode (comp_probe `vunseen` / `cunseen` / `dsunseen`: VOX_1 at
  60 s and 100 s, never in training) report median / p95 gain differences on unseen vocal.
- RVox (`aufx,MXVS,ksWV`, Rebirth, rebuilt 2026-11-30 from its own gain read sample by sample: RVox is a pure gain after its
  64-sample latency, 128 at 88.2 / 96 kHz, so y / x is its gain on any signal; `rvexport` writes it every 4th sample as kind 7,
  `rvox_fit` runs the module on 1.0 with x as its key, `rvox_fit <targets> check rvox_unseen.bin` scores Gloria / Dia lahir /
  Natal, `rvstatic` writes `RenaissanceVoxTables.h`). What it is:
  * Peak reader: max (|x|, the two outputs of a 2x polyphase IIR half-band upsampler, one first-order all-pass per branch,
    0.357774 / 0.630372). DC, sines, half-wave pulses and Nyquist of equal peak read alike; hard edges ring ~22 % (squares
    +3.3 dB, random +-1 runs up to +7 dB). Fits 24 such waves within 0.002 dB rms and 8-22 kHz tones within ~0.005 dB except
    one 12 kHz phase (0.26 dB low). The 11-30 "max (peak, 1.28 RMS)" reading was wrong: DC would read +2.15 dB.
  * Static: a measured map (slow DC sweeps, within 0.001 dB of 2 s holds; stairs leave ringing in the memory) of reduction
    below +(-Comp) dB of makeup, Comp in 0.5 dB rows; 0 dBFS always lands on the x 0.99 (-0.087 dB) ceiling.
  * Lookahead: the lowest gain over the next 64 samples, then moving averages of 38 and 27 samples in LINEAR gain (a
    trapezoid kernel: identical shape at every level and Comp), so the cut is complete as a peak arrives and lets go over the
    64 samples after it.
  * ARC, in linear reduction u = 1 - gain between the hold and the kernel: a memory charges toward the held u in 0.25 s and
    releases in 0.5 s (after any hit of 0.4-2 s the tail is exactly e^(-2t)); a fast stage jumps to the held u and releases
    toward max (u, memory) with tau = 0.51 s x (memory / fast)^6.94 x memory^3.89, so short hits and light reduction let go
    at once and deep, long ones hold (~20 ms flat after 1 s at 9 dB, more at 18 dB).
  * Gate: gain = min (1, envelope / Gate); the envelope jumps to the peak and falls toward the signal with a 0.13 s one-pole
    (linear), so the apparent ~0.3 s hold is just that fall (300 / 312 / 345 ms over -80 / -60 / -50 dBFS floors); the gate's
    gain rides the same lookahead kernel (open as the word arrives).
  Fit (`fit_rvox.*`): DC bursts 5 ms-2 s at Comp -6 / -18 / -30 and hard steps / squares within 0.000-0.003 dB median per
  sample; pitch-pulse trains 0.001-0.056; training vocal Comp -6..-36 0.002-0.035 (p95 <= 0.22); unseen takes Comp -10 / -18 /
  -30 0.005-0.034 dB median over 10 ms windows (was 0.15-0.95); the same at 44.1 and 96 kHz and stereo-linked.
- Vocal Rider (`aufx,RDRS,ksWV`, Rider, `rider_fit`, 2026-11-27; its Idle text parser reads "0" as the bottom, so Idle is set
  normalised: +-11.5 = 0..1). Static law (exact on 1 kHz sines): fader gain = the linear average of the Range Min gain and X,
  X^2 = (2.19 P_target + 0.41 P_level) / (P_level + P_floor -44.6 dBFS), clamped Min..Max; Range Max is only the clamp.
  Dynamics: X^2's numerator uses a slow level and its denominator a fast one, so onsets duck to X^2 = k P_target / P_fast
  and recover at ~7.6 dB/s (in X), drops overshoot up then settle. Detector weighting = low shelf 103 Hz -17.4 dB + a
  gentle top tilt (-3 dB at 9 kHz). Voice: the short level must sit within ~14 dB (+ Vocal Sensitivity) of the fast level
  and above a soft floor (~-59 dBFS at Sens 0, ~1.25 dB per dB of Sens); without voice the level estimate decays ~1.7 dB/s
  and after ~0.2-0.5 s the fader slews to Idle = a position in the range (0 = middle). Attack Slow / Fast = fast-level attack
  in dB ~48 / ~4 ms (+ hold / release). Fit: all 0.80, vocal 0.58 dB rms (10 ms windows); unseen VOX_1 medians 0.25-0.54 dB.
  Music Sensitivity (`rider_key.py`, 2026-11-29, through `host/KeyHost`: the TimeFX host plus `--key`, since Vocal
  Rider's AU has a 2-channel Side-Chain bus): Off, then -12..+12. The key, weighted like the vocal (100 Hz -8.8 dB,
  50 Hz -14, 8 kHz -3.4 re 1 kHz), read peak-ish (rises in ~0.25 s twice, falls ~2.6 s), raises the Target as a power
  sum: P_target + 0.188 x 10^(Music / 10) x P_music, relative to the Target (music 11 dB over it at 0 dB = +3 dB of
  fader). Silence on the key = Off. Rider matches it within 0.06 dB on pink keys; sine keys read ~1 dB hot.
  Voxalist's Rider takes the EXT sidechain key (vx_render keyfile=).
