"""IK EQ-73 fixed responses: the preamp (EQ out) low end, one 3rd-order rational in s / (2 pi 10 Hz); the EQ-in response's
low part (EQ in, Low off, High 0, over EQ out), one 3rd-order rational in s / (2 pi 30 Hz) (its high part: ik_hf_fit.py).
Also renders ik_hf96.npz (EQ in over out at a 96 kHz host, to 40 kHz) for ik_hf_fit.py: IK's roll-off above 20 kHz is part of
its model (the same below 22 kHz at 48 and 96 kHz), and the module runs at >= 176.4 kHz.
Low end from ik_lf.npz (0.09 Hz, from 8 Hz: below it the rectifier's own low end swamps the attenuated signal), the rest from ik_dense.npz. Pure delay (~5 us) taken out of the EQ-in phase. -> ik_base.json"""
import json, numpy as np
from scipy.optimize import least_squares
import shelf_fit as S
from ik_data import F, M, get
TP = 2 * np.pi
lf = np.load("ik_lf.npz"); fl = lf["f"]
pick = lambda f, lo, hi, n: np.unique([np.argmin(abs(f - x)) for x in np.geomspace(lo, hi, n)])
il = pick(fl, 8.0, 300.0, 120); idn = np.where(F > 300)[0]
fq = np.concatenate([fl[il], F[idn]])
pre = np.concatenate([lf["eqoff"][il], get(eq=False)[idn]])
base = np.concatenate([(lf["eqon"] / lf["eqoff"])[il], (get() / get(eq=False))[idn]])


def hf96():
    """EQ in over EQ out at a 96 kHz host, 300 Hz .. 40 kHz (cached in ik_hf96.npz)."""
    import os, re, subprocess, tempfile
    from scipy.io import wavfile
    from scipy import signal
    import ik_probe as I, n73_probe as P
    if not os.path.exists("ik_hf96.npz"):
        fs = 96000; tmp = tempfile.mkdtemp(); x = np.random.default_rng(3).standard_normal(8 * fs) * 10 ** (-30 / 20)
        xp = np.concatenate([np.zeros(fs // 2), x, np.zeros(fs // 10)]).astype(np.float32)
        wavfile.write(f"{tmp}/in.wav", fs, np.stack([xp, xp], 1)); hs = {}
        for k, s in (("on", I.ik()), ("off", I.ik(eq=False))):
            r = subprocess.run([P.HOST, I.PLUG, *[a for q in s for a in ("--set", q)], "--in", f"{tmp}/in.wav", "--out", f"{tmp}/{k}.wav"],
                               capture_output=True, text=True)
            lat = int(re.search(r"latency (\d+)", r.stdout).group(1))
            y = wavfile.read(f"{tmp}/{k}.wav")[1][:, 0].astype(float)[lat + fs // 2: lat + fs // 2 + len(x)]
            f, sxy = signal.csd(x, y, fs, nperseg=16384); _, sxx = signal.welch(x, fs, nperseg=16384); hs[k] = sxy / sxx
        np.savez("ik_hf96.npz", f=f, h=hs["on"] / hs["off"])
    z = np.load("ik_hf96.npz"); f = z["f"]; i = np.unique([np.argmin(abs(f - v)) for v in np.geomspace(300, 40000, 160)])
    return f[i], z["h"][i]


# the EQ-in path's pure delay (phase linear in f above 3 kHz)
m = fq > 3000
tau = -np.sum(np.unwrap(np.angle(base[m])) * TP * fq[m]) / np.sum((TP * fq[m]) ** 2)
base = base * np.exp(1j * TP * fq * tau)
print(f"EQ-in delay {tau * 1e6:.2f} us")


def fitrat(target, w0s, n_seeds=80, fmin=0.0, fmax=1e9, p0=None):
    k = len(w0s); mm = (fq >= fmin) & (fq <= fmax)
    def model(p):
        h = np.ones(mm.sum(), complex)
        for j, w0 in enumerate(w0s): h = h * S.rat(p[7 * j: 7 * j + 7], fq[mm], w0)
        return h
    def res(p):
        e = np.log(model(p) / target[mm])
        return np.concatenate([e.real * 8.686, np.angle(np.exp(1j * e.imag)) * 57.3 * 0.05])
    rng = np.random.default_rng(5); best = None
    starts = [rng.normal(0, 1.2, 7 * k) for _ in range(n_seeds)] + ([p0] if p0 is not None else [])
    for s0 in starts:
        r = least_squares(res, s0, method="trf", max_nfev=4000)
        e = 20 * np.log10(abs(model(r.x) / target[mm]))
        q = (r.x, np.sqrt(np.mean(e ** 2)), abs(e).max())
        if (best is None or q[1] < best[1]) and all(S.hurwitz(r.x[7 * j: 7 * j + 7]) for j in range(k)): best = q
    return best


out = {}
r = fitrat(pre, [TP * 10.0]); out["pre"] = r[0].tolist(); print(f"preamp low end: rms {r[1]:.3f} worst {r[2]:.2f} dB")
# EQ-in: the low part here (<= 400 Hz, its top asymptote free); the high part is ik_hf_fit.py's (run it after this).
lo = fitrat(base, [TP * 30.0], fmin=0.0, fmax=400.0)
out["base"] = lo[0].tolist(); print(f"EQ-in low part: rms {lo[1]:.3f} worst {lo[2]:.2f} dB")
hf96()  # the 96 kHz render ik_hf_fit.py fits
old = json.load(open("ik_base.json")) if __import__("os").path.exists("ik_base.json") else {}
if "eqHigh" in old: out["eqHigh"] = old["eqHigh"]
json.dump(out, open("ik_base.json", "w"), indent=0)
