# Voxalist — Vocal Suite Chain Plugin Research

Research date: 2026-11-25
Scope: DSP topologies, vocal-specific acoustic requirements, gain-staging contract, and code reuse audit from `Threadline/` for a dedicated vocal channel-strip / suite plugin (`voxalist`).

Requested modules:
1. **Graphic EQ**
2. **Compressors (FET, Opto, VCA)**
3. **De-Esser**
4. **Saturation**
5. **Tone Shaper**

---

## 1. Threadline Codebase Audit & Reusability Matrix

`Threadline/Source/DSP/` already contains production-tested, allocation-free JUCE 9.0.1 implementations for several core building blocks. However, `Threadline` is calibrated and voiced around electric guitar Hi-Z DI signals (`+12.25 dBu = 0 dBFS`, `4.49073 V` peak in `GuitarSignalLevel.h`) and mono-input amp/stomp assumptions.

| Voxalist Module | Closest `Threadline` Source | Reuse Verdict | Required Vocal Adaptations |
| :--- | :--- | :--- | :--- |
| **Chain Runner & Node Lifecycle** | `PedalNode.h`, `PedalChainRunner.h` | **Adapt architecture** | Keep lock-free SpinLock order handoff, click-free bypass crossfades, atomic `in`/`out`/`gr` meters, and 12 ms silent oversampling transitions. Strip guitar-specific `NamNode`, `Transpose`, `PickupSource`, and Cab routers. Support mono-in/mono-out and stereo-in/stereo-out (stereo-linked detectors). |
| **Graphic EQ** | `GraphicEQModule.h` (`BoostCutBandPass`) | **High reuse (core math)** | Reuse the closed-form delay-free gyrator boost/cut topology (`H_cut = 1 / H_boost`). Re-center bands for full-range vocals (add 31.5 Hz or vocal-spaced centers), widen/tune Q or add API-560-style proportional Q, and upgrade the 12 dB/oct HPF to a vocal plosive/rumble 18 or 24 dB/oct filter (20–250 Hz). |
| **FET Compressor** | `WarplineModule.h` & `FetCompressorModule.h` | **High reuse** | `WarplineModule` already models a 4-stage 1176 (input iron, FET `Rds` divider + within-cycle H2/H3 modulation, 1-sample causal feedback peak detector, 4/8/12/20/All-buttons, dual release, Class-A + push-pull out). Add a **Sidechain HPF (60–200 Hz)** so vocal plosives (`p`/`b`) do not slam gain reduction, add **Parallel Mix**, and optionally expose Rev A ("Bluey" mid bite) vs Rev E ("LN" clean) preamp bias. |
| **Opto Compressor** | `LevelerModule.h` | **High reuse** | `LevelerModule` models an LA-2A T4B feedback cell (20 ms EL glow, coupled FAST 10 ms / SLOW 0.5–5 s memory release, Compress/Limit knees, 12AX7 + 12BH7 + iron). Add the hardware **R37 HF Emphasis** sidechain tilt so upper-mid/sibilant peaks duck smoothly without dulling quiet phrases, plus an optional **LA-3A solid-state** fast-opto voicing. |
| **VCA Compressor** | `EasyCompModule.h` & `StompCompressorModules.h` (`Cs3Circuit`) | **Partial reuse (math primitives)** | `Cs3Circuit` is a guitar stomp sustainer; `EasyCompModule` models a dbx 163X Hi-Z half-rack unit (`+21.3 dB` guitar preamp baked into threshold). Reuse `EasyCompModule`'s exact Lambert-W diode knee (`wOfExp`) and log-domain true-RMS detector math to build a studio **dbx 160A / SSL Channel VCA** with explicit Threshold, Ratio, Attack/Release (or Auto), Hard/OverEasy knee switch, and sidechain HPF. |
| **De-Esser** | *None* (`NoiseGateModule.h` & `LowDynamicModule.h` only share envelope idioms) | **New module required** | Build a vocal-dedicated **dbx 902-style Relative-Threshold Differential RMS** detector driving either a phase-compensated **Linkwitz-Riley 4th-order (LR4) split-band** high path or a **Dynamic TPT Bell Notch** (3–12 kHz) with a `Listen` (solo sibilance) toggle. |
| **Saturation** | `DeskModule.h`, `ChannelEQModule.h` (`classAStage`), `TapeModule.h`, `Antialiasing.h` | **High reuse (3 distinct engines)** | Unify three proven nonlinear mechanisms under one vocal-calibrated Saturation module: **Tube** (cathode-biased triode asymmetric $H_2$), **Transformer/Console** (`ChannelEQModule::classAStage` Marinair 20 Hz flux $u^4/u^5$ + BA283 rail), and **Tape** (`TapeModule` adapted to 30 ips AES 17.5 µs vocal pre/de-emphasis), with small-signal slope normalization (`DeskModule` rule) and sibilance-safe pre-filtering. |
| **Tone Shaper** | `TonesModule.h`, `WeftlineModule.h`, `ChannelEQModule.h` | **Medium reuse** | `TonesModule` is a guitar-voiced 4-knob EQ (140 / 750 / 2.2k / 3.8k Hz). Replace guitar centers with vocal macro sculpting: **Weight** (Pultec-style resonant low shelf/dip around 80–120 Hz), **Body/Mud** (250–400 Hz tilt/bell), **Presence** (2.5–4.5 kHz proportional-Q bell), and **Air** (10 / 20 / 40 kHz Nyquist-decramped Mäag-style boost shelf). |

