"""Low / High shelves and the high-pass as 3rd-order rationals in s' = s / w0 (w0 = 2 pi x the position's frequency):
H = (b3 s'^3 + b2 s'^2 + b1 s' + b0) / (s'^3 + a2 s'^2 + a1 s' + a0), every coefficient > 0 (fitted as logs), so the
representation is unique and the coefficients move smoothly with gain (linear interpolation between the 1.5 dB knots).
python3 shelf_fit.py -> shelf_coeffs.json"""
import json, numpy as np
from scipy.optimize import least_squares
from eq_fit import F, M, get, G, band_targets
TP = 2 * np.pi


def rat(p, f, w0, hp=False):
    s = 1j * TP * f / w0
    if hp:  # 3rd-order high-pass x a first-order shelf pair (s' + wa) / (s' + wb)
        lk, a2, a1, a0, wa, wb = p
        return np.exp(lk) * s ** 3 * (s + np.exp(wa)) / ((s ** 3 + np.exp(a2) * s ** 2 + np.exp(a1) * s + np.exp(a0)) * (s + np.exp(wb)))
    else:
        b3, b2, b1, b0, a2, a1, a0 = p
        num = np.exp(b3) * s ** 3 + np.exp(b2) * s ** 2 + np.exp(b1) * s + np.exp(b0)
    return num / (s ** 3 + np.exp(a2) * s ** 2 + np.exp(a1) * s + np.exp(a0))


def fit(h, w0, p0, hp=False, reg=0.0):
    anchor = np.array(p0, float)
    def res(p):
        e = np.log(rat(p, F[M], w0, hp) / h[M])
        return np.concatenate([e.real * 8.686, np.angle(np.exp(1j * e.imag)) * 57.3 * 0.05, reg * (p - anchor)])
    r = least_squares(res, p0, method="trf", x_scale=1.0, max_nfev=5000)
    e = 20 * np.log10(abs(rat(r.x, F[M], w0, hp) / h[M]))
    return r.x, np.sqrt(np.mean(e ** 2)), abs(e).max()


def hurwitz(p):
    a2, a1, a0 = np.exp(p[-3:])
    return a2 * a1 > a0


def seeds():
    rng = np.random.default_rng(3)
    return [rng.normal(0, 1.2, 7) for _ in range(60)]


if __name__ == "__main__":
    T = band_targets(); out = {}
    for key in [k for k in T if k[0] in ("low", "high")]:
        kind, pos = key
        w0 = TP * (pos * 1000.0 if kind == "high" else pos)
        curves = dict(T[key])
        if kind == "low":  # Scheps adds a pure ~16 us delay at Low +15 only (phase vs +13.5 linear in f): take it out
            r = curves[15] / curves[13.5]; m = (F > 3000) & (F < 20000)
            tau = -np.sum(np.unwrap(np.angle(r[m])) * TP * F[m]) / np.sum((TP * F[m]) ** 2)
            curves[15] = curves[15] * np.exp(1j * TP * F * tau)
            print(f"  {key}: +15 delay {tau * 1e6:.1f} us", flush=True)
        best = min((fit(curves[12], w0, s) for s in seeds()), key=lambda r: r[1])
        rows = {12: best}
        for path in ([g for g in sorted(curves, reverse=True) if g < 12], [13.5, 15]):
            p = best[0]
            for g in path:
                cands = [fit(curves[g], w0, p, reg=r) for r in (0.0, 0.05)]
                r = min(cands, key=lambda q: q[1] + 0.01 * np.sum((q[0] - p) ** 2))
                rows[g] = r; p = r[0]
        out[f"{kind} {pos}"] = {g: rows[g][0].tolist() for g in rows}
        stable = all(hurwitz(np.array(v)) for v in out[f"{kind} {pos}"].values())
        print(kind, pos, "stable" if stable else "UNSTABLE", " ".join(f"{g:+.0f}:{rows[g][1]:.3f}/{rows[g][2]:.2f}" for g in sorted(rows)), flush=True)
    for hpf in (50, 80, 160, 300):
        h = get(hpf=hpf) / get(); w0 = TP * hpf
        m = M & (F > hpf * 0.25)
        best = None
        for s in [np.array([0.0, a, b, 0.0, c, c + 0.3]) for a in (-0.5, 0.5, 1.0) for b in (-0.5, 0.5, 1.0) for c in (-1.0, 0.0, 1.0)]:
            def res(p):
                e = np.log(rat(p, F[m], w0, True) / h[m])
                return np.concatenate([e.real * 8.686, np.angle(np.exp(1j * e.imag)) * 57.3 * 0.05])
            r = least_squares(res, s, method="trf", max_nfev=4000)
            e = 20 * np.log10(abs(rat(r.x, F[m], w0, True) / h[m]))
            if best is None or np.sqrt(np.mean(e ** 2)) < best[1]: best = (r.x, np.sqrt(np.mean(e ** 2)), abs(e).max())
        out[f"hpf {hpf}"] = best[0].tolist()
        print("hpf", hpf, f"{best[1]:.3f}/{best[2]:.2f}", np.round(np.exp(best[0]), 4), flush=True)
    json.dump(out, open("shelf_coeffs.json", "w"), indent=0)
