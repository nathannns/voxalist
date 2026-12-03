"""Fit each Scheps 73 band (the section alone, divided out of the measurement) with analog sections:
mid = one biquad K (s^2 + wz/Qz s + wz^2)/(s^2 + wp/Qp s + wp^2); low / high = that biquad x a first-order pair (s + wa)/(s + wb).
Least squares on log|H| (dB) and phase, 20 Hz..20 kHz; fitted along the gain path +15 -> -15, each fit seeding the next.
python3 eq_fit.py [show | fit]"""
import json, sys, numpy as np
from scipy.optimize import least_squares
d = np.load("s73_dense.npz"); F = d["freqs"]; H = d["H"]; CASES = json.loads(str(d["cases"]))
IDX = {json.dumps(c, sort_keys=True): i for i, c in enumerate(CASES)}
get = lambda **c: H[IDX[json.dumps(c, sort_keys=True)]]
M = (F >= 20) & (F <= 20000)
TP = 2 * np.pi
G = (-15, -13.5, -12, -10.5, -9, -7.5, -6, -4.5, -3, -1.5, 0, 1.5, 3, 4.5, 6, 7.5, 9, 10.5, 12, 13.5, 15)


def model(p, f, kind):
    s = 1j * TP * f
    wz, wp, qz, qp = np.exp(p[:4]); h = np.exp(p[4]) * (s * s + wz / qz * s + wz * wz) / (s * s + wp / qp * s + wp * wp)
    if kind != "mid":
        wa, wb = np.exp(p[5:7]); h = h * (s + wa) / (s + wb)
    return h


def lo_hi(kind):
    n = 5 if kind == "mid" else 7
    lo = np.full(n, np.log(TP * 3.0)); hi = np.full(n, np.log(TP * 80000.0))
    lo[2:4], hi[2:4] = np.log(0.05), np.log(20.0); lo[4], hi[4] = -4.0, 4.0
    return lo, hi


def fit_one(h, kind, p0, reg=0.0):
    lo, hi = lo_hi(kind)
    anchor = np.array(p0, float)
    def res(p):
        e = np.log(model(p, F[M], kind) / h[M])
        return np.concatenate([e.real * 8.686, np.angle(np.exp(1j * e.imag)) * 57.3 * 0.05, reg * (p - anchor)])
    r = least_squares(res, np.clip(p0, lo + 1e-9, hi - 1e-9), bounds=(lo, hi), method="trf", x_scale="jac", max_nfev=3000)
    e = 20 * np.log10(abs(model(r.x, F[M], kind) / h[M]))
    return r.x, np.sqrt(np.mean(e ** 2)), abs(e).max()


def seeds(kind, f0):
    w = np.log(TP * f0); out = []
    for a in (-1.0, -0.4, 0.0, 0.4, 1.0):
        for b in (-1.0, -0.4, 0.0, 0.4, 1.0):
            for q in (-0.7, 0.0, 0.7):
                p = [w + a, w + b, q, q, 0.0]
                if kind != "mid": p += [w + a - 0.7, w + b - 0.7]
                out.append(np.array(p))
    return out


def band_targets():
    flat = get(); loff = get(lon=False); hoff = get(hon=False)
    T = {}
    for lf in (35, 60, 110, 220):
        T[("low", lf)] = {g: (get(lf=lf, lg=g) if g else (flat if lf == 110 else get(lf=lf))) / loff for g in G}
    for mf in (0.36, 0.7, 1.6, 3.2, 4.8, 7.2, 10):
        T[("mid", mf)] = {g: (get(mf=mf, mg=g) if g else flat) / flat for g in G if g}
    T[("high", 12)] = {g: (get(hg=g) if g else flat) / hoff for g in G}
    return T


def fit_band(kind, pos, curves, start=None):
    """Multi-start at one end of the gain path, then walk it with a small continuity penalty (the low shelf has
    near-equivalent pole/zero assignments; the penalty keeps the track on one), then polish without it."""
    f0 = pos * 1000.0 if kind != "low" else pos
    path = sorted(curves, reverse=True)
    g0 = start if start is not None else path[0]
    best = min((fit_one(curves[g0], kind, s) for s in seeds(kind, f0)), key=lambda r: r[1])
    rows = {g0: best}
    i0 = path.index(g0)
    for direction in (path[i0 + 1:], path[:i0][::-1]):
        p = best[0]
        for g in direction:
            r = fit_one(curves[g], kind, p, reg=0.5)
            r = fit_one(curves[g], kind, r[0], reg=0.02)
            rows[g] = r; p = r[0]
    return rows


if __name__ == "__main__" and "fit" in sys.argv:
    T = band_targets(); out = {}
    for (kind, pos), curves in T.items():
        if len(sys.argv) > 2 and kind != sys.argv[2]: continue
        rows = fit_band(kind, pos, curves, 13.5 if kind == "low" else None)
        out[f"{kind} {pos}"] = {g: r[0].tolist() for g, r in rows.items()}
        print(kind, pos, "rms/worst dB:", " ".join(f"{g:+.0f}:{rows[g][1]:.3f}/{rows[g][2]:.2f}" for g in sorted(rows)), flush=True)
    json.dump(out, open(f"eq_sections{'_' + sys.argv[2] if len(sys.argv) > 2 else ''}.json", "w"), indent=0)
