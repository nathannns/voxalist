"""Pro-DS Single Vocal mask, black box: per 5 ms window, m = 1 - cut(Single Vocal) / cut(Allround) (same Threshold /
Range), predicted by a logistic in (low-band level - "s"-band level), both read by peak-hold detectors (instant attack,
exponential release) like the module's. Scores candidate bands / releases by the predicted Single Vocal cut error."""
import numpy as np, sys
from scipy.signal import butter, sosfilt, hilbert
from scipy.optimize import minimize
import comp_probe as cp, ds_data

FS = cp.FS; WIN = int(0.005 * FS); BLK = 24   # 0.5 ms blocks


def env_db(z, rel_ms, analytic=False):
    a = np.abs(hilbert(z)) if analytic else np.abs(z)
    nb = len(a) // BLK
    bm = a[:nb * BLK].reshape(nb, BLK).max(1)
    d = np.exp(-BLK / (rel_ms * 1e-3 * FS)); e = np.empty(nb); acc = 0.0
    for k in range(nb):
        acc = max(bm[k], acc * d); e[k] = acc
    per = WIN // BLK
    return 20 * np.log10(e[per - 1::per] + 1e-12)   # value at each window's end


def data(takes=("vox1", "natal"), pairs=(((-36, 6), (-36, 6)), ((-30, 12), (-30, 12)))):
    rows = []
    for name in takes:
        x, _ = ds_data.s_events(name)
        nw = len(x) // WIN
        vin = np.array([cp.rms_db(x[i * WIN:(i + 1) * WIN]) for i in range(nw)])
        for (th, rg), _ in pairs:
            sv = np.array([cp.rms_db(z) for z in np.split(cp.render("PRODS", x, **cp.prods(th, rg, 0))[:nw * WIN], nw)]) - vin
            ar = np.array([cp.rms_db(z) for z in np.split(cp.render("PRODS", x, **cp.prods(th, rg, 1))[:nw * WIN], nw)]) - vin
            rows.append((x, nw, sv, ar))
    return rows


if __name__ == "__main__":
    rows = data()
    sband = lambda x: sosfilt(butter(6, [7500, 14000], "bandpass", fs=FS, output="sos"), x)
    lows = {"lp841": lambda x: sosfilt(butter(2, 841, "low", fs=FS, output="sos"), x),
            "lp1.5k": lambda x: sosfilt(butter(2, 1500, "low", fs=FS, output="sos"), x),
            "lp3k": lambda x: sosfilt(butter(2, 3000, "low", fs=FS, output="sos"), x),
            "lp5k": lambda x: sosfilt(butter(4, 5000, "low", fs=FS, output="sos"), x)}
    for sname, s_an in (("s analytic", True), ("s rect", False)):
        for s_rel in (3, 15):
            for lname, lf in lows.items():
                for l_rel in (3, 15, 50):
                    D, SV, AR = [], [], []
                    for x, nw, sv, ar in rows:
                        d = env_db(lf(x), l_rel)[:nw] - env_db(sband(x), s_rel, s_an)[:nw]
                        sel = ar < -0.5; sel[-3:] = False
                        D.append(d[sel]); SV.append(sv[sel]); AR.append(ar[sel])
                    D, SV, AR = map(np.concatenate, (D, SV, AR))
                    err = lambda p: np.sqrt(np.mean((AR * (1 - 1 / (1 + np.exp(-(D - p[0]) / np.exp(p[1])))) - SV) ** 2))
                    r = minimize(err, [-5.0, 0.3], method="Nelder-Mead")
                    print(f"{sname:10s} rel {s_rel:2d} | {lname:6s} rel {l_rel:2d}: cut rms {r.fun:.3f} dB  centre {r.x[0]:6.1f} width {np.exp(r.x[1]):.2f}", flush=True)
