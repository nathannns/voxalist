"""EQ 73 (the real processor via build/CompReference/vx_render) vs Waves Scheps 73: responses (magnitude + phase,
-30 dBFS noise) and harmonics (1 kHz / 117 Hz tones). python3 n73_compare.py [curves | harm | all]"""
import hashlib, os, re, subprocess, sys, tempfile, numpy as np
from scipy.io import wavfile
from scipy import signal
import n73_probe as P
FS = P.FS
VX = os.path.join(P.HERE, "../../build/CompReference/vx_render")
CACHE = os.path.join(tempfile.gettempdir(), "voxalist-n73vx"); os.makedirs(CACHE, exist_ok=True)
PRE = [f"{v}L" for v in (10, 5, 0, -5, -10, -15, -20)] + [f"{-v}M" for v in range(20, 85, 5)]
HPF = {None: 0, 50: 1, 80: 2, 160: 3, 300: 4}; LF = {35: 1, 60: 2, 110: 3, 220: 4}; MF = {0.36: 0, 0.7: 1, 1.6: 2, 3.2: 3, 4.8: 4, 7.2: 5, 10: 6}


def vx_args(pre="0L", drive=False, hpf=None, lf=110, lg=0.0, mf=1.6, mg=0.0, hg=0.0, eq=True, inp=0.0, out=0.0, preon=True, lon=True, mon=True, hon=True):
    return ["type=17", f"n73Pre={PRE.index(pre)}", f"n73PreOn={int(preon)}", f"n73Drive={int(drive)}", f"n73Hpf={HPF[hpf]}",
            f"n73Lf={LF[lf] if lon else 0}", f"n73Lg={lg}", f"n73Mf={MF[mf]}", f"n73Mg={mg if mon else 0}", f"n73Hon={int(hon)}",
            f"n73Hg={hg}", f"n73Eq={int(eq)}", f"n73In={inp}", f"n73Out={out}"]


def vx_render(x, args):
    x = np.concatenate([np.zeros(FS // 2), x, np.zeros(FS // 10)]).astype(np.float32)
    key = hashlib.sha1((repr(args) + str(os.path.getmtime(VX))).encode() + x.tobytes()).hexdigest()[:16]
    inp, out = os.path.join(CACHE, key + ".in.wav"), os.path.join(CACHE, key + ".wav")
    if not os.path.exists(out + ".lat"):
        wavfile.write(inp, FS, np.stack([x, x], 1))
        r = subprocess.run([VX, inp, out, *args], capture_output=True, text=True, cwd="/")
        lat = int(re.search(r"latency (\d+)", r.stdout).group(1)); open(out + ".lat", "w").write(str(lat)); os.remove(inp)
    lat = int(open(out + ".lat").read())
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    return y[lat + FS // 2: lat + FS // 2 + len(x) - FS // 2 - FS // 10]


def resp(y, x, nper=16384):
    f, sxy = signal.csd(x, y, FS, nperseg=nper); _, sxx = signal.welch(x, FS, nperseg=nper)
    return f, sxy / sxx


CASES = [dict(), dict(preon=False), dict(eq=False), dict(lf=35, lg=12), dict(lf=60, lg=-9), dict(lf=110, lg=6.6), dict(lf=220, lg=-13),
         dict(mf=0.36, mg=-7.7), dict(mf=0.7, mg=10), dict(mf=1.6, mg=4.4), dict(mf=3.2, mg=-15), dict(mf=4.8, mg=12.3), dict(mf=7.2, mg=-5),
         dict(mf=10, mg=15), dict(hg=9.4), dict(hg=-11), dict(hon=False), dict(lon=False), dict(hpf=50), dict(hpf=80), dict(hpf=160), dict(hpf=300),
         dict(hpf=80, lf=110, lg=5, mf=3.2, mg=4, hg=3), dict(inp=6, out=-6), dict(pre="-50M", inp=-12)]

if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "all"
    if what in ("curves", "all"):
        x = P.NOISE
        for c in CASES:
            _, hs = P.response(P.n73(**c))
            f, hv = resp(vx_render(x, vx_args(**c)), x)
            m = (f >= 20) & (f <= 20000)
            e = 20 * np.log10(abs(hv[m] / hs[m])); ph = np.degrees(np.angle(hv[m] / hs[m]))
            pm = (f[m] >= 30) & (f[m] <= 16000)
            print(f"{str(c):60s} mag rms {np.sqrt(np.mean(e**2)):.3f} worst {abs(e).max():.2f} dB @ {f[m][np.argmax(abs(e))]:.0f} Hz | phase worst 30 Hz-16 kHz {abs(ph[pm]).max():.1f} deg", flush=True)
    if what in ("harm", "all"):
        for pre, drive in (("0L", False), ("-20L", False), ("-20M", False), ("-50M", False), ("-80M", False), ("-20M", True), ("-35M", True), ("-50M", True), ("-80M", True)):
            for f0 in (117.0, 1000.0):
                for lv in (-30, -18, -6):
                    n = FS; t = np.arange(n) / FS; a = np.sqrt(2) * 10 ** (lv / 20); x = a * np.sin(2 * np.pi * f0 * t)
                    rows = []
                    for y in (P.render(x, P.n73(pre=pre, drive=drive, eq=False)), vx_render(x, vx_args(pre=pre, drive=drive, eq=False))):
                        y = y[n // 2:]; tt = t[n // 2:]
                        c = [abs(2 * np.mean(y * np.exp(-2j * np.pi * k * f0 * tt))) for k in range(1, 6)]
                        rows.append([20 * np.log10(c[0] / a)] + [20 * np.log10(c[k] / c[0] + 1e-15) for k in range(1, 5)])
                    s, v = rows
                    print(f"{('drive ' if drive else '') + pre:10s} {f0:5.0f} Hz {lv:+3d}  gain {s[0]:+6.2f}/{v[0]:+6.2f}  " + " ".join(f"H{k+1} {s[k]:+6.1f}/{v[k]:+6.1f}" for k in range(1, 5)), flush=True)
