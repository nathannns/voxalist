"""PreAmp curves of Scheps 73 from s73_nl.npz (nl_measure.py): complex harmonics H1..H9 at 1 kHz, 17 levels.
Normal positions: y = x + c (sqrt(x^2 + e1^2) - e1) + e x (1 - e2 / sqrt(x^2 + e2^2))
  (soft rectifier: H2 rises then holds a fixed dBc, H4 14 dB under it; saturating expansion: gain step, odd hump).
Drive: y = rail(G x + f1(x) - x), the same family as f1 (shared), G = 5 dB per step from -20 M, an asymmetric rail
  u / (1 + |u / a|^p)^(1/p) with a = a+ / a-.  Writes nl_fit.json (params + C++ table text). python3 nl_fit.py"""
import json, numpy as np
from scipy.optimize import least_squares
d = np.load("s73_nl.npz"); LAB = json.loads(str(d["labels"])); LV = d["levels"]; C = d["C"]
N = 2048; TH = 2 * np.pi * np.arange(N) / N; AMP = np.sqrt(2) * 10 ** (LV / 20)
F0 = 1000.0; K = np.arange(1, 10)
# Scheps' 10 Hz all-pass (lead 1st order x 2nd order Q 1) and a small fractional delay, taken out of the data.
def ap(f):
    s = 1j * f / 10.0
    return (s - 1) / (s + 1) * (s * s - s + 1) / (s * s + s + 1)
TAU = 0.83e-6
CC = C / (ap(K * F0) * np.exp(-2j * np.pi * K * F0 * TAU))[None, None, :]


def harm(fun, amps):
    x = amps[:, None] * np.sin(TH)[None, :]
    X = np.fft.rfft(fun(x), axis=1) * 2 / N
    return X[:, 1:10] / amps[:, None]


def soft(x, c, e1, e, e2, p1=2.0, p2=2.0):
    """c ((|x|^p1 + e1^p1)^(1/p1) - e1) + e x (1 - e2 / (|x|^p2 + e2^p2)^(1/p2)): p = 2 is the square-root knee."""
    ax = np.abs(x)
    return x + c * ((ax ** p1 + e1 ** p1) ** (1 / p1) - e1) + e * x * (1 - e2 / (ax ** p2 + e2 ** p2) ** (1 / p2))


def resid(model, meas):
    floor = 1e-5 * abs(meas[:, :1])
    r = (model - meas) / (abs(meas) + floor)
    r[:, 0] *= 30.0  # the fundamental (gain) matters most: ~0.03 dB per unit
    return np.concatenate([r.real.ravel(), r.imag.ravel()])


if __name__ == "__main__":
    out = {"normal": {}, "drive": None}
    prev = np.array([np.log(1e-3), np.log(0.02), np.log(1e-4), np.log(0.02), np.log(2.0), np.log(2.0)])
    for name in [l for l in LAB if not l.startswith("drive")]:
        meas = CC[LAB.index(name)]
        def f(p): return resid(harm(lambda x: soft(x, *np.exp(p)), AMP), meas)
        old = out["normal"].get(name)
        best = None
        for p0 in [prev] + [np.array([a, b, cc, dd, np.log(2.0), np.log(2.0)]) for a in (-9, -5, -2) for b in (-5, -3.5) for cc in (-12, -6, -3) for dd in (-5, -3.5)]:
            r = least_squares(f, p0, method="trf", bounds=([-30, -9, -30, -9, np.log(1.0), np.log(1.0)], [2, 2, 2, 2, np.log(8.0), np.log(8.0)]), max_nfev=400)
            if best is None or r.cost < best.cost: best = r
        prev = best.x
        m = harm(lambda x: soft(x, *np.exp(best.x)), AMP)
        db = lambda c: 20 * np.log10(abs(c) / abs(c[:, :1]) + 1e-15)
        err = db(m)[:, 1:5] - db(meas)[:, 1:5]; gerr = 20 * np.log10(abs(m[:, 0]) / abs(meas[:, 0]))
        vis = db(meas)[:, 1:5] > -125
        print(f"{name:5s} " + " ".join(f"{v:.4g}" for v in np.exp(best.x)) + " "
              f"| gain err max {abs(gerr).max():.3f} dB | H2..H5 err (visible) rms {np.sqrt(np.mean(err[vis] ** 2)):.2f} max {abs(err[vis]).max():.2f} dB", flush=True)
        out["normal"][name] = np.exp(best.x).tolist()
    json.dump(out, open("nl_fit.json", "w"))
