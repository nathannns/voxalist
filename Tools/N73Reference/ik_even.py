"""IK EQ-73's level-independent even term vs frequency (VNTG). Not a bare r |y| (that gives H4 / H6 14 / 21 dB under H2;
IK's sit ~7 / 11 dB under at 1 kHz) and not |y| through a filter (fits under ~300 Hz only): it is sgn(y) x a low-passed y
(one pole, ~3.5 kHz: the lag turns the |sin| shape sawtooth-like as f0 rises) through a fixed filter F (H2 -56 .. -68 dBc,
lowest near 300 Hz). Exactly level-independent (-30 vs -50 dBFS: 0.0 dB).
python3 ik_even.py [render] [fit]   -> ik_even.npz, ik_even.json (lpHz; F = (b2 s^2 + b1 s + b0) / (s^3 + a2 s^2 + a1 s + a0),
s / (2 pi 1 kHz), ln of the coefficients: a biquad x one pole at 15..40 kHz, so it falls above the audio band)"""
import json, os, sys, numpy as np
from scipy.optimize import least_squares
import ik_probe as I, n73_probe as P
HERE = os.path.dirname(os.path.abspath(__file__)); FS = P.FS
F0 = np.round(np.geomspace(15, 8000, 28), 2)
NPZ = os.path.join(HERE, "ik_even.npz")


def measure(f0, lv=-30.0, sets=None, seg=3.0):
    """Complex harmonics 1..8 of a sine (Blackman-Harris DFT at the exact frequencies), each over the fundamental."""
    n = int(seg * FS); t = np.arange(n) / FS; a = np.sqrt(2) * 10 ** (lv / 20)
    y = P.render(a * np.sin(2 * np.pi * f0 * t), sets or I.ik(eq=False), I.PLUG)[n // 3:]
    tt = (np.arange(len(y)) + n // 3) / FS; w = np.blackman(len(y))
    h = np.array([np.sum(w * y * np.exp(-2j * np.pi * k * f0 * tt)) for k in range(1, 9)])
    return h / h[0]


def render():
    np.savez(NPZ, f0=F0, H=np.array([measure(f) for f in F0]), H50=np.array([measure(f, -50.0) for f in F0[::3]]))


NT = 2048; T = np.arange(NT) * 2 * np.pi / NT; NS = (2, 4, 6, 8)


def shape(lp_hz, f0):
    """Harmonics 2..8 of sgn(sin) x the one-pole low-passed sine, unit amplitude."""
    g = 1 / np.hypot(1, f0 / lp_hz); th = -np.arctan(f0 / lp_hz)
    s = np.fft.rfft(g * np.sin(T + th) * np.sign(np.sin(T))) / (NT / 2)
    return np.array([s[n] for n in NS])


def rat(p, f):
    s = 1j * f / 1000.0; b2, b1, b0, a2, a1, a0 = np.exp(np.clip(p, -60, 60))
    return (b2 * s ** 2 + b1 * s + b0) / (s ** 3 + a2 * s ** 2 + a1 * s + a0)


def fit():
    """F = a biquad (b2 s^2 + b1 s + b0) / (s^2 + a1 s + a0) x a pole held to 15..40 kHz (IK sits in a 48 kHz host; free,
    the pole runs off and F stays flat to the module's Nyquist), multiplied out into the strictly proper cubic."""
    d = np.load(NPZ); F0, H = d["f0"], d["H"]
    pts = [(i, k, n) for i, f0 in enumerate(F0) for k, n in enumerate(NS) if n * f0 < 20000]
    meas = np.array([abs(H[i][n - 1]) for i, k, n in pts]); idx = sorted(set(i for i, _, _ in pts))
    def cubic(p):  # p = ln { lp, b2, b1, b0, a1, a0, pole kHz } -> ln of the cubic's { b2, b1, b0, a2, a1, a0 } (pole p6 folded in)
        b2, b1, b0, a1, a0, wp = np.exp(p[1:])
        return np.log([b2 * wp, b1 * wp, b0 * wp, a1 + wp, a0 + a1 * wp, a0 * wp])
    def res(p):
        Hn = {i: shape(np.exp(p[0]), F0[i]) for i in idx}; c = cubic(p)
        return 20 * np.log10(np.array([abs(Hn[i][k]) * abs(rat(c, n * F0[i])) for i, k, n in pts]) / meas)
    lo = np.r_[np.log(500), [-40] * 5, np.log(15.0)]; hi = np.r_[np.log(20000), [40] * 5, np.log(40.0)]
    best = None; rng = np.random.default_rng(5)
    for q0 in (2500, 3500, 5000):
        for _ in range(30):
            p0 = np.clip(np.r_[np.log(q0), rng.normal(0, 2, 5) + np.r_[np.log(2e-3), 0, 0, 0, 0], np.log(rng.uniform(16, 39))], lo + 1e-6, hi - 1e-6)
            r = least_squares(res, p0, bounds=(lo, hi), max_nfev=500)
            if np.all(np.roots(np.r_[1, np.exp(r.x[4:6])]).real < 0) and (best is None or r.cost < best.cost): best = r
    print(f"pole {np.exp(best.x[6]):.1f} kHz")
    save(np.r_[best.x[0], cubic(best.x)], best.fun)


def save(x, e):
    print(f"low-pass {np.exp(x[0]):.0f} Hz; H2..H8 vs IK (30 Hz .. 20 kHz) {np.sqrt(np.mean(e ** 2)):.2f} dB rms, {abs(e).max():.2f} worst")
    print("F (dB):", " ".join(f"{f}:{20 * np.log10(abs(rat(x[1:], f))):+.1f}" for f in (30, 300, 1000, 3000, 10000, 20000, 88000, 400000)))
    json.dump({"lpHz": float(np.exp(x[0])), "F": x[1:].tolist()}, open(os.path.join(HERE, "ik_even.json"), "w"))


if __name__ == "__main__":
    for a in sys.argv[1:] or ["render", "fit"]:
        {"render": render, "fit": fit}[a]()
