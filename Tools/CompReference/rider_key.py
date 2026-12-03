"""Vocal Rider's Music Sensitivity, black box through KeyHost (Voxalist's TimeFX host copy with a sidechain).
render_key(x, key, **params) -> output (latency removed), cached like comp_probe.render."""
import hashlib, os, re, subprocess, sys
import numpy as np
from scipy.io import wavfile
import comp_probe as cp

FS = cp.FS
KEYHOST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/KeyHost/KeyHost_artefacts/Release/KeyHost")


def render_key(x, key, **p):
    x = np.concatenate([np.zeros(int(cp.PRE * FS)), np.asarray(x, np.float64)]).astype(np.float32)
    k = None if key is None else np.concatenate([np.zeros(int(cp.PRE * FS)), np.asarray(key, np.float64)]).astype(np.float32)
    tag = hashlib.sha1(repr(("VRKEY", sorted(p.items()))).encode() + x.tobytes() + (b"" if k is None else k.tobytes())).hexdigest()[:16]
    out = os.path.join(cp.CACHE, tag + ".wav"); latf = out + ".lat"
    if not os.path.exists(out):
        inp = os.path.join(cp.CACHE, tag + ".in.wav"); wavfile.write(inp, FS, np.stack([x, x], 1))
        args = [KEYHOST, "aufx,RDRS,ksWV", "--in", inp, "--out", out]
        if k is not None:
            kp = os.path.join(cp.CACHE, tag + ".key.wav"); wavfile.write(kp, FS, np.stack([k, k], 1)); args += ["--key", kp]
        base = {"Automation Mode": 0, **p}
        for name, v in base.items(): args += ["--set", f"{name}={v}"]
        r = subprocess.run(args, capture_output=True, text=True, timeout=900)
        m = re.search(r"latency (\d+)", r.stdout)
        if not m or not os.path.exists(out): raise RuntimeError(r.stdout[-400:] + r.stderr[-400:])
        open(latf, "w").write(m.group(1)); os.remove(inp)
    lat = int(open(latf).read())
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    return np.concatenate([y[lat:], np.zeros(lat)])[int(cp.PRE * FS):]


def render_vx_key(x, key, **p):
    """Voxalist's Rider with key on the EXT sidechain (vx_render keyfile=); p: vr* plain values."""
    x = np.concatenate([np.zeros(int(cp.PRE * FS)), np.asarray(x, np.float64)]).astype(np.float32)
    k = np.concatenate([np.zeros(int(cp.PRE * FS)), np.asarray(key, np.float64)]).astype(np.float32) if key is not None else None
    tag = hashlib.sha1(repr(("VXKEY", os.path.getmtime(cp.VX), sorted(p.items()))).encode() + x.tobytes() + (b"" if k is None else k.tobytes())).hexdigest()[:16]
    out = os.path.join(cp.CACHE, tag + ".wav"); latf = out + ".lat"
    if not os.path.exists(out):
        inp = os.path.join(cp.CACHE, tag + ".in.wav"); wavfile.write(inp, FS, np.stack([x, x], 1))
        args = [cp.VX, inp, out, "type=14", *[f"{a}={v}" for a, v in p.items()]]
        if k is not None:
            kp = os.path.join(cp.CACHE, tag + ".key.wav"); wavfile.write(kp, FS, np.stack([k, k], 1)); args.append(f"keyfile={kp}")
        r = subprocess.run(args, capture_output=True, text=True)
        m = re.search(r"latency (\d+)", r.stdout)
        if not m or not os.path.exists(out): raise RuntimeError(r.stdout[-400:] + r.stderr[-400:])
        open(latf, "w").write(m.group(1)); os.remove(inp)
    lat = int(open(latf).read())
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    return np.concatenate([y[lat:], np.zeros(lat)])[int(cp.PRE * FS):]


