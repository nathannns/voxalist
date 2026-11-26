"""Black-box measurements of FabFilter Pro-G (installed AU) vs Voxalist's NoiseGateModule.
Usage: TARGET=PG|VX python3 prog_probe.py [test ...]
  tests: detector weighting static attack release hpf program noise_trace realvocal compare
  TARGET=PG renders Pro-G through Threadline's TimeFX host (kit.render); TARGET=VX runs gate_render
  (build it first with ./build.sh). realvocal saves realvocal_<TARGET><HISS>.npy in the current
  directory; run it for PG and VX (same HISS), then `compare`. See README.md."""
import os
import sys
sys.path.insert(0, os.environ.get("TIMEFX_DIR", os.path.expanduser("~/Projects/Threadline/Tools/TimeFX")))
import numpy as np
import kit

FS = kit.FS
PG = "aumf,FPGr,FabF"
STYLES = {"Classic": 0, "Clean": 1, "Vocal": 2, "Guitar": 3}


import os, subprocess, tempfile
from scipy.io import wavfile
VX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/GateReference/gate_render")
TARGET = os.environ.get("TARGET", "PG")
VXKEYS = dict(Threshold="thr", Ratio="ratio", Range="range", Attack="attack", Release="release", Hold="hold", Knee="knee",
              Lookahead="lams", High_Pass_Frequency="hpf", Low_Pass_Frequency="lpf")


def run(x, style="Vocal", **p):
    base = dict(Threshold=-40, Ratio=100, Range=60, Attack=0.1, Release=150, Hold=0, Knee=0, Lookahead=0)
    base.update(p)
    if TARGET == "VX":
        args = [f"style={STYLES[style]}", "hpf=20", "lpf=20000"]
        for k, v in base.items():
            if k in VXKEYS:
                args.append(f"{VXKEYS[k]}={v}")
        if base.get("Lookahead_Enabled"):
            args.append("la=1")
        d = tempfile.mkdtemp()
        xi = np.asarray(x, np.float32)
        wavfile.write(os.path.join(d, "in.wav"), FS, np.stack([xi, xi], 1))
        r = subprocess.run([VX, os.path.join(d, "in.wav"), os.path.join(d, "out.wav"), *args], capture_output=True, text=True)
        lat = int(r.stdout.split("latency")[1])
        y = wavfile.read(os.path.join(d, "out.wav"))[1].astype(np.float64)[:, 0]
        if lat:
            y = np.concatenate([y[lat:], np.zeros(lat)])
        return y, lat
    sets = [f"Style={STYLES[style]}"] + [f"{k.replace('_', ' ')}={v}" for k, v in base.items()]
    y, lat = kit.render(PG, x, sets)
    y = y[:, 0]
    if lat:
        y = np.concatenate([y[lat:], np.zeros(lat)])
    return y, lat


def sine(level_db, f=1000.0):
    """level_db: per-sample RMS level array (dBFS)."""
    ph = 2 * np.pi * f * np.arange(len(level_db)) / FS
    return np.sqrt(2) * 10 ** (level_db / 20) * np.sin(ph)


def env_db(x, ms=2.0):
    w = max(1, int(FS * ms / 1000))
    m = len(x) // w
    return 10 * np.log10(np.mean(x[: m * w].reshape(m, w) ** 2, axis=1) + 1e-30)


def gain_db(y, x, ms=2.0):
    return env_db(y, ms) - env_db(x, ms)


def inst_gain_db(y, x, thr=0.3):
    """per-sample gain where |x| is large (sine carriers), NaN elsewhere."""
    a = np.abs(x)
    g = np.full(len(x), np.nan)
    ok = a > thr * a.max()
    g[ok] = 20 * np.log10(np.abs(y[ok]) / a[ok] + 1e-30)
    return g


def detector():
    """Open/close level on slow level ramps: sine vs white noise (same RMS) -> peak or RMS detector, hysteresis."""
    sec = 12.0
    n = int(FS * sec)
    up = np.linspace(-70, -10, n)
    lev = np.concatenate([up, up[::-1]])
    rng = np.random.default_rng(3)
    nz = rng.standard_normal(2 * n)
    for style in ("Classic", "Clean", "Vocal"):
        for name, x in (("sine", sine(lev)), ("noise", nz * 10 ** (lev / 20))):
            y, lat = run(x, style, Release=50)
            g = gain_db(y, x, 5.0)
            L = env_db(x, 5.0) if name == "sine" else lev[:: int(FS * 0.005)][: len(g)]
            half = len(g) // 2
            o = np.argmax(g[:half] > -30)
            c = half + np.argmax(g[half:] < -30)
            print(f"{style:8s} {name:5s}: opens at {L[o]:6.1f} dBFS RMS, closes at {L[c]:6.1f} (hysteresis {L[o]-L[c]:4.1f} dB)  lat {lat}")