---

## 2. Calibration & Signal-Level Contract (`VoxalistSignalLevel.h`)

### Why `GuitarSignalLevel.h` Must Not Be Copied Verbatim
`Threadline` maps `1.0` digital full scale (`0 dBFS`) to a Focusrite Scarlett Hi-Z instrument input at minimum gain (`+12.25 dBu = 3.175 V RMS = 4.49073 V peak`), expecting raw passive pickups hovering around `-24` to `-12 dBFS` peak (`100–300 mV RMS`).

Recorded vocal tracks in a DAW sit much hotter and follow studio line/converter calibration:
- **Nominal vocal tracking level:** `-18 dBFS RMS` (`= +4 dBu = 1.228 V RMS = 1.736 V peak`), with raw peaks routinely hitting `-10` to `-3 dBFS`.
- **0 dBFS converter reference (`+22 dBu` studio standard):** `9.75 V RMS = 13.79 V peak` (or `+18 dBu` consumer/prosumer = `6.16 V RMS`).
- If `Threadline`'s thresholds or saturation rails are dropped directly onto a `-14 dBFS RMS` vocal without recalibration, tube/transformer stages calibrated for `100 mV` guitar DIs will clip continuously and compressor thresholds will sit 10–15 dB too low.

### Proposed Voxalist Level Invariants
1. **Standard `-18 dBFS = 0 VU (+4 dBu)` internal reference:** All nonlinear saturation headroom, transformer flux full-scale constants, and default compressor thresholds anchor to `-18 dBFS RMS` nominal vocal input.
2. **Preserve `Threadline` Rule 2 & Rule 5 (No hidden AGC; loudness-neutral defaults):**
   - Never auto-normalize live vocal input or add hidden signal-following gain riders unless explicitly inside a dedicated dynamics module.
   - Engaging Saturation, Tone Shaper (at noon), Graphic EQ (at 0 dB), or De-Esser (below sibilance ratio) must produce **0.0 dB small-signal level jump** ("louder reads as better" trap documented in `DeskModule.h`).
3. **Input Trim vs Stage Drive separation:** Global Input Trim adjusts level entering the whole strip (with a visual `-18 dBFS` "Sweet Spot" meter zone, informational only), while module `Drive` / `Input` controls act inside their respective circuits.

---

## 3. Signal Chain & Routing Architecture

### Recommended Default Vocal Strip Order
Studio vocal mixing chains follow a well-established acoustic sequence, though making the 6 modules drag-reorderable via `PedalChainRunner`'s lock-free node array gives full flexibility at near-zero architectural cost:

```text
[Input Trim + Plosive HPF]
          │
          ▼
  1. [Tone Shaper]        <-- Broad subtractive mud cleanup & musical tilt before dynamics
          │                   (or place at end for post-comp Air Band sheen)
          ▼
  2. [De-Esser]           <-- Catch raw sibilant spikes before they trigger compressors
          │                   or intermodulate ("ess-splatter") in Saturation
          ▼
  3. [Compressors]        <-- FET / Opto / VCA (Single selectable or Dual Serial: FET -> Opto)
          │
          ▼
  4. [Saturation]         <-- Harmonic density (Tube / Iron / 30ips Tape) on controlled peaks
          │
          ▼
  5. [Graphic EQ]         <-- Final surgical mix-fit & room/resonance cuts + LPF/HPF
          │
          ▼
[Output Trim + Safety Brickwall Ceiling / LUFS & Peak Metering]
```

### Dual-Stage Vocal Compression Consideration
In professional vocal chains, **FET + Opto in series** (`1176 -> LA-2A`) is the single most common studio technique:
1. **Stage A (FET / VCA):** Fast attack/release shaving only `2–4 dB` off transient consonant/belt spikes so the leveler downstream isn't tricked by micro-peaks.
2. **Stage B (Opto):** Slow, program-dependent `3–6 dB` phrase leveling and tube/transformer glue.

