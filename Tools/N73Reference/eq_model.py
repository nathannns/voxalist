"""The EQ 73 analog model exactly as Neve73Module evaluates it (tables from gen_tables.py inputs, knot interpolation),
and its check against Scheps renders. python3 eq_model.py [between|dense]"""
import json, sys, numpy as np
TP = 2 * np.pi
G = [-15 + 1.5 * i for i in range(21)]
mid = json.load(open("eq_sections_mid.json")); shelf = json.load(open("shelf_coeffs.json"))
key = lambda d, g: np.array(d[next(k for k in d if abs(float(k) - g) < 1e-6)])
def midtab(mf):
    d = mid[f"mid {mf}"]; rows = []
    for g in G:
        if g == 0:
            a, b = key(d, -1.5), key(d, 1.5); w = 0.25 * (a[0] + a[1] + b[0] + b[1]); q = 0.25 * (a[2] + a[3] + b[2] + b[3])
            rows.append(np.array([w, w, q, q, 0.0]))
        else: rows.append(key(d, g))
    return np.array(rows)
MID = {mf: midtab(mf) for mf in ("0.36", "0.7", "1.6", "3.2", "4.8", "7.2", "10")}
LOW = {lf: np.array([key(shelf[f"low {lf}"], g) for g in G]) for lf in (35, 60, 110, 220)}
HIGH = np.array([key(shelf["high 12"], g) for g in G])
def knot(t, g):
    x = (np.clip(g, -15, 15) + 15) / 1.5; i = min(19, int(x)); f = x - i
    return t[i] + f * (t[i + 1] - t[i])
def cubic(c, w):
    c = np.exp(c); return (((c[0] * w + c[1]) * w + c[2]) * w + c[3]) / (((w + c[4]) * w + c[5]) * w + c[6])
def low(lf, g, f): return cubic(knot(LOW[lf], g), 1j * f / lf)
def high(g, f): return cubic(knot(HIGH, g), 1j * f / 12000.0)
def midb(mf, g, f):
    if abs(g) < 1e-4: return np.ones_like(f, complex)
    wz, wp, qz, qp, k = np.exp(knot(MID[mf], g)); s = 1j * TP * f
    return k * (s * s + wz / qz * s + wz * wz) / (s * s + wp / qp * s + wp * wp)
if __name__ == "__main__":
    from eq_fit import get
    dd = np.load("s73_between.npz"); F = dd["freqs"]; H = dd["H"]; cases = json.loads(str(dd["cases"]))
    m = (F >= 20) & (F <= 20000)
    flat = get(); loff = get(lon=False); hoff = get(hon=False)
    worst = []
    for c, h in zip(cases, H):
        if "lf" in c: model, meas = low(c["lf"], c["lg"], F), h / loff
        elif "mf" in c: model, meas = midb(f"{c['mf']:g}", c["mg"], F), h / flat
        else: model, meas = high(c["hg"], F), h / hoff
        e = 20 * np.log10(abs(model[m] / meas[m]))
        worst.append((abs(e).max(), np.sqrt(np.mean(e ** 2)), c))
    worst.sort(key=lambda w: -w[0])
    for w in worst[:12]: print(f"worst {w[0]:.3f} rms {w[1]:.3f} {w[2]}")
    print("median worst", np.median([w[0] for w in worst]), "median rms", np.median([w[1] for w in worst]))