def static():
    """Static gain vs level (Clean): ratio 4, range 40, knee 0 / 12; threshold -40."""
    n = int(FS * 30)
    lev = np.linspace(-80, -10, n)
    x = sine(lev)
    for knee in (0, 12):
        for ratio in (2, 4, 100):
            y, _ = run(x, "Clean", Ratio=ratio, Range=40, Knee=knee, Attack=1, Release=20)
            g = gain_db(y, x, 20.0)
            L = env_db(x, 20.0)
            pts = [-75, -60, -50, -46, -44, -42, -40, -38, -35, -30]
            row = " ".join(f"{L0}:{g[np.argmin(np.abs(L - L0))]:6.1f}" for L0 in pts)
            print(f"knee {knee:2d} ratio {ratio:3d}: {row}")


def attack():
    """Step -80 -> -20 dBFS sine: gain (dB) at t ms after the step."""
    pre, post = int(FS * 1.0), int(FS * 0.3)
    lev = np.concatenate([np.full(pre, -80.0), np.full(post, -20.0)])
    x = sine(lev)
    ts = [-10, -5, -2, -1, 0, 0.1, 0.25, 0.5, 1, 2, 5, 10, 20, 50]
    print("t ms:            " + " ".join(f"{t:6}" for t in ts))
    for style in ("Classic", "Clean", "Vocal"):
        for atk, la in ((0.1, 0), (1, 0), (10, 0), (0.1, 5), (0.1, 10)):
            y, lat = run(x, style, Attack=atk, Lookahead=la, Range=60, Threshold=-40)
            g = inst_gain_db(y, x)
            vals = []
            for t in ts:
                i = pre + int(t * FS / 1000)
                seg = g[max(0, i - 12): i + 12]
                if t < 0:  # before the step |x| is tiny: use window ratio
                    w = slice(i - 24, i + 24)
                    seg = [10 * np.log10(np.sum(y[w] ** 2) / np.sum(x[w] ** 2) + 1e-30)]
                vals.append(np.nanmean(seg) if np.any(np.isfinite(seg)) else np.nan)
            print(f"{style:7s} atk {atk:4} la {la:2} (lat {lat:4d}): " + " ".join(f"{v:6.1f}" for v in vals))


def release():
    """-20 dBFS sine for 1 s (or a 50 ms burst), then -70 dBFS: gain (dB) at t ms after the drop."""
    ts = [0, 5, 10, 20, 50, 100, 120, 150, 200, 300, 500, 750, 1000, 1500]
    print("t ms:                    " + " ".join(f"{t:6}" for t in ts))
    for style in ("Classic", "Clean", "Vocal"):
        for rel, hold, rng_db, on_ms in ((150, 0, 40, 1000), (500, 0, 40, 1000), (150, 100, 40, 1000), (150, 0, 80, 1000), (150, 0, 40, 50)):
            pre = int(FS * 0.5)
            on = int(FS * on_ms / 1000)
            lev = np.concatenate([np.full(pre, -70.0), np.full(on, -20.0), np.full(int(FS * 2.0), -70.0)])
            x = sine(lev)
            y, _ = run(x, style, Release=rel, Hold=hold, Range=rng_db, Threshold=-40)
            g = inst_gain_db(y, x, thr=0.0)
            t0 = pre + on
            vals = []
            for t in ts:
                i = t0 + int(t * FS / 1000)
                w = slice(i, i + 48)
                vals.append(10 * np.log10(np.sum(y[w] ** 2) / np.sum(x[w] ** 2) + 1e-30))
            print(f"{style:7s} rel {rel:3} hold {hold:3} range {rng_db} on {on_ms:4}ms: " + " ".join(f"{v:6.1f}" for v in vals))


def hpf():
    """Expert sidechain HPF 200 Hz: open level of a sine ramp vs frequency -> filter attenuation."""
    n = int(FS * 12)
    up = np.linspace(-70, 0, n)
    for f in (1000, 400, 200, 100, 50):
        x = sine(up, f)
        y, _ = run(x, "Clean", Expert_Mode=1, High_Pass_Frequency=200, Release=50)
        g = gain_db(y, x, 5.0)
        L = env_db(x, 5.0)
        o = np.argmax(g > -30)
        print(f"HPF 200 Hz, sine {f:5d} Hz opens at {L[o]:6.1f} dBFS")


def program():
    """Vocal style release after short vs long notes, and attack on a soft (20 ms ramp) onset."""
    ts = [0, 20, 50, 100, 150, 200, 300, 500]
    for style in ("Vocal", "Classic", "Clean"):
        for on_ms in (30, 200, 2000):
            pre = int(FS * 0.5)
            on = int(FS * on_ms / 1000)
            lev = np.concatenate([np.full(pre, -70.0), np.full(on, -20.0), np.full(int(FS * 1.0), -70.0)])
            x = sine(lev)
            y, _ = run(x, style, Release=150, Range=40)
            t0 = pre + on
            vals = [10 * np.log10(np.sum(y[t0 + int(t * FS / 1000): t0 + int(t * FS / 1000) + 48] ** 2) / np.sum(x[t0 + int(t * FS / 1000): t0 + int(t * FS / 1000) + 48] ** 2)) for t in ts]
            print(f"{style:7s} note {on_ms:5d} ms release@{ts}: " + " ".join(f"{v:6.1f}" for v in vals))