**Architectural recommendation:** Allow either **two compressor slots** (`Comp A` + `Comp B`, each selectable between FET / Opto / VCA) or a single Compressor module with a **Dual/Serial mode** (`FET -> Opto`, `VCA -> Opto`). Because `WarplineModule`, `LevelerModule`, and `EasyCompModule` are lightweight scalar C++ engines (no heavy nodal matrix loops like `Cs2Circuit`), running two compressors simultaneously costs `< 0.5%` CPU at 48 kHz.

---

## 4. Deep-Dive Module Specifications

### 4.1 Graphic EQ
**Reference baseline:** `Threadline/Source/DSP/GraphicEQModule.h` (`GraphicEQModule` + `BoostCutBandPass`).

#### Why `Threadline`'s Gyrator Solver Is Ideal Here
Standard cascaded biquad graphic EQs suffer from severe inter-band centre drift when adjacent bands are boosted or cut, while naive parallel forward-summing EQs fail asymmetrically on cuts (measured in `GraphicEQModule.h`: `-31.2 dB` instead of `-12 dB` at 1 kHz when all bands cut). `GraphicEQModule` solves the exact delay-free feedback equation of an analog gyrator graphic EQ:
$$y[n] = \frac{x[n] + \sum_{i \in \text{boost}} (g_i - 1)\,\text{BP}_i(x[n])}{1 + \sum_{j \in \text{cut}} (g_j^{-1} - 1)\,\text{BP}_j(y[n])}$$
By exposing the TDF2 biquad's known state $s_1$ (`out = b0 * in + s1`), the implicit cut loop resolves in closed form with **one division per sample**, exact boost/cut reciprocity ($H_{\text{cut}} = 1 / H_{\text{boost}}$), bit-identical bypass when all sliders are `0 dB`, and warm filter state across zero-crossings.

#### Vocal-Specific Upgrades
1. **Vocal Frequency Centers (10-Band):**
   `Threadline` drops `31.5 Hz` because guitar has nothing below `62.5 Hz`. Vocals recorded on large-diaphragm condensers carry plosive/stand sub-energy at `31.5 Hz` and distinct vocal formants above `1 kHz`. Two strong layouts:
   - **Classic ISO / API-560 10-Band:** `31.5, 63, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz` ($\pm 12\text{ dB}$).
   - **Vocal-Formant 10-Band:** `50 (Rumble), 100 (Chest), 200 (Warmth), 350 (Box/Mud), 700 (Honk/Nasal), 1.4k (Vowel), 2.8k (Bite), 5k (Presence), 8k (Sibilance), 14k (Air)` — gives finer resolution in the `200 Hz – 8 kHz` vocal intelligibility zone where octave ISO spacing (`250 -> 500 -> 1k -> 2k -> 4k -> 8k`) can straddle problem resonances.
