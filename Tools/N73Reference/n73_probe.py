"""Black-box measurement of Waves Scheps 73 (mono AU aufx,N73M,ksWV) for Voxalist's EQ 73 module.
Usage: python3 n73_probe.py <test> [Name=value ..]   tests: flat  grid  thd  drive
Responses: cross-spectrum H = Syx / Sxx from white noise at -30 dBFS RMS (the linear part).
Parameter text as the AU prints it: PreAmp=0L|-20M.., Low Frequency=110, Mid Frequency=1.6, High Pass=80, ..."""
import hashlib, json, os, re, subprocess, sys, tempfile
import numpy as np
from scipy.io import wavfile
from scipy import signal

FS = 48000
HOST = os.path.expanduser("~/Projects/Threadline/build-timefx/TimeFXHost/TimeFXHost_artefacts/Release/TimeFXHost")
PLUG = "aufx,N73M,ksWV"
CACHE = os.path.join(tempfile.gettempdir(), "voxalist-n73ref"); os.makedirs(CACHE, exist_ok=True)
HERE = os.path.dirname(os.path.abspath(__file__))
PRE = 0.5


def render(x, sets, plug=None):
    """x mono -> mono output (latency removed). sets: list of 'Name=value' host assignments."""
    plug = plug or PLUG
    n = len(x)
    # A tail of silence so removing the latency never leaves zeros inside the result (a gap at the end of an
    # analysis window fakes level-independent harmonics, strongest at low frequencies).
    x = np.concatenate([np.zeros(int(PRE * FS)), np.asarray(x, np.float64), np.zeros(FS // 10)]).astype(np.float32)
    key = hashlib.sha1((plug + repr(list(sets))).encode() + x.tobytes()).hexdigest()[:16]
    out = os.path.join(CACHE, key + ".wav"); latf = out + ".lat"
    if not os.path.exists(latf):
        tag = f"{key}.{os.getpid()}"  # per process: parallel probes may render the same case
        inp, tmp = os.path.join(CACHE, tag + ".in.wav"), os.path.join(CACHE, tag + ".out.wav")
        wavfile.write(inp, FS, np.stack([x, x], 1))
        args = [a for s in sets for a in ("--set", s)]
        r = subprocess.run([HOST, plug, *args, "--in", inp, "--out", tmp], capture_output=True, text=True, timeout=900)
        m = re.search(r"latency (\d+)", r.stdout)
        os.remove(inp)
        if not m or not os.path.exists(tmp):
            raise RuntimeError(f"{sets}: {r.stdout[-600:]} {r.stderr[-600:]}")
        os.replace(tmp, out); open(latf, "w").write(m.group(1) + "\n" + r.stdout)
    lat = int(open(latf).read().split("\n")[0])
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    return y[lat + int(PRE * FS): lat + int(PRE * FS) + n]


NOISE = np.random.default_rng(7).standard_normal(8 * FS) * 10 ** (-30 / 20)


def response(sets, nper=16384, level=None, plug=None):
    x = NOISE if level is None else NOISE * 10 ** ((level + 30) / 20)
    y = render(x, sets, plug)
    f, sxy = signal.csd(x, y, FS, nperseg=nper)
    _, sxx = signal.welch(x, FS, nperseg=nper)
    return f, sxy / sxx


def n73(pre="0L", drive=False, hpf=None, lf=110, lg=0.0, mf=1.6, mg=0.0, hg=0.0, eq=True, inp=0.0, out=0.0, preon=True,
        lon=True, mon=True, hon=True):
    s = [f"PreAmp On/Off={'On' if preon else 'Off'}", f"PreAmp Drive={'On' if drive else 'Off'}", f"PreAmp={pre}",
         f"Low Frequency={lf}", f"Low Gain={lg}", f"Mid Frequency={mf}", f"Mid Gain={mg}", f"High Gain={hg}",
         f"EQ={'In' if eq else 'Out'}", f"Input={inp}", f"Output={out}"]
    s += [f"Low On/Off={'On' if lon else 'Off'}", f"Mid On/Off={'On' if mon else 'Off'}", f"High On/Off={'On' if hon else 'Off'}"]
    s += [f"High Pass={hpf}", "High Pass On/Off=On"] if hpf else ["High Pass On/Off=Off"]
    return s


FREQS = np.geomspace(15, 22000, 200)


def interp(f, h):
    return np.interp(FREQS, f, h.real) + 1j * np.interp(FREQS, f, h.imag)


def grid_cases():
    gains = (-15, -9, -4.5, 4.5, 9, 15)
    cases = [dict(lf=lf, lg=g) for lf in (35, 60, 110, 220) for g in gains]
    cases += [dict(mf=mf, mg=g) for mf in (0.36, 0.7, 1.6, 3.2, 4.8, 7.2, 10) for g in gains]
    cases += [dict(hg=g) for g in (-15, -12, -9, -6, -3, -1.5, 1.5, 3, 6, 9, 12, 15)]
    cases += [dict(hpf=h) for h in (50, 80, 160, 300)]
    cases += [dict(lf=lf, lg=g) for lf in (60, 220) for g in (-12, -6, -3, -1.5, 1.5, 3, 6, 12)]
    cases += [dict(mf=mf, mg=g) for mf in (0.7, 3.2) for g in (-12, -6, -3, -1.5, 1.5, 3, 6, 12)]
    cases += [dict(lf=110, lg=9, mf=1.6, mg=-6, hg=6), dict(lf=60, lg=-9, mf=3.2, mg=9, hg=-6, hpf=80),
              dict(lf=220, lg=15, mf=0.36, mg=15, hg=15), dict(lf=35, lg=-15, mf=10, mg=-15, hg=-15, hpf=300),
              dict(lf=110, lg=6, hpf=160), dict(lf=35, lg=12, hpf=50), dict(mf=7.2, mg=9, hg=9), dict(mf=0.36, mg=-9, lf=220, lg=9),
              dict(), dict(eq=False), dict(preon=False)]
    return cases


def run_grid(path, cases=None):
    cases = cases or grid_cases(); H = []
    for i, c in enumerate(cases):
        f, h = response(n73(**c)); H.append(interp(f, h))
        print(f"{i + 1}/{len(cases)} {c}", flush=True)
    np.savez(path, freqs=FREQS, H=np.array(H), cases=json.dumps(cases))


def harmonics(f0, level_db, sets, seg=2.0, plug=None):
    """Sine at level_db dBFS RMS -> (H2..H5 dBc, fundamental gain dB)."""
    n = int(seg * FS); t = np.arange(n) / FS
    x = np.sqrt(2) * 10 ** (level_db / 20) * np.sin(2 * np.pi * f0 * t)
    y = render(x, sets, plug)[n // 2:]
    tt = np.arange(len(y)) / FS
    a = [2 * abs(np.mean(y * np.exp(-2j * np.pi * k * f0 * tt))) for k in (1, 2, 3, 4, 5)]
    return [20 * np.log10(a[k] / a[0] + 1e-12) for k in range(1, 5)], 20 * np.log10(a[0] / (np.sqrt(2) * 10 ** (level_db / 20)))


def thd_table(extra, freqs=(61, 117, 1013, 4987), levels=(-36, -30, -24, -18, -12, -6, 0)):
    for f0 in freqs:
        for lv in levels:
            h, g = harmonics(f0, lv, n73(**extra))
            print(f"{f0:5d} Hz {lv:+4d} dBFS rms  gain {g:+6.2f}  H2 {h[0]:+6.1f} H3 {h[1]:+6.1f} H4 {h[2]:+6.1f} H5 {h[3]:+6.1f} dBc", flush=True)


def kv(args):
    d = {}
    for a in args:
        k, v = a.split("=")
        d[k] = v if k == "pre" else (v == "1" if k in ("drive", "eq", "preon", "lon", "mon", "hon") else float(v))
    return d


if __name__ == "__main__":
    test = sys.argv[1] if len(sys.argv) > 1 else "flat"
    extra = kv(sys.argv[2:])
    if test == "flat":
        f, h = response(n73(**extra))
        for fq in (10, 15, 20, 30, 50, 100, 300, 1000, 3000, 6000, 10000, 12000, 15000, 18000, 20000, 22000):
            i = np.argmin(abs(f - fq)); print(f"{fq:6d} Hz  {20*np.log10(abs(h[i])):+7.2f} dB  {np.degrees(np.angle(h[i])):+7.1f} deg")
        print(open(os.path.join(CACHE, sorted([n for n in os.listdir(CACHE) if n.endswith('.lat')], key=lambda n: os.path.getmtime(os.path.join(CACHE, n)))[-1])).read().split("\n")[0], "latency")
    if test == "grid":
        run_grid(os.path.join(HERE, "s73_grid.npz"))
    if test == "dense":
        G = (-15, -13.5, -12, -10.5, -9, -7.5, -6, -4.5, -3, -1.5, 1.5, 3, 4.5, 6, 7.5, 9, 10.5, 12, 13.5, 15)
        cases = [dict(lf=lf, lg=g) for lf in (35, 60, 110, 220) for g in G] + [dict(mf=mf, mg=g) for mf in (0.36, 0.7, 1.6, 3.2, 4.8, 7.2, 10) for g in G]
        cases += [dict(hg=g) for g in G] + [dict(hpf=h) for h in (50, 80, 160, 300)]
        cases += [dict(lf=lf) for lf in (35, 60, 220)] + [dict(mf=mf) for mf in (0.36, 0.7, 3.2, 4.8, 7.2, 10)]
        cases += [dict(lon=False), dict(mon=False), dict(hon=False), dict(lon=False, mon=False, hon=False), dict(), dict(eq=False), dict(preon=False),
                  dict(lon=False, mon=False, hon=False, lg=9, mg=9, hg=9)]
        run_grid(os.path.join(HERE, "s73_dense.npz"), cases)
    if test == "thd":
        thd_table(extra)
