import sys; sys.argv = [sys.argv[0], "ik", "show"]
import numpy as np, pultec_fit as M
P = M.unpack(np.load("fit_ik.npy")); TP = 2 * np.pi
f = np.geomspace(20, 20000, 400)


def warped(c, fs, hcw):
    Q = dict(P); kc = c.get("kcs", 12); flc = 1 / (TP * np.sqrt(P[f"L1_{kc}"] * P[f"C1_{kc}"])); x0 = np.pi * flc / fs
    wa = 2 * fs * np.tan(x0)                      # where the trapezoid must resonate
    Q[f"L1_{kc}"] = P[f"L1_{kc}"] * np.cos(x0) ** 2  # and with the analog slope (bandwidth) there
    Q[f"C1_{kc}"] = 1 / (wa * wa * Q[f"L1_{kc}"])
    sl = c.get("sel", 10); fw = hcw * sl * 1e3; xw = np.pi * fw / fs
    Q[f"Chf_{sl}"] = P[f"Chf_{sl}"] * xw / np.tan(xw)
    return Q


def err(fs, hcw, cases=None):
    T = 1 / fs; sd = 1j * (2 / T) * np.tan(TP * f * T / 2); out = []
    for c in (cases or M.CASES):
        if "out" in c: continue
        a = M.network(1j * TP * f, P, c); d = M.network(sd, warped(c, fs, hcw), c)
        out.append((np.max(abs(20 * np.log10(abs(d / a)))), c))
    out.sort(key=lambda t: -t[0]); return out


if __name__ == "__main__":
    for fs in (44100, 48000, 88200, 96000):
        for hcw in (0.5, 0.75, 1.0, 1.5):
            e = err(fs, hcw)
            print(fs, hcw, "worst %.3f median %.3f" % (e[0][0], np.median([x[0] for x in e])), e[0][1])
