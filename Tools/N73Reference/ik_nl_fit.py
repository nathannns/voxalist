"""IK EQ-73 preamp curves (Line, Mic) from ik_nl.npz: complex H1..H9 at 1013 Hz, 49 levels (-40..+8 dBFS RMS).
The preamp's linear low end is divided out first. The curve is free-form: its slope is piecewise linear on fixed knots (so the curve is piecewise quadratic, C1), separately
for x > 0 and x < 0, y(0) = 0. After it sits IK's level-independent even term (H2 -62 dBc at every level, EQ in or out:
it follows the EQ), modelled as r |y| (DC removed in the module); r is fitted on the clean levels.
Checked on the 117 Hz levels (the curve is memoryless). -> ik_nl.json   python3 ik_nl_fit.py"""
import json, os, numpy as np
from scipy.optimize import least_squares
d = np.load("ik_nl.npz"); LV = d["levels"]
_pre = np.exp(json.load(open("ik_base.json"))["pre"])


def pre_response(f):
    """The preamp's linear low end (ik_base_fit.py), divided out of the data: the curve sits before it."""
    w = 1j * f / 10.0; c = _pre
    return (((c[0] * w + c[1]) * w + c[2]) * w + c[3]) / (((w + c[4]) * w + c[5]) * w + c[6])


def data(key, f0):
    return d[key] / pre_response(f0 * np.arange(1, 10))[None, :]
N = 1024; TH = 2 * np.pi * np.arange(N) / N
KN = np.array([0, 0.01, 0.02, 0.03, 0.04, 0.045, 0.05, 0.055, 0.06, 0.065, 0.07, 0.075, 0.08, 0.09, 0.1, 0.13, 0.16, 0.2, 0.25, 0.3, 0.35, 0.4, 0.45, 0.5, 0.55, 0.6, 0.65,
               0.7, 0.75, 0.8, 0.84, 0.88, 0.92, 0.96, 1.0, 1.05, 1.1, 1.2, 1.3, 1.45, 1.6, 1.8, 2.0, 2.3, 2.6, 3.0, 3.4, 3.8])


def curve(x, sp, sn):
    """Slopes sp (x > 0) / sn (x < 0) at the knots |x| = KN, linear in between; constant beyond the last knot."""
    out = np.empty_like(x)
    for s, sign in ((sp, 1.0), (sn, -1.0)):
        m = (x * sign) >= 0; ax = np.abs(x[m])
        # integral of the piecewise-linear slope from 0 to ax
        seg = np.concatenate([[0.0], np.cumsum(0.5 * (s[1:] + s[:-1]) * np.diff(KN))])
        i = np.clip(np.searchsorted(KN, ax, side="right") - 1, 0, len(KN) - 2)
        t = np.minimum(ax - KN[i], KN[i + 1] - KN[i]); slope_t = s[i] + (s[i + 1] - s[i]) * t / (KN[i + 1] - KN[i])
        y = seg[i] + 0.5 * (s[i] + slope_t) * t + s[-1] * np.maximum(ax - KN[-1], 0.0)
        out[m] = sign * y
    return out


def harm(fun, amps):
    x = amps[:, None] * np.sin(TH)[None, :]
    X = np.fft.rfft(fun(x), axis=1) * 2 / N
    return X[:, 1:10] / (amps[:, None] * -1j)


SYM = KN < 0.6


def unpack(p, sym=False):
    """sym: one slope for both sides below 0.6 (Line has no even part of its own before the clip)."""
    n = len(KN); sp, sn = np.exp(p[:n]), np.exp(p[n:2 * n])
    if sym: sn = np.where(SYM, sp, sn)
    return sp, sn


def fit(meas, amps, r, p0, sym=False):
    """dB error on H1..H6 (harmonics measured under -100 dBc only held under -95), phase on those over -80 dBc; 
    """
    mdb = 20 * np.log10(abs(meas) / abs(meas[:, :1]) + 1e-15)
    use = mdb[:, 1:6] > -100; ph = mdb[:, 1:6] > -80
    n = len(KN)
    def res(p):
        sp, sn = unpack(p, sym)
        m = harm(lambda x: (lambda y: y + r * np.abs(y))(curve(x, sp, sn)), amps)
        g = 20 * np.log10(abs(m[:, 0]) / abs(meas[:, 0])) * 10.0
        gp = np.angle(m[:, 0] / meas[:, 0]) * 57.3 * 0.5
        hd = 20 * np.log10(abs(m[:, 1:6]) / abs(m[:, :1]) + 1e-12) - mdb[:, 1:6]
        hp = np.angle(m[:, 1:6] / meas[:, 1:6]) * ph * 1.0
        smooth = 0.05 * np.concatenate([np.diff(p[:n], 2), np.diff(p[n:], 2)])
        quiet = np.maximum(0.0, 20 * np.log10(abs(m[:, 1:6]) / abs(m[:, :1]) + 1e-12) + 95.0)[~use]  # stays under -95 dBc
        return np.concatenate([g, gp, hd[use], hp.ravel(), smooth, quiet])
    return least_squares(res, p0, method="trf", max_nfev=600, x_scale=1.0).x


def report(name, p, meas, amps, r, lv, sym=False):
    sp, sn = unpack(p, sym)
    m = harm(lambda x: (lambda y: y + r * np.abs(y))(curve(x, sp, sn)), amps)
    db = lambda c: 20 * np.log10(abs(c) / abs(c[:, :1]) + 1e-15)
    err = db(m)[:, 1:6] - db(meas)[:, 1:6]; vis = db(meas)[:, 1:6] > -60
    gerr = 20 * np.log10(abs(m[:, 0]) / abs(meas[:, 0]))
    print(f"{name}: gain err max {abs(gerr).max():.3f} dB | H2..H6 (> -60 dBc) err rms {np.sqrt(np.mean(err[vis] ** 2)):.2f} max {abs(err[vis]).max():.2f} dB")
    return err, vis


if __name__ == "__main__":
    out = {"knots": KN.tolist()}
    line = data("line 1013", 1013.0); amps = np.sqrt(2) * 10 ** (LV / 20)
    clean = LV <= -16
    r = float(np.mean(abs(line[clean, 1]))) / (4 / (3 * np.pi))   # |sin| has H2 = 4 / (3 pi)
    out["r"] = r; print(f"r = {r:.4g}  (H2 {20 * np.log10(r * 4 / (3 * np.pi)):.1f} dBc)")
    for mode in ("line", "mic"):
        meas = data(f"{mode} 1013", 1013.0)
        prev = json.load(open("ik_nl.json"))[mode] if os.path.exists("ik_nl.json") else None
        p0 = np.log(np.concatenate([prev["sp"], prev["sn"]])) if prev else np.zeros(2 * len(KN))
        p = fit(meas, amps, r, p0, sym=mode == "line")
        err, vis = report(mode + " 1013", p, meas, amps, r, LV, mode == "line")
        report(mode + " 117 (check)", p, data(f"{mode} 117", 117.0), amps[::4], r, LV[::4], mode == "line")
        sp, sn = unpack(p, mode == "line")
        out[mode] = {"sp": sp.tolist(), "sn": sn.tolist()}
        for lv, e in zip(LV, err):
            if lv % 4 == 0 or lv > -6: print(f"   {lv:+4.0f} " + " ".join(f"{v:+6.2f}" for v in e))
    json.dump(out, open("ik_nl.json", "w"), indent=0)