def compare():
    T = 8.0; n = int(T * FS); t = np.arange(n) / FS
    x = np.sqrt(2) * 10 ** (-21 / 20) * np.sin(2 * np.pi * 1000 * t)
    pk = pink(n); a, b = int(5.5 * FS), int(7.5 * FS)
    print("fader dB, tone at Target -21, pink key K: VR / VX")
    for ms in (-6, 0, 6, 12):
        row = []
        for K in (None, -40, -30, -20, -10):
            key = None if K is None else pk * 10 ** (K / 20)
            yr = render_key(x, key, **{"Music Sensitivity": str(ms)}); yv = render_vx_key(x, key, vrMusic=ms)
            row.append(f"{cp.rms_db(yr[a:b]) - cp.rms_db(x[a:b]):+.2f}/{cp.rms_db(yv[a:b]) - cp.rms_db(x[a:b]):+.2f}")
        print(f"  sens {ms:+3d}: " + "  ".join(row))
    key = pk * 10 ** (-10 / 20); key[:int(2 * FS)] = 0; key[int(5 * FS):] = 0
    yr = render_key(x, key, **{"Music Sensitivity": "0"}); yv = render_vx_key(x, key, vrMusic=0)
    w = int(0.05 * FS); g = lambda y, s_: cp.rms_db(y[int(s_ * FS) - w:int(s_ * FS)]) - cp.rms_db(x[int(s_ * FS) - w:int(s_ * FS)])
    print("key on 2 s / off 5 s (VR / VX): " + " ".join(f"{s_}:{g(yr, s_):+.2f}/{g(yv, s_):+.2f}" for s_ in (2.4, 2.7, 3.0, 3.5, 4.5, 5.4, 6.0, 7.0, 7.9)))
    for name, f in (("100 Hz", 100), ("1 kHz", 1003), ("8 kHz", 8003)):
        kk = np.sqrt(2) * 10 ** (-10 / 20) * np.sin(2 * np.pi * f * t)
        yr = render_key(x, kk, **{"Music Sensitivity": "0"}); yv = render_vx_key(x, kk, vrMusic=0)
        print(f"  sine key {name} -10: VR {cp.rms_db(yr[a:b]) - cp.rms_db(x[a:b]):+.2f} VX {cp.rms_db(yv[a:b]) - cp.rms_db(x[a:b]):+.2f}")


def pink(n, seed=5):
    rg = np.random.default_rng(seed)
    f = np.fft.rfftfreq(n, 1 / FS); s = rg.standard_normal(len(f)) + 1j * rg.standard_normal(len(f))
    s[1:] /= np.sqrt(f[1:]); s[0] = 0; z = np.fft.irfft(s, n)
    return z / np.sqrt(np.mean(z ** 2))


if __name__ == "__main__" and len(sys.argv) > 1 and sys.argv[1] == "compare":
    compare()
elif __name__ == "__main__":
    T = 8.0; n = int(T * FS); t = np.arange(n) / FS
    x = np.sqrt(2) * 10 ** (-21 / 20) * np.sin(2 * np.pi * 1000 * t)
    pk = pink(n)
    a, b = int(5.5 * FS), int(7.5 * FS)
    print("fader gain (dB) after 5.5-7.5 s: tone -21 dBFS (= Target), key pink noise at K dBFS RMS")
    print("  MusicSens  " + " ".join(f"{k:>7s}" for k in ("nokey", "-60", "-40", "-30", "-20", "-10")))
    for ms in ("Off", "-12", "-6", "0", "6", "12"):
        row = []
        for K in (None, -60, -40, -30, -20, -10):
            y = render_key(x, None if K is None else pk * 10 ** (K / 20), **{"Music Sensitivity": ms if ms != "Off" else "#0"})
            row.append(cp.rms_db(y[a:b]) - cp.rms_db(x[a:b]))
        print(f"  {ms:>9s}  " + " ".join(f"{g:7.2f}" for g in row))
