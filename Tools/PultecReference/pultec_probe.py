"""Black-box measurement of IK Multimedia T-RackS EQP-1A (aufx,Tr09,Ikmm) for Voxalist's Pultec module.
Usage: python3 pultec_probe.py <test> ...   tests: params  flat  grid  thd
Responses are cross-spectrum estimates H = Syx / Sxx from white noise at -24 dBFS RMS (the linear part)."""
import hashlib, json, os, re, subprocess, sys, tempfile
import numpy as np
from scipy.io import wavfile
from scipy import signal

FS = 48000
HOST = os.path.expanduser("~/Projects/Threadline/build-timefx/TimeFXHost/TimeFXHost_artefacts/Release/TimeFXHost")
PLUG = "aufx,Tr09,Ikmm"
CACHE = os.path.join(tempfile.gettempdir(), "voxalist-pultecref"); os.makedirs(CACHE, exist_ok=True)
HERE = os.path.dirname(os.path.abspath(__file__))
PRE = 0.5


def render(x, sets):
    """x mono -> mono output (latency removed). sets: list of 'Name=value' host assignments."""
    n = len(x)
    # A tail of silence so removing the latency never leaves zeros inside the result (a gap at the end of an
    # analysis window fakes level-independent harmonics, strongest at low frequencies).
    x = np.concatenate([np.zeros(int(PRE * FS)), np.asarray(x, np.float64), np.zeros(FS // 10)]).astype(np.float32)
    key = hashlib.sha1(repr(sorted(sets)).encode() + x.tobytes()).hexdigest()[:16]
    out = os.path.join(CACHE, key + ".wav"); latf = out + ".lat"
    if not os.path.exists(latf):  # the .lat is written last: a render cut short is redone
        inp = os.path.join(CACHE, key + ".in.wav"); wavfile.write(inp, FS, np.stack([x, x], 1))
        args = [a for s in sets for a in ("--set", s)]
        r = subprocess.run([HOST, PLUG, *args, "--in", inp, "--out", out], capture_output=True, text=True, timeout=900)
        m = re.search(r"latency (\d+)", r.stdout)
        if not m or not os.path.exists(out):
            raise RuntimeError(f"{sets}: {r.stdout[-600:]} {r.stderr[-600:]}")
        open(latf, "w").write(m.group(1) + "\n" + r.stdout); os.remove(inp)
    lat = int(open(latf).read().split("\n")[0])
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    return y[lat + int(PRE * FS): lat + int(PRE * FS) + n]


NOISE = np.random.default_rng(7).standard_normal(8 * FS) * 10 ** (-24 / 20)


def response(sets, nper=16384):
    y = render(NOISE, sets)
    f, sxy = signal.csd(NOISE, y, FS, nperseg=nper)
    _, sxx = signal.welch(NOISE, FS, nperseg=nper)
    return f, sxy / sxx


def ik_sets(lb=0, la=0, cps=30, hb=0, bw=5, kcs=12, ha=0, sel=10, out=None):
    s = [f"Boost Low={lb}", f"Atten Low={la}", f"CPS={cps}", f"Boost High={hb}", f"Bandwidth={bw}",
         f"KCS={kcs}", f"Atten High={ha}", f"Atten Sel={sel}"]
    return s + ([f"Output={out}"] if out is not None else [])


FREQS = np.geomspace(15, 22000, 160)


def grid_cases():
    cases = []
    for cps in (20, 30, 60, 100):
        for lb, la in ((2.5, 0), (5, 0), (7.5, 0), (10, 0), (0, 2.5), (0, 5), (0, 7.5), (0, 10), (5, 5), (10, 10), (10, 5), (5, 10)):
            cases.append(dict(lb=lb, la=la, cps=cps))
    for kcs in (3, 4, 5, 8, 10, 12, 16):
        for hb, bw in ((2.5, 5), (5, 5), (7.5, 5), (10, 5), (10, 0), (10, 2.5), (10, 7.5), (10, 10), (5, 0), (5, 10)):
            cases.append(dict(hb=hb, bw=bw, kcs=kcs))
    for sel in (5, 10, 20):
        for ha in (2.5, 5, 7.5, 10):
            cases.append(dict(ha=ha, sel=sel))
    cases += [dict(lb=10, cps=60, hb=10, kcs=5, bw=5), dict(la=10, cps=100, ha=10, sel=10),
              dict(hb=10, kcs=10, bw=5, ha=10, sel=10), dict(lb=10, la=10, cps=30, hb=10, kcs=16, bw=10, ha=10, sel=20),
              dict(lb=7, la=4, cps=100, hb=4, kcs=12, bw=3, ha=2, sel=20), dict(lb=3, la=6, cps=20, hb=6, kcs=3, bw=8, ha=5, sel=5),
              dict(), dict(bw=0), dict(bw=10)]
    for out in (0, 2.5, 7.5, 10):
        cases.append(dict(out=out))
    return cases


def run_grid(path):
    cases = grid_cases(); H = []
    for i, c in enumerate(cases):
        f, h = response(ik_sets(**c))
        H.append(np.interp(FREQS, f, h.real) + 1j * np.interp(FREQS, f, h.imag))
        print(f"{i + 1}/{len(cases)} {c}  1k {20*np.log10(abs(H[-1][np.argmin(abs(FREQS-1000))])):+.2f} dB", flush=True)
    np.savez(path, freqs=FREQS, H=np.array(H), cases=json.dumps(cases))


def sweep_cases():
    cases = []
    for k in (1, 2, 3, 4, 6, 7, 8, 9):
        cases += [dict(lb=k, cps=60), dict(la=k, cps=60), dict(hb=k, kcs=8, bw=5), dict(ha=k, sel=10), dict(hb=10, kcs=8, bw=k)]
    cases += [dict(lb=k, cps=30) for k in (1, 3, 6, 9)] + [dict(la=k, cps=100) for k in (1, 3, 6, 9)]
    cases += [dict(hb=k, kcs=16, bw=10) for k in (1, 3, 6, 9)] + [dict(ha=k, sel=20) for k in (1, 3, 6, 9)]
    return cases


def run_cases(cases, path):
    H = []
    for i, c in enumerate(cases):
        f, h = response(ik_sets(**c))
        H.append(np.interp(FREQS, f, h.real) + 1j * np.interp(FREQS, f, h.imag))
        print(f"{i + 1}/{len(cases)} {c}", flush=True)
    np.savez(path, freqs=FREQS, H=np.array(H), cases=json.dumps(cases))


def harmonics(f0, level_db, sets, seg=2.0):
    n = int(seg * FS); t = np.arange(n) / FS
    x = np.sqrt(2) * 10 ** (level_db / 20) * np.sin(2 * np.pi * f0 * t)
    y = render(x, sets)[n // 2:]
    tt = np.arange(len(y)) / FS
    a = [2 * abs(np.mean(y * np.exp(-2j * np.pi * k * f0 * tt))) for k in (1, 2, 3, 4, 5)]
    return [20 * np.log10(a[k] / a[0] + 1e-12) for k in range(1, 5)], 20 * np.log10(a[0] / (np.sqrt(2) * 10 ** (level_db / 20)))


def thd_table(extra=()):
    for f0 in (117, 1013, 4987):
        for lv in (-36, -30, -24, -18, -12, -9, -6, -3, 0):
            h, g = harmonics(f0, lv, ik_sets(**dict(extra)))
            print(f"{f0:5d} Hz {lv:+4d} dBFS rms  gain {g:+6.2f}  H2 {h[0]:+6.1f} H3 {h[1]:+6.1f} H4 {h[2]:+6.1f} H5 {h[3]:+6.1f} dBc", flush=True)


def puig_sets(lb=0, la=0, cps=30, hb=0, bw=5, kcs=12, ha=0, sel=10, out=None):
    """Waves PuigTec EQP1A (mono AU). Its AU has no LowBoost parameter: LowBoost_0..10 are aliases of that dial,
    normalised 0..1 = dial 0..11 (HiBoost_3 = #5/11 renders exactly HiBoost 5). Mains (hum) off."""
    return ["Mains=Off", f"LowFrequency={cps}Hz", f"LowBoost_0=#{lb / 11:.6f}", f"LowAtten={la}", f"HiFrequency={kcs}KHz",
            f"HiBoost={hb}", f"Bandwidth={bw}", f"AttenSelect={sel}KHz", f"HiAtten={ha}"]


def run_target(name):
    """name = ik | puig: the grid + sweeps for one reference -> <name>_grid.npz, <name>_sweeps.npz."""
    global PLUG
    PLUG, sets = ("aufx,Tr09,Ikmm", ik_sets) if name == "ik" else ("aufx,P1AM,ksWV", puig_sets)
    for cases, tag in ((grid_cases(), "grid"), (sweep_cases(), "sweeps")):
        cases = [c for c in cases if name == "ik" or "out" not in c]
        H = []
        for i, c in enumerate(cases):
            f, h = response(sets(**c))
            H.append(np.interp(FREQS, f, h.real) + 1j * np.interp(FREQS, f, h.imag))
            print(f"{name} {tag} {i + 1}/{len(cases)} {c}", flush=True)
        np.savez(os.path.join(HERE, f"{name}_{tag}.npz"), freqs=FREQS, H=np.array(H), cases=json.dumps(cases))


if __name__ == "__main__":
    test = sys.argv[1] if len(sys.argv) > 1 else "flat"
    if test == "params":
        r = render(NOISE[:FS], ik_sets(lb=10, la=5, cps=100, hb=7, bw=3, kcs=16, ha=4, sel=5))
        print(open(os.path.join(CACHE, sorted(os.listdir(CACHE), key=lambda n: os.path.getmtime(os.path.join(CACHE, n)))[-1])).read()[:2000])
    if test == "puig":
        run_target("puig")
    if test == "sweeps":
        run_cases(sweep_cases(), os.path.join(HERE, "ik_sweeps.npz"))
    if test == "thd":
        thd_table(dict(a.split("=") for a in sys.argv[2:]) and {k: float(v) for k, v in (a.split("=") for a in sys.argv[2:])})
    if test == "grid":
        run_grid(os.path.join(HERE, "ik_grid.npz"))
    if test == "flat":
        f, h = response(ik_sets())
        for fq in (20, 50, 100, 300, 1000, 3000, 6000, 10000, 15000, 18000, 20000, 22000):
            i = np.argmin(abs(f - fq)); print(f"{fq:6d} Hz  {20*np.log10(abs(h[i])):+7.2f} dB  {np.degrees(np.angle(h[i])):+7.1f} deg")