2. **Proportional-Q vs Constant-Q Option:**
   - Constant $Q = 1.6$ (`GraphicEQModule` default) gives smooth broad strokes.
   - API 560-style **Proportional Q** ($Q$ widening at $\pm 1\text{–}3\text{ dB}$ for sweetening and narrowing toward $Q \approx 2.8$ at $\pm 12\text{ dB}$ for notch cuts, using `MarkVEQModule`'s 32-sample chunked smooth coefficient update) makes surgical nasal/boxy cuts (`350 Hz`, `700 Hz`, `3–4 kHz`) much cleaner on vocals.
3. **Steeper Vocal HPF:**
   - Upgrade HPF from 12 dB/oct to **18 dB/oct or 24 dB/oct Butterworth** (`20–300 Hz`), clearing mic stand thumps and proximity rumble below `80 Hz` without thinning `110–130 Hz` male chest fundamentals.
4. **Optional Pre/Post RTA Spectrum Overlay:**
   - Light UI-thread FFT analyzer behind the sliders highlighting sibilance (`5–9 kHz`) and mud (`200–400 Hz`) zones.

---

### 4.2 Compressors: FET, Opto, and VCA

#### Shared Vocal Compressor Requirements
- **Internal Sidechain HPF (`Off / 60..250 Hz`, 12 dB/oct):** Essential on vocals so proximity-effect low notes and `p`/`b` plosives don't cause audible pumping on the whole voice. Note: in feedback topologies (`WarplineModule`, `LevelerModule`), the HPF sits on the **detector tap path only**, never in the audio path.
- **Dry/Wet Parallel Mix (`0–100%`):** Zero-latency phase-coherent parallel compression (especially lethal with FET All-Buttons on rock/pop vocals).
- **Double-precision or smooth envelope ballistics & 20 ms smoothed makeup gain.**

#### Mode 1: FET (`1176` Archetype — Peak Catcher & Attitude)
- **Foundation:** Port and refine `WarplineModule.h`.
- **Circuit traits to keep:**
  - Input transformer LF flux saturation (`120 Hz` corner) + FET `Rds` voltage divider (`kRdsOn` softplus floor at `-38 dB` GR) + standing `kQBiasFloor` + within-cycle $H_2/H_3$ channel modulation (`gainCellProcess`).
  - 1-sample causal feedback peak detector (`20–800 µs` attack, `50–1100 ms` dual-constant release; `7` = fastest or standard intuitive ms labels—decision fork below).
  - Ratio-dependent threshold/knee shift (`4:1`, `8:1`, `12:1`, `20:1`, `All-Buttons` British mode with laggy attack + plateau curve + $4\times$ FET channel modulation).
  - Class-A asymmetric preamp ($H_2 > H_3$) into push-pull output stage and output transformer.
- **Vocal refinement:** Optional **Rev A ("Bluey") vs Rev E ("LN")** switch: Rev A uses a FET preamp stage with higher $H_2$ asymmetry and slight upper-mid forwardness (`1.5–4 kHz` presence push); Rev E is the cleaner Class-A BJT LN revision currently in `WarplineModule`.

#### Mode 2: Opto (`LA-2A / LA-3A` Archetype — Phrase Leveler & Velvet Glue)
- **Foundation:** Port and refine `LevelerModule.h`.
- **Circuit traits to keep:**
  - Feedback T4B electro-optical attenuator: `20 ms` EL panel peak-hold glow (`glowDecay`) feeding coupled `FAST` (`10 ms` attack / `25–60 ms` initial release) and `SLOW` (`1.5 s` charge toward `0.5 * FAST`, `0.5–5.0 s` memory-scaled phosphorescent release).
  - `Compress` (`~3:1`, wide `14 dB` soft knee) vs `Limit` (`~12:1`, tighter `5 dB` knee).
  - Single-ended `12AX7` ($H_2$ warmth) + `12BH7` cathode follower + HA-100X/UTC A-24 input/output iron (`< 0.35% THD`).
- **Vocal refinements:**
  1. **Emphasis (`R37` Sidechain Pre-Emphasis):** On a real LA-2A, trimmer `R37` rolls off low/mid energy feeding the T4 electroluminescent panel (6 dB/oct shelf rising above `1–2 kHz`). Exposing `Emphasis` (`Flat` to `HF Focus`) turns the Opto compressor into a frequency-conscious vocal leveler that clamps down slightly harder when a singer belts shrill upper-mids (`2–6 kHz`) while floating gently over warm chest notes.
  2. **Tube (2A) vs Solid-State (3A) Voicing:** Toggle between the warm `12AX7` tube output stage (`LA-2A`, slower lush ballad glue) and a tighter Class-AB solid-state autoformer stage with slightly brisker T4 attack (`LA-3A`, classic rock/pop vocal forwardness).

#### Mode 3: VCA (`dbx 160A / SSL 4K Channel` Archetype — Clean Pocket & Punch)
- **Foundation:** Build `VcaCompressorModule.h` using `EasyCompModule.h`'s true-RMS log detector and exact Lambert-W `wOfExp` OverEasy diode-knee solver, stripped of the 163X guitar Hi-Z preamp constraints.
- **Topology:**
  - **Feed-forward True-RMS Detector:** Unlike feedback FET/Opto, feed-forward RMS measures vocal *power* ($x^2$ integrated in the log/mean-square domain) rather than raw waveform spikes, locking rap, R&B, and modern pop vocals into a rock-solid mix pocket without transient chattering.
  - **Dual-Rate Miller Timing Network (from `EasyCompModule`):** Suppresses LF ripple distortion on low male vocals $5.7\times$ harder during steady vowels while releasing at full `125 dB/s` once dynamics swing past $\pm 0.4\text{ dB}$.
  - **Controls:** `Threshold` (`-48` to `0 dBFS`), `Ratio` (`1.5:1` to `20:1`), `Attack` (`0.5–50 ms` or `Auto`), `Release` (`30–1000 ms` or `Auto` program-dependent), `Knee` switch (**Hard** dbx-160 punch vs **OverEasy** progressive Lambert-W soft knee), and `Makeup`.
  - **Clean VCA Audio Path:** Model a trimmed THAT2180 / Blackmer VCA cell (`< 0.05%` THD) so VCA serves as the pristine, transparent modern counterpoint to colored FET and Opto.

---

### 4.3 De-Esser (New DSP Module)

#### Why Fixed-Threshold De-Essers Struggle on Vocals
A conventional sidechain-bandpass compressor triggers whenever HF energy crosses a static `-24 dBFS` threshold. On a dynamic vocal performance:
- Soft/whispered verses have loud relative `"s"` sounds at `-28 dBFS` that **slip under the threshold untouched**.
- Belted choruses push open vowel harmonics (`"ee"`, `"ay"`) above `-18 dBFS`, causing the de-esser to **false-trigger and lisp**.

#### Recommended Architecture: dbx 902 Relative-Threshold Differential RMS
Instead of comparing HF energy against a fixed dBFS ceiling, compute two short-window (`~3–5 ms`) RMS envelopes:
1. $E_{\text{sib}}[n]$: RMS energy of the sibilance-isolated sidechain filter (`fc` tunable `2.5 kHz – 12 kHz`, bandpass or 12 dB/oct HPF).
2. $E_{\text{ref}}[n]$: RMS energy of the broad/vowel band (either full-band input or the complementary low-band below `fc`).

Convert their ratio to dB (equivalent to subtracting log-mean-square levels, zero `sqrt` needed!):
$$\Delta_{\text{sib}}[n] = 10 \log_{10}\!\left(\frac{E_{\text{sib}}^2[n] + \epsilon}{E_{\text{ref}}^2[n] + \epsilon}\right)$$
When a vowel plays—even belted at `-2 dBFS`—fundamental and lower-formant energy dominates, so $\Delta_{\text{sib}} < 0\text{ dB}$. When an unvoiced fricative (`s`, `sh`, `ch`, `t`, `z`) occurs—even whispered at `-42 dBFS`—vowel energy vanishes while `5–9 kHz` energy spikes, jumping $\Delta_{\text{sib}}$ by `+10` to `+25 dB`!
- A single `Sensitivity / Threshold` offset sets the $\Delta_{\text{sib}}$ trigger point, and `Range / Max Reduction` (`0–20 dB`) smoothly bounds maximum attenuation via a soft knee so heavy settings never mute consonants completely into a speech impediment.
- **Silence Floor Guard (from `LowDynamicModule.h`):** Gate detection below `-70 dBFS` absolute input so room hiss/breath noise floor between phrases never triggers phantom HF ducking.

#### Two Selectable Audio-Path Suppression Modes
1. **Split-Band (Smooth / Classic 902):**
   - Split input at `fc` using a **4th-order Linkwitz-Riley (LR4 = two cascaded $Q = 0.7071$ Butterworth biquads per branch)** crossover.
   - Crucial DSP property: In discrete time (using TPT SVF stages as in `WeftlineModule::AnalogStage`), $H_{\text{LP4}}(z) + H_{\text{HP4}}(z) = H_{\text{AP2}}(z)$ sums to **exact 0.00 dB flat magnitude** across all frequencies when gain reduction is `0 dB`, and attenuating $H_{\text{HP4}}$ produces zero comb-filtering notches at the crossover point.
2. **Bell Notch (Surgical / Preserve Air):**
   - Instead of attenuating everything above `fc` (which also ducks `12–20 kHz` breathy "air" during an `"s"`), drive the negative gain (`0` to `-Range dB`) of a single **TPT Peaking Bell** (`Q = 2.0–3.5`) centered at `fc`.
   - Sibilance at `6.5 kHz` is tucked cleanly while `14 kHz` vocal sheen stays completely open.

#### Essential Vocal UX Controls
- `Frequency` (`2.5 kHz – 12 kHz`), `Sensitivity` (differential threshold), `Range` (`0–18 dB` max duck), `Mode` (`Split` vs `Bell`), and **`Listen` button** (momentary or latching solo of the sidechain sibilance detector / removed delta signal so the user can sweep `Frequency` onto the exact harsh whistle in 2 seconds).

---

### 4.4 Saturation (Vocal Harmonic Exciter & Preamp Color)

**Reference baselines:** `DeskModule.h`, `ChannelEQModule.h` (`classAStage`), `TapeModule.h`, `Antialiasing.h`.

#### Vocal Saturation Hazard: "Ess-Splatter" (HF Intermodulation)
Guitar cabs roll off sharply above `5 kHz`, hiding high-frequency intermodulation distortion. Vocals have strong, noisy `5–12 kHz` sibilants and breath transients: pushing raw sibilants into a hard memoryless waveshaper creates ugly, gritty metallic fuzz ("ess-splatter") even at 4x oversampling.

**Solution — Complementary Sibilance De-Emphasis / Pre-Tilt:**
Just as `TapeModule` wraps its magnetic curve in a linear-canceling pre/de-emphasis pair, vocal saturation stages should apply a gentle HF roll-off (`~4.5 kHz` `-4.5 dB` shelf) **before** the nonlinear transfer curve and its exact inverse `+4.5 dB` shelf **after** it (in Tube and Console modes; Tape uses its native 30 ips pre/de-emphasis).
- Small-signal frequency response remains **100% flat**.
- Lower fundamentals and chest/mid formants (`100 Hz – 2.5 kHz`) hit the saturation knee firmly, generating lush audible harmonics ($2f_0, 3f_0$) that help the vocal cut on small speakers, while `7 kHz` `"s"` bursts pass through the linear region cleanly!

#### Three Distinct, Grounded Saturation Flavors
All three normalize their small-signal derivative at `x = 0` to `1.0` (`DeskModule` rule) so turning up `Drive` or `Mix` increases harmonic richness and peak density without a deceptive volume boost:

1. **Tube (Warm Triode — $H_2$ Dominant):**
   - Cathode-biased `12AX7` / `6072A` single-ended triode curve solved around its real quiescent operating point (`PREFERENCES.md` invariant: never zero-centered broken bias), blocking DC via a `5 Hz` coupling pole.
   - Asymmetric soft saturation yields rich **2nd-order even harmonics**, adding "expensive condenser mic" chest thickness and intimacy to thin interfaces/dynamic mics.
2. **Iron / Console (Neve Class-A + Marinair Transformer — Low-Mid Weight):**
   - Directly adapted from `ChannelEQModule::classAStage`: single-rail `+24 V` asymmetric soft clip paired with a leaky voltage-integrator **magnetic core flux** polynomial ($u^4$ even + $u^5$ odd terms).
   - Because core flux is $\Phi \propto \int V\,dt \propto V / f$, harmonic saturation naturally rises below `250 Hz`, giving authoritative low-mid vocal weight while remaining ultra-clean (`< 0.05%` THD) above `1 kHz`.
3. **Tape (30 ips Studio Master — Smooth $H_3$ Transient Polish):**
   - Adapted from `TapeModule`'s Studer A80 transfer curve $u / (1 + |u / k|^{1.5})^{1/1.5}$ (without wow/flutter or cassette lo-fi degradation, which don't belong on a clean modern vocal strip).
   - Uses **30 ips AES (`17.5 µs`)** pre/de-emphasis so hot upper-mid belts gently self-compress into silky **3rd-order odd harmonics** and natural tape sheen.