def weighting():
    """Open level (sine peak, dBFS) of a slow up-ramp vs frequency, per style -> detector frequency weighting."""
    n = int(FS * 12)
    up = np.linspace(-90, -10, n)
    for style in ("Classic", "Clean", "Vocal", "Guitar"):
        row = []
        for f in (60, 150, 400, 1000, 2500, 5000, 8000, 12000, 16000):
            x = sine(up, f)
            y, _ = run(x, style, Release=50)
            g = gain_db(y, x, 5.0)
            L = env_db(x, 5.0) + 3.01
            o = np.argmax(g > -30) if g[0] <= -30 else -1
            row.append(f"{f}:{L[o]:6.1f}" if o >= 0 else f"{f}: open@0")
        print(f"{style:7s} " + " ".join(row))


def noise_trace():
    """Vocal vs Clean: gain trace on steady white noise at -70/-60/-50 dBFS RMS after a 0.3 s -20 dBFS tone."""
    rng = np.random.default_rng(5)
    for style in ("Clean", "Vocal"):
        for nz_db in (-80, -70, -60):
            pre = int(FS * 0.3)
            x = np.concatenate([sine(np.full(pre, -20.0)), rng.standard_normal(int(FS * 3)) * 10 ** (nz_db / 20)])
            y, _ = run(x, style, Release=150, Range=40)
            g = gain_db(y, x, 50.0)
            print(f"{style:6s} noise {nz_db}: gain dB every 0.5 s: " + " ".join(f"{v:6.1f}" for v in g[6::10][:7]))




def realvocal():
    """Real takes at -18 dBFS RMS + -75 dBFS hiss: per-10 ms gain of Pro-G vs Voxalist on the same settings.
    Writes the gain tracks to realvocal_<target>.npy; run once per TARGET, then `compare`."""
    from scipy.signal import resample_poly
    takes = os.environ.get("TAKES", os.pathsep.join([
        os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"),
        os.path.expanduser("~/Music/MULTITRACK/Denganmu Tuhan/(Vocals).wav")])).split(os.pathsep)
    out = {}
    for path in takes:
        sr, x = wavfile.read(path)
        x = x.astype(np.float64)
        x = (x[:, 0] if x.ndim > 1 else x) / (2 ** 31 if x.dtype != np.float64 and np.abs(x).max() > 2 ** 24 else 1)
        x = x / np.abs(x).max()
        x = resample_poly(x, 160, 147)[: FS * 60] if sr == 44100 else x[: FS * 60]
        e = env_db(x, 50.0); act = e > e.max() - 40
        x = x * 10 ** ((-18 - 10 * np.log10(np.mean(10 ** (e[act] / 10)))) / 20)
        x = x + np.random.default_rng(9).standard_normal(len(x)) * 10 ** (float(os.environ.get("HISS", "-75")) / 20)
        for style in ("Classic", "Clean", "Vocal"):
            y, _ = run(x, style, Threshold=-40, Ratio=5, Range=40, Attack=1, Hold=25, Release=300)
            out[(path, style)] = (gain_db(y, x, 10.0), env_db(x, 10.0))
    np.save(f"realvocal_{TARGET}{os.environ.get('HISS', '')}.npy", np.array([out], dtype=object), allow_pickle=True)


def compare():
    a = np.load(f"realvocal_PG{os.environ.get('HISS', '')}.npy", allow_pickle=True)[0]
    b = np.load(f"realvocal_VX{os.environ.get('HISS', '')}.npy", allow_pickle=True)[0]
    for k in a:
        gp, lev = a[k]; gv, _ = b[k]
        n = min(len(gp), len(gv)); gp, gv, lev = gp[:n], gv[:n], lev[:n]
        busy = (gp < -1) | (gv < -1)
        d = np.abs(gp - gv)[busy]
        voc = lev > -40
        print(f"{k[0].split('/')[-2][:16]:16s} {k[1]:7s}: gating frames {busy.mean()*100:4.1f}% | |PG-VX| median {np.median(d):4.1f} p90 {np.percentile(d,90):5.1f} dB"
              f" | mean gain on singing PG {gp[voc].mean():5.2f} VX {gv[voc].mean():5.2f} | in gaps PG {gp[lev < -60].mean():6.1f} VX {gv[lev < -60].mean():6.1f}")


if __name__ == "__main__":
    for t in sys.argv[1:] or ["detector", "static", "attack", "release", "hpf", "program"]:
        print(f"===== {t}")
        globals()[t]()
