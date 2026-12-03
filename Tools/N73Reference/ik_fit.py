"""IK EQ-73 (VNTG) section fits, same forms as the Scheps ones (eq_fit.py / shelf_fit.py), from ik_dense.npz:
mid bells per position / 1.6 dB knot (-16 .. 16, IK's range), low / high shelves as 3rd-order rationals, HPF (3rd order x shelf pair), and the
fixed EQ-in response (EQ in, Low off, High 0 vs EQ out) as two 3rd-order rationals. -> ik_coeffs.json"""
import json, os, numpy as np
from scipy.optimize import least_squares
import eq_fit as E, shelf_fit as S
from ik_data import F, M, get, G
TP = 2 * np.pi
B = get()
out = {}

# Mid: relative to the default (Presence at 0 is exactly flat).
for mf in (0.36, 0.7, 1.6, 3.2, 4.8, 7.2):
    curves = {g: get(mf=mf, mg=g) / B for g in G if g}
    rows = E.fit_band("mid", mf, curves)
    out[f"mid {mf:g}"] = {g: r[0].tolist() for g, r in rows.items()}
    print("mid", mf, "rms/worst:", " ".join(f"{g:+.0f}:{rows[g][1]:.3f}/{rows[g][2]:.2f}" for g in sorted(rows)), flush=True)

# Low (Off is a real off; 0 dB is not flat) and High (always in: its 0 dB response is part of the EQ-in base, so High
# is fitted relative to High 0 and its 0 knot is exactly flat).
PREV = json.load(open("ik_coeffs.json")) if os.path.exists("ik_coeffs.json") else {}


def end_knot(g, inner, rows, curves, between, w0):
    """+-16: candidates from the +-14.4 knot (and its outward extrapolation) at several anchor strengths; the knot serves the
    interpolation too, so it is scored on IK's in-between render (+-15.2) where there is one, else on continuity."""
    a = rows[inner][0]; ext = 2 * a - rows[round(inner - np.sign(inner) * 1.6, 1)][0]
    cands = [S.fit(curves[g], w0, p0, reg=r) for p0 in (a, ext) for r in (0.0, 0.05, 0.2, 0.5)]
    mid = round(0.5 * (g + inner), 1)
    def score(q):
        if mid in between:
            e = 20 * np.log10(abs(S.rat(0.5 * (a + q[0]), F[M], w0) / between[mid][M]))
            return q[2] + abs(e).max()
        return q[1] + 0.01 * np.sum((q[0] - a) ** 2)
    return min(cands, key=score)


def shelf(kind, pos, curves, key, between=None):
    """With a previous fit (the +-15 grid): each knot inside +-15 starts from the old track interpolated there (walking the new grid
    from one end lands the High's cut side on a worse pole/zero track), +-16 walks on from +-14.4. Without one: a multi-start
    at 12.8 dB, then a walk both ways."""
    w0 = TP * pos
    between = between or {}
    prev = {float(k): np.array(v) for k, v in PREV.get(key, {}).items()}
    walk = lambda g, p: min([S.fit(curves[g], w0, p, reg=r) for r in (0.0, 0.05)], key=lambda q: q[1] + 0.01 * np.sum((q[0] - p) ** 2))
    rows = {}
    if prev:
        ks = np.array(sorted(prev)); V = np.array([prev[k] for k in ks])
        seed = lambda g: np.array([np.interp(g, ks, V[:, j]) for j in range(V.shape[1])])  # old track at g (held past +-15)
        for g in curves:
            if abs(g) <= 15: rows[g] = walk(g, seed(g))
        for g, inner in ((16.0, 14.4), (-16.0, -14.4)):
            if g in curves: rows[g] = end_knot(g, inner, rows, curves, between, w0)
    else:
        rows[12.8] = min((S.fit(curves[12.8], w0, s) for s in S.seeds()), key=lambda r: r[1])
        for path in ([g for g in sorted(curves, reverse=True) if g < 12.8], [14.4, 16.0]):
            p = rows[12.8][0]
            for g in path:
                rows[g] = walk(g, p); p = rows[g][0]
    ks = sorted(rows); step = max(np.abs(rows[b][0] - rows[a][0]).max() for a, b in zip(ks, ks[1:]))
    stable = all(S.hurwitz(r[0]) for r in rows.values())
    print(kind, pos, "stable" if stable else "UNSTABLE", f"(largest knot-to-knot coefficient step {step:.2f})",
          " ".join(f"{g:+.0f}:{rows[g][1]:.3f}/{rows[g][2]:.2f}" for g in ks), flush=True)
    return {g: r[0].tolist() for g, r in rows.items()}

for lf in (35, 60, 110, 220):
    out[f"low {lf}"] = shelf("low", lf, {g: get(lf=lf, lg=g) / B for g in G}, f"low {lf}",
                            {g: get(lf=lf, lg=g) / B for g in (-15.2, 15.2) if lf in (60, 220)})
out["high 12"] = shelf("high", 12000, {g: get(hg=g) / B for g in G if g}, "high 12", {g: get(hg=g) / B for g in (-15.2, 15.2)})

for hpf in (50, 80, 160, 300):
    h = get(hpf=hpf) / B; w0 = TP * hpf; m = M & (F > hpf * 0.25)
    best = None
    for s0 in [np.array([0.0, a, b, 0.0, c, c + 0.3]) for a in (-0.5, 0.5, 1.0) for b in (-0.5, 0.5, 1.0) for c in (-1.0, 0.0, 1.0)]:
        def res(p):
            e = np.log(S.rat(p, F[m], w0, True) / h[m])
            return np.concatenate([e.real * 8.686, np.angle(np.exp(1j * e.imag)) * 57.3 * 0.05])
        r = least_squares(res, s0, method="trf", max_nfev=4000)
        e = 20 * np.log10(abs(S.rat(r.x, F[m], w0, True) / h[m]))
        if best is None or np.sqrt(np.mean(e ** 2)) < best[1]: best = (r.x, np.sqrt(np.mean(e ** 2)), abs(e).max())
    out[f"hpf {hpf}"] = best[0].tolist()
    print("hpf", hpf, f"{best[1]:.3f}/{best[2]:.2f}", flush=True)

json.dump(out, open("ik_coeffs.json", "w"), indent=0)