#### Controls & Antialiasing
- `Type` (`Tube / Iron / Tape`), `Drive` (`0–100%`), `Tone` (subtle harmonic tilt on the wet saturation branch only), `Mix` (`0–100%`).
- Runs inside a `2x` / `4x` linear-phase or minimum-phase oversampling block (matching `Threadline`'s global Tracking/Render quality architecture) or 1st-order ADAA (`Antialiasing.h`) with droop compensation (`StompCompressorModules.h`'s `AdaaDroop`) when zero-latency `1x` tracking is selected.

---

### 4.5 Tone Shaper (Musical Vocal Macro Sculptor)

**Reference baselines:** `TonesModule.h`, `WeftlineModule.h`, `ChannelEQModule.h`.

#### Role Separation: Tone Shaper vs Graphic EQ
To avoid redundancy with the 10-band Graphic EQ, **Tone Shaper** should be fast, effortless, "impossible-to-make-sound-bad" broad-stroke vocal sweetening inspired by the **Mäag EQ4 + Pultec EQP-1A** studio vocal combo—four purposeful macro controls instead of generic parametric bands:

| Control | Acoustic Target | DSP Topology |
| :--- | :--- | :--- |
| **1. Weight (Low)** | `80–120 Hz` chest warmth *without* `250 Hz` boominess | **Pultec-style Coupled Shelf + Dip:** Boosting lifts a broad `90 Hz` low shelf while simultaneously introducing a subtle `-1.5` to `-2.5 dB` complementary resonant dip centered at `240 Hz` (`ChannelEQModule`'s Neve shelf undershoot / Pultec boost+attenuate curve). Cutting cleanly attenuates proximity boom. |
| **2. Body / Mud** | `280–380 Hz` vocal boxiness vs fullness | Broad asymmetric bell (`Q = 0.7` on boost for fullness on thin voices; `Q = 1.3` proportional narrowing on cut to scoop room/cardioid proximity mud). |
| **3. Presence** | `2.8–4.5 kHz` lyric articulation & mix cut | Proportional-Q gyrator bell (`WeftlineModule::proportionalQ` / API 550B `3.2 kHz` sweet spot) — gentle `+2 dB` lifts wide and musical; cuts narrow onto harsh `3.5 kHz` ear-fatigue resonances. |
| **4. Air** | `10 / 20 / 40 kHz` silky "open" top sheen | **Decramped Mäag-style Air Shelf:** Boost-only (or asymmetric `-6 / +12 dB`) ultra-high shelf with a `10k / 20k / 40k Hz` selector. |

#### Critical DSP Detail for the `20 kHz / 40 kHz` Air Band at `44.1 / 48 kHz`
A standard RBJ bilinear-transform high shelf (`juce::dsp::IIR::ArrayCoefficients::makeHighShelf`) maps $f_{\text{Nyquist}} \to \infty$, forcing the shelf's slope to cramp and hit asymptote before `22.05 / 24 kHz`—and cannot place a corner at `40 kHz` at all!
On a real analog Mäag EQ4, selecting `40 kHz` places the analog RC corner well above Nyquist so only its gentle, phase-minimal lower skirt (`+1` to `+4 dB` smooth rise from `2 kHz` to `20 kHz`) lifts the audible band without spiking `6–8 kHz` sibilance.

**Two clean ways to realize a true 40 kHz Air Band at 44.1/48 kHz:**
1. **Matched Analog Magnitude/Phase Design (Zero Latency, `1x`):** Use Vicanek / Orfanidis matched-Z 1st/2nd-order shelf formulas (the same principle `ChannelEQModule::firstOrderLowPass(44650.0)` already uses in `Threadline` to match a `44.65 kHz` analog pole at `48 kHz`!) matching the exact analog $H_a(j\omega)$ magnitude at 3–4 anchor frequencies (`1 kHz`, `5 kHz`, `12 kHz`, `18 kHz`).
2. **Run inside `2x`/`4x` Oversampling:** At `96 / 192 kHz` internal rate, Nyquist is `48 / 96 kHz`, so a TPT SVF shelf at `20 kHz` or `40 kHz` is natively below Nyquist with zero cramping.
*(Method 1 works identically at `1x`, `2x`, and `4x` with zero latency and tiny CPU cost—strongly recommended.)*

---

## 5. Engineering Standards & Verification Plan (Inherited from `Threadline` & `AGENTS.md`)

When implementation begins in `voxalist/`, carry forward all proven project rules:
1. **Code Style (`Threadline/PREFERENCES.md`):** 4-space indent, Allman braces, space before `(` on calls/declarations (`prepare (spec)`), braces on all `if`/`for`, `camelCase` everywhere (including `static constexpr`), `const auto` locals, provenance comments on every physical/circuit constant.
2. **No Obsolete Shims (`AGENTS.md`):** While `voxalist` is in active development, delete superseded parameters/dead code outright rather than keeping backward-compatibility shims.
3. **Button Focus Rule (`AGENTS.md`):** Mouse clicks on any button (bypass, compressor mode, de-esser `Listen`, oversampling, preset nav) must never acquire/retain keyboard focus or leave a focus outline after mouse release, while preserving Tab/keyboard focus accessibility.
4. **Sequential Build Order:** `Voxalist_Standalone` $\to$ `Voxalist_VST3` $\to$ `Voxalist_AU`.
5. **Real-Time & Numerical Verification Targets (`Tests/` / `*Validation.cpp`):**
   - `RealtimeAllocationValidation`: Zero heap allocations in `processBlock` across automation and module reordering (`RealtimeAllocationSpy.c`).
   - `GraphicEQValidation`: Boost/cut reciprocity ($H(+g) \cdot H(-g) = 1.0 \pm 0.05\text{ dB}$), flat `0 dB` bit-transparency, automation ramp smoothness at `44.1 / 48 / 96 / 192 kHz`.
   - `DeEsserValidation`: Verify differential RMS level-invariance — identical `"s"`-to-vowel recording attenuated by the same $\pm 0.3\text{ dB}$ whether fed at `-36 dBFS` (whisper) or `-6 dBFS` (belt), and `< 0.2 dB` vowel ducking on pure sustained vowels.
   - `CompressorValidation`: Verify FET microsecond transient catch + All-buttons ratio curve, Opto two-stage memory release + `R37` HF emphasis response, VCA RMS pocket + Lambert-W OverEasy knee continuity, and sidechain HPF plosive immunity (`80 Hz` burst + `1 kHz` tone).
   - `SaturationValidation`: Verify small-signal `1.0` unity gain across `Drive` `0..100%`, harmonic profile ($H_2 > H_3$ on Tube, LF-weighted THD on Iron, $H_3$ dominant on 30 ips Tape), alias sentinel `< -90 dBc`, and reduced HF intermodulation on `7 kHz + 8.3 kHz` two-tone sibilance test.
   - `ToneShaperValidation`: Verify `20 kHz` and `40 kHz` Air Band smooth skirt accuracy at `44.1 / 48 kHz` against `192 kHz` analog prototype within `0.25 dB` up to `18 kHz`.

---

## 6. Open Design Forks Before Scaffolding `voxalist/`

1. **Compressor Slot Architecture:**
   - **Option A (Dual Serial Slots):** Two independent dynamics slots (`Comp 1` + `Comp 2`, each selectable FET / Opto / VCA) so users can run classic `FET -> Opto` vocal chains natively inside one plugin instance.
   - **Option B (Single Slot + Mode Switch):** One compressor module switching between `FET`, `Opto`, and `VCA` (simpler 6-tile strip UI; users stack a second instance if they want serial compression).
2. **Chain Layout & UI Paradigm:**
   - **Option A (Horizontal Rack / Channel Strip):** All 6 modules visible side-by-side at once (SSL / Scheps Omni / Kuassa rack style) with drag-to-reorder columns and unified input/output/GR metering.
   - **Option B (Threadline Tile Board):** Reuse `Threadline`'s Size A/B/C pastel-enclosure card system and header strip.
3. **Graphic EQ Band Centers:**
   - **Option A (10-Band Vocal-Formant Spaced):** `50, 100, 200, 350, 700, 1.4k, 2.8k, 5k, 8k, 14k Hz` (extra density in the `200 Hz – 8 kHz` vocal mud/nasal/sibilance band).
   - **Option B (10-Band Classic ISO / API-560):** `31.5, 63, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz`.


---

## 7. Logic Pro Compressor Audit + LA-3A & Hardware-Authentic Control Mapping

All 7 compressor circuits found in Apple Logic Pro's flagship `Compressor`—plus the standalone UREI `LA-3A` solid-state optical leveler—are now implemented as distinct, circuit-specific blocks in `Voxalist`, exposing the **exact front-panel parameters of each real hardware unit**:

| Voxalist Name | Logic Pro Equivalent | Real Hardware Reference | Exact Hardware Controls Exposed |
| :--- | :--- | :--- | :--- |
| **`Plat Comp`** | *Platinum Digital* | Original Apple/Emagic transparent digital design | `Threshold` (`-50..0 dB`), `Ratio` (`1..30:1`), `Knee` (`0..1`), `Attack` (`0..200 ms`), `Release` (`5..2500 ms`), `Auto` switch, `Make Up` (`-20..+20 dB`) |
| **`Red VCA`** | *Studio VCA* | **Focusrite Red 3** (Dual-VCA + Lundahl iron) | `Threshold` (`-44..0 dB`), continuous `Ratio` (`1.5..10:1`), `Attack` (`0.1..50 ms`), `Release` (`0.1..4.0 s`), `Make-Up` (`0..+20 dB`) |
| **`160 VCA`** | *Classic VCA* | **dbx 160 / 160A** (Program-dependent Blackmer RMS VCA) | `Threshold` (`-48..0 dB`), `Compression` (`1..20:1`), `Output Gain` (`-20..+20 dB`), `OverEasy` switch *(no manual Attack/Release knobs, matching the real 160)* |
| **`Bus VCA`** | *Vintage VCA* | **SSL 4000 G-Series Bus Compressor** | `Threshold` (`-36..+4 dB`), stepped `Attack` (`0.1, 0.3, 1, 3, 10, 30 ms`), stepped `Release` (`0.1, 0.3, 0.6, 1.2 s, Auto`), stepped `Ratio` (`2:1, 4:1, 10:1`), `Make-Up` (`0..+20 dB`) |
| **`Black FET`** | *Studio FET* | **UREI 1176LN Rev E (Blackface)** (Class-A output + iron) | `Input` (`-24..+24 dB`), `Output` (`-24..+24 dB`), `Attack` (`1..7`, `7` fastest), `Release` (`1..7`, `7` fastest), `Ratio` (`4:1, 8:1, 12:1, 20:1, ALL`) |
| **`Silver FET`** | *Vintage FET* | **UREI 1176 Rev F/G (Silverface)** (Class-AB push-pull + HF detector) | `Input` (`-24..+24 dB`), `Output` (`-24..+24 dB`), `Attack` (`1..7`, `7` fastest), `Release` (`1..7`, `7` fastest), `Ratio` (`4:1, 8:1, 12:1, 20:1, ALL`) |
| **`2A Opto`** | *Vintage Opto* | **Teletronix LA-2A** (T4B + `12AX7`/`12BH7` tube stage) | `Gain` (`0..100` dial), `Peak Reduction` (`0..100` dial), `Limit` (`Compress / Limit` toggle), `R37` (`0..100` HF sidechain trimmer) |
| **`3A Opto`** | *(Added)* | **UREI LA-3A** (Fast solid-state T4B + `LO-1173` autoformer) | `Gain` (`0..100` dial), `Peak Reduction` (`0..100` dial), `Limit` (`Compress / Limit` toggle), `HF Contour` (`0..100` rear HF trimmer) |
