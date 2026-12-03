"""Black-box comparison of FabFilter Pro-Q 4's automatic dynamic band (installed AU aumf,FQ4p,FabF) with
Voxalist's DynamicEQModule (build/DynEqReference/deq_render). Same stimuli through both; prints both.
Usage: python3 deq_probe.py [static] [timing] [vocal]      (see README.md)"""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.environ.get("TIMEFX_DIR", os.path.expanduser("~/Projects/Threadline/Tools/TimeFX")))
import numpy as np
import kit
from scipy.io import wavfile

FS = kit.FS
PQ = "aumf,FQ4p,FabF"
VX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/DynEqReference/deq_render")


def render(target, x, f, q=1.4, rng=-12.0, thr=-30.0):
    """Pro-Q 4 band 1 as a bell with Attack/Release at 50% (automatic) and a fixed Threshold, or Voxalist band 1."""
    if target == "PQ":
        sets = ["Band 1 Used=1", "Band 1 Enabled=1", f"Band 1 Frequency={f}", "Band 1 Gain=0", f"Band 1 Q={q}", "Band 1 Shape=0",
                f"Band 1 Dynamic Range={rng}", "Band 1 Dynamics Enabled=1", "Band 1 Dynamics Auto=0", f"Band 1 Threshold={thr}",
                "Band 1 Attack=50", "Band 1 Release=50"]
        y, lat = kit.render(PQ, x, sets)
        y = y[:, 0]
        return np.concatenate([y[lat:], np.zeros(lat)])
    d = tempfile.mkdtemp()
    wavfile.write(os.path.join(d, "in.wav"), FS, np.asarray(x, np.float32))
    subprocess.run([VX, os.path.join(d, "in.wav"), os.path.join(d, "out.wav"), f"freq={f}", f"q={q}", f"thr={thr}", f"range={rng}"],
                   check=True, capture_output=True)
    return wavfile.read(os.path.join(d, "out.wav"))[1].astype(np.float64)


def steps(f, segs):
    """segs: [(seconds, dBFS RMS)] -> tone at f (after kit's PRE of silence)."""
    lv = np.concatenate([np.full(int(s * FS), d) for s, d in segs])
    x = np.sqrt(2) * 10 ** (lv / 20) * np.sin(2 * np.pi * f * np.arange(len(lv)) / FS)
    return np.concatenate([np.zeros(kit.P0), x])


def gain_track(y, x, f, hop_ms=0.25):
    """Band gain (dB) at f vs time from the tone start: output over input, both demodulated alike."""
    def amp(s):
        t = np.arange(len(s)) / FS
        w = max(4, int(FS / f * 2))
        return np.abs(np.convolve(s * np.exp(-2j * np.pi * f * t), np.ones(w) / w, mode="same"))
    g = 20 * np.log10(np.maximum(amp(y), 1e-12) / np.maximum(amp(x), 1e-12))
    hop = int(FS * hop_ms / 1000)
    return np.arange(len(y))[::hop] / FS - kit.PRE, g[::hop]


def static():
    print("Static gain (dB) vs dB over Threshold (sine RMS), 1 kHz, Thr -30:  Pro-Q 4 / Voxalist")
    OV = (-12, -6, -3, 0, 3, 6, 12, 18)
    print("            " + " ".join(f"{o:+12d}" for o in OV))
    for rng, q in ((-6.0, 1.4), (-12.0, 1.4), (-18.0, 1.4), (-12.0, 0.5), (12.0, 1.4)):
        row = []
        for o in OV:
            x = steps(1000, [(1.5, -30 + o)])
            v = []
            for tg in ("PQ", "VX"):
                t, g = gain_track(render(tg, x, 1000, q=q, rng=rng), x, 1000)
                v.append(float(np.median(g[(t > 1.0) & (t < 1.4)])))
            row.append(f"{v[0]:6.2f}/{v[1]:5.2f}")
        print(f" R{rng:+4.0f} Q{q:3.1f} " + " ".join(row))


def timing():
    TA = (1, 2, 4, 8, 16, 32)
    TR = (25, 50, 100, 200, 400, 800)
    print("Timing, Range -18, Thr -30: -50 -> -18 dBFS for D, then -50. Gain (dB) Pro-Q 4 / Voxalist")
    errs = []
    for f in (100, 1000, 8000):
        for D in (0.02, 0.1, 1.0):
            x = steps(f, [(0.5, -50), (D, -18), (1.5, -50)])
            tr = [gain_track(render(tg, x, f, rng=-18.0), x, f) for tg in ("PQ", "VX")]
            t = tr[0][0]
            pick = lambda tt: [float(np.interp(tt, t, tr[k][1])) for k in (0, 1)]
            a = " ".join(f"{ms}:{pick(0.5 + ms / 1000)[0]:.1f}/{pick(0.5 + ms / 1000)[1]:.1f}" for ms in TA if ms / 1000 < D)
            r = " ".join(f"{ms}:{pick(0.5 + D + ms / 1000)[0]:.1f}/{pick(0.5 + D + ms / 1000)[1]:.1f}" for ms in TR)
            mask = (t > 0.45) & (np.abs(t - 0.5) > 2.5 / f) & (np.abs(t - 0.5 - D) > 2.5 / f) & (t < 0.5 + D + 1.4)
            e = float(np.sqrt(np.mean((tr[0][1][mask] - tr[1][1][mask]) ** 2)))
            errs.append(e)
            print(f"{f:5d} Hz {D * 1000:5.0f} ms  rms {e:.2f} dB | attack {a}\n                  release {r}")
    print(f"mean rms difference {np.mean(errs):.2f} dB")


def vocal():
    """Band gain on real takes: 3 kHz bell, Q 1.4, Thr -38, Range -6 (median / 95th pct |difference| while active)."""
    takes = os.environ.get("TAKES", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav")).split(os.pathsep)
    for path in takes:
        sr, x = wavfile.read(path)
        x = x.astype(np.float64); x = x[:, 0] if x.ndim > 1 else x
        x = x[: int(sr * 40)]; a = np.abs(x) > 1e-4
        x = x * 10 ** (-18 / 20) / np.sqrt(np.mean(x[a] ** 2))
        xin = np.concatenate([np.zeros(kit.P0), x])
        f = 3000
        tr = [gain_track(render(tg, xin, f, rng=-6.0, thr=-38.0), xin, f, hop_ms=5) for tg in ("PQ", "VX")]
        on = (tr[0][1] < -0.3) | (tr[1][1] < -0.3)
        d = np.abs(tr[0][1] - tr[1][1])[on]
        print(f"{os.path.basename(path)}: band active {100 * on.mean():.0f}% of frames, |PQ - VX| median {np.median(d):.2f} dB, 95th {np.percentile(d, 95):.2f} dB")


if __name__ == "__main__":
    for name in sys.argv[1:] or ["static", "timing"]:
        globals()[name]()
