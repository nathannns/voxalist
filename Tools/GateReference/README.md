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

Results at fit time (2026-11-26): sine open/close points within 0.6 dB in all three styles; static
curve within 0.3 dB; sidechain HPF exact; attack/release mostly within 1-2 dB. On real takes the
median |Pro-G - Voxalist| gain is 0-0.7 dB while gating. Known gaps: Classic with Hold 100 starts
releasing ~25 ms late; deep-Range (>40 dB) tails within 2-6 dB.
