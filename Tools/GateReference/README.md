# Gate reference kit (FabFilter Pro-G, black box)

The Noise Gate's constants in `Source/DSP/NoiseGateModule.h` were fitted against FabFilter Pro-G
(installed AU `aumf,FPGr,FabF`) by rendering identical stimuli through both and comparing gain
curves. Only rendered audio is used: no decompiling. Pro-G's manual ships offline inside its bundle
(`FabFilter Pro-G.vst3/Contents/Resources/Html`), because fabfilter.com blocks automated fetches.

- `gate_render.cpp`: offline NoiseGateModule (`gate_render in.wav out.wav style=2 thr=-40 la=1 ...`),
  with the rack slot's fixed 10 ms lookahead delay emulated.
- `build.sh`: builds it into `build/GateReference/` (needs the VoxalistValidation target built).
- `prog_probe.py`: the tests, the same for both targets. Pro-G renders go through Threadline's
  `Tools/TimeFX` host (`kit.render`; set `TIMEFX_DIR` if it moves). The host doesn't engage
  Pro-G's lookahead (latency reads 0), so lookahead is checked by VoxalistValidation instead.

```
./build.sh
TARGET=PG python3 prog_probe.py detector weighting static attack release hpf > pg.txt
TARGET=VX python3 prog_probe.py detector weighting static attack release hpf > vx.txt
HISS=-95 TARGET=PG python3 prog_probe.py realvocal; HISS=-95 TARGET=VX python3 prog_probe.py realvocal
HISS=-95 python3 prog_probe.py compare      # TAKES=a.wav:b.wav to use other vocal takes
```

2026-11-26 fit (windowed levels, sines): superseded by the per-sample refit below.

## Per-sample refit (fit/, 2026-12-01)

Pro-G is a pure gain at zero latency (Lookahead off), so `y / x` is its gain every sample. A
stereo quadrature tone (L = sin, R = cos) or a DC probe on the other channel reads it with no gaps.
What that showed (all in `NoiseGateModule.h`'s header comment): the detector is peak (DC = sine =
square = pulse); the closed-state law has a per-style offset (Classic 8, Clean 4.4, Vocal 0 dB);
Classic holds its dB gain state +8 dB above unity, attack = Attack / ln 10, release ~ Release / ln 10
+ 10 ms then a ~43 ms release-only smoother, effective Hold ~ 0.51 x Hold - 2 ms; Classic's Knee
steepens the slope by 1 + Knee (Ratio - 1) / 150 (exact); Clean / Vocal fade into a soft floor;
Vocal's attack slows with the level of the HF band it adds to the side chain (breaths fade in).

```
cd fit
clang++ -O3 -shared -fPIC -o libgsim.dylib gsim.cpp          # the parametric model (mirrors the module)
python3 collect.py Classic; python3 collect2.py Classic        # Pro-G traces per style (also Clean, Vocal):
python3 collect_atk.py Classic; python3 collect_atk2.py Vocal   #   steps, release / hold / detector grids,
python3 collect_mono.py Vocal; python3 collect_vox.py          #   smooth + HF onsets, real takes (.npy, ignored)
VOX=1 VOXALL=1 VW=4 python3 fitstyle.py Vocal detTau,hyst,...   # least squares -> p_<style>.json
python3 gen.py                                                 # writes the Voicing table into the module
../build.sh && python3 nulltest.py Vocal                       # module vs model (<= -80 dB)
python3 voxeval.py [--vx]                                      # real takes: |Pro-G - model| median / p90
```
