"""IK EQ-73 Low x High interaction (VNTG): with both set, the response is not the product of the single sections
(up to ~1.4 dB at +-15 / +-15, centred 0.4-1.5 kHz). Per Low position: two bells of fixed shape (shared over the grid),
gains per (Low gain, High gain) knot, -16..16 in 3.2 dB steps; bilinear in between. -> ik_lh.json
python3 ik_lh.py [render] [fit] [check]"""
import json, os, sys, numpy as np
from scipy.optimize import least_squares
import ik_probe as I, n73_probe as P
HERE = os.path.dirname(os.path.abspath(__file__))
K = [round(-16 + 3.2 * i, 1) for i in range(11)]
LF = (35, 60, 110, 220)
NPZ = os.path.join(HERE, "ik_lh.npz")
F = P.FREQS; M = (F >= 40) & (F <= 20000); f = F[M]  # under ~40 Hz a -16 dB Low cut leaves too little signal


def resp(**c):
    fr, h = I.response(I.ik(**c)); return P.interp(fr, h)


def render():
    D = {"base": resp()}
    D.update({f"h {hg}": resp(hg=hg) for hg in K if hg})
    for lf in LF:
        for lg in K:
            D[f"l {lf} {lg}"] = resp(lf=lf, lg=lg)
            for hg in K:
                if hg: D[f"lh {lf} {lg} {hg}"] = resp(lf=lf, lg=lg, hg=hg)
        print("rendered", lf, flush=True)
    np.savez(NPZ, **D)


def bell(fc, Q, g, fr=f):
    A = 10 ** (g / 40); s = 1j * fr / fc
    return (s * s + s * A / Q + 1) / (s * s + s / (A * Q) + 1)


def corr(shape, gains, fr=f):
    return bell(shape[0], shape[1], gains[0], fr) * bell(shape[2], shape[3], gains[1], fr)


def target(D, lf, lg, hg):  # combined over the product of the singles
    return (D[f"lh {lf} {lg} {hg}"] * D["base"] / D[f"l {lf} {lg}"] / D[f"h {hg}"])[M]


def fit():
    D = np.load(NPZ); out = {}
    keys = [(lg, hg) for lg in K for hg in K if hg]
    for lf in LF:
        E = np.array([target(D, lf, lg, hg) for lg, hg in keys])
        def res(p):
            sh = np.exp(p[:4]); G = p[4:].reshape(len(keys), 2)
            r = np.log(np.array([corr(sh, G[i]) for i in range(len(keys))]) / E)
            # magnitude in dB, a little phase, and a light pull on the gains (two near-equal bells trade gain freely)
            return np.concatenate([(r.real * 8.686).ravel(), (r.imag * 57.3 * 0.1).ravel(), 0.02 * p[4:]])
        best = None
        for s0 in ([950, 0.7, 300, 0.8], [1300, 0.5, 400, 0.7]):
            g0 = np.array([[-np.sign(hg) * abs(lg) / 15, np.sign(hg) * abs(lg) / 40] for lg, hg in keys])
            r = least_squares(res, np.concatenate([np.log(s0), g0.ravel()]), max_nfev=300)
            if best is None or r.cost < best.cost: best = r
        sh = np.exp(best.x[:4]); G = best.x[4:].reshape(len(keys), 2)
        err = [abs(20 * np.log10(abs(corr(sh, G[i]) / E[i]))).max() for i in range(len(keys))]
        prod = [abs(20 * np.log10(abs(E[i]))).max() for i in range(len(keys))]
        print(f"{lf} Hz: bells {sh[0]:.0f} Hz Q {sh[1]:.2f} / {sh[2]:.0f} Hz Q {sh[3]:.2f}; product off by {max(prod):.2f} dB -> "
              f"{max(err):.2f} worst, {np.median(err):.2f} median", flush=True)
        table = np.zeros((len(K), len(K), 2))
        for (lg, hg), g in zip(keys, G): table[K.index(lg), K.index(hg)] = g
        out[str(lf)] = {"shape": sh.tolist(), "gains": table.tolist()}
    json.dump(out, open(os.path.join(HERE, "ik_lh.json"), "w"))


def gains_at(t, lg, hg):  # bilinear in the knots (as the module does)
    G = np.array(t["gains"]); u = (np.clip(lg, -16, 16) + 16) / 3.2; v = (np.clip(hg, -16, 16) + 16) / 3.2
    i, j = min(int(u), 9), min(int(v), 9); a, b = u - i, v - j
    return (1 - a) * (1 - b) * G[i, j] + a * (1 - b) * G[i + 1, j] + (1 - a) * b * G[i, j + 1] + a * b * G[i + 1, j + 1]


def check():
    """Off-grid settings: the product of the singles x the interpolated correction vs IK."""
    t = json.load(open(os.path.join(HERE, "ik_lh.json")))
    base = resp()
    for lf in LF:
        row = []
        for lg, hg in ((14.5, -14.5), (-14.5, 14.5), (10.4, 7.0), (-5.0, -11.0), (15.0, 15.0), (-15.0, -9.0), (8.0, -2.0)):
            h = resp(lf=lf, lg=lg, hg=hg); e = h * base / resp(lf=lf, lg=lg) / resp(hg=hg)
            c = corr(t[str(lf)]["shape"], gains_at(t[str(lf)], lg, hg), F)
            row.append(f"{lg:+.1f}/{hg:+.1f}: {abs(20 * np.log10(abs(e[M]))).max():.2f}->{abs(20 * np.log10(abs(e[M] / c[M]))).max():.2f}")
        print(lf, "  ".join(row), flush=True)


if __name__ == "__main__":
    for a in sys.argv[1:] or ["render", "fit", "check"]:
        {"render": render, "fit": fit, "check": check}[a]()
