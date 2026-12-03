"""Drive: y = rail(G f1(x)), f1 = nl_fit.soft (shared by all 13 positions, its own parameters), G = g0 x 10^(5 k / 20)
(k = steps above -20 M), rail(u) = u / (1 + |u / a|^q)^(1/q), a = a+ (u > 0) or a- (u < 0).
Adds "drive" to nl_fit.json. python3 drive_fit.py"""
import json, numpy as np
from scipy.optimize import least_squares
import nl_fit as N
names = [l for l in N.LAB if l.startswith("drive")]
meas = np.array([N.CC[N.LAB.index(n)] for n in names])
steps = np.arange(len(names))


def rail(u, ap, am, q):
    a = np.where(u >= 0, ap, am)
    return u / (1 + np.abs(u / a) ** q) ** (1 / q)


def coupled(x, *a):
    """f1 through a coupling capacitor (steady state): its DC, which grows with level, is taken off."""
    y = N.soft(x, *a)
    return y - y.mean(axis=-1, keepdims=True)


def model(p):
    c, e1, e, e2, p1, p2, g0, ap, am, q = np.exp(p)
    return np.array([N.harm(lambda x: rail(g0 * 10 ** (5 * k / 20) * coupled(x, c, e1, e, e2, p1, p2), ap, am, q), N.AMP) for k in steps])


def res(p):
    return np.concatenate([N.resid(m, mm) for m, mm in zip(model(p), meas)])


best = None
for a0 in (0.3,):
    for q0 in (5.0,):
        for c0 in (0.03,):
            p0 = np.log([c0, 0.05, 0.05, 0.05, 1.8, 1.3, 1.0, a0, a0 * 1.3, q0])
            r = least_squares(res, p0, method="trf", bounds=(np.log([1e-6, 1e-4, 1e-6, 1e-4, 1.0, 1.0, 0.3, 0.05, 0.05, 1.0]), np.log([2, 2, 2, 2, 8, 8, 3, 3, 3, 30])), max_nfev=300)
            print("start", a0, q0, c0, "cost", round(r.cost, 2), np.round(np.exp(r.x), 4), flush=True)
            if best is None or r.cost < best.cost: best = r
m = model(best.x)
db = lambda c: 20 * np.log10(abs(c) / abs(c[:, :1]) + 1e-15)
for i in (0, 3, 6, 12):
    print(names[i])
    for j in range(0, 17, 2):
        g_m, g_s = 20 * np.log10(abs(m[i][j, 0])), 20 * np.log10(abs(meas[i][j, 0]))
        print(f"  {N.LV[j]:+3d} gain {g_s:+6.2f}/{g_m:+6.2f} " + " ".join(f"H{k+1} {db(meas[i])[j,k]:+6.1f}/{db(m[i])[j,k]:+6.1f}" for k in range(1, 5)))
out = json.load(open("nl_fit.json")); out["drive"] = np.exp(best.x).tolist(); json.dump(out, open("nl_fit.json", "w"))
print("drive params c e1 e e2 p1 p2 g0 a+ a- q:", np.round(np.exp(best.x), 5))
