"""Fit the EQP-1A passive network (topology: Barrera 2023, CC BY 4.0; Pulse Techniques EQP-1R drawing)
to a reference measured by pultec_probe.py (ik = IK T-RackS EQP-1A -> MODERN, puig = Waves PuigTec -> VINTAGE).
Prints the constants for PultecModule.h.
Usage: python3 pultec_fit.py ik|puig [fit|show|cpp]"""
import json, sys
import numpy as np
from scipy.optimize import least_squares

TARGET = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] in ("ik", "puig") else "ik"
D, S = np.load(f"{TARGET}_grid.npz"), np.load(f"{TARGET}_sweeps.npz")
FREQS = D["freqs"]
HM = np.concatenate([D["H"], S["H"]])
CASES = json.loads(str(D["cases"])) + json.loads(str(S["cases"]))
# A reported latency a fraction of a sample off reads as phase rising linearly with frequency (PuigTec: +34 degrees at
# 20 kHz = 4.7 us early): take that pure delay out of every response before fitting.
_flat = HM[CASES.index({})]; _m = (FREQS > 1000) & (FREQS < 16000)
TAU = np.sum(np.unwrap(np.angle(_flat[_m])) * FREQS[_m]) / np.sum(FREQS[_m] ** 2) / (2 * np.pi)
HM = HM * np.exp(-2j * np.pi * FREQS * TAU)
CPS, KCS, SEL = (20, 30, 60, 100), (3, 4, 5, 8, 10, 12, 16), (5, 10, 20)
BAND = (FREQS >= 20) & (FREQS <= 20000)
TP = 2 * np.pi

# name, initial value (all positive, fitted in log space)
SPEC = [("RHB", 12e3), ("RQ", 3.9e3), ("Roff", 390), ("RHC", 1e3), ("R1", 91), ("RLC", 110e3), ("R2", 1e3), ("RLB", 8.2e3),
        ("hpF", 8.4), ("hpQ", 0.85), ("hp1F", 16.7), ("hsF", 8000.0), ("hsG", 1.03), ("g0", 1.0),
        ("bF", 6000.0), ("bQ", 0.7), ("bG", 1.0)]
POTS = ("lb", "la", "hb", "ha", "bw")
SPEC += [(f"t_{p}{k}", 1.0) for p in POTS for k in range(10)]  # positive increments of the pot law per knob step
SPEC += [(f"C1_{k}", 1 / (TP * k * 1e3 * 2500.0)) for k in KCS] + [(f"L1_{k}", 2500.0 / (TP * k * 1e3)) for k in KCS]
SPEC += [(f"Chf_{s}", 1 / (TP * s * 1e3 * 300.0)) for s in SEL]
SPEC += [(f"Cc_{c}", 1 / (TP * c * 20e3)) for c in CPS] + [(f"Cb_{c}", 1 / (TP * c * 10e3)) for c in CPS]
NAMES = [n for n, _ in SPEC]
R3 = 10e3  # fixed: the network's impedance scale is otherwise free


def law(P, pot):
    """The pot fraction at knob 0, 1, .. 10 (monotone, 0 -> 0, 10 -> 1)."""
    inc = np.array([P[f"t_{pot}{k}"] for k in range(10)])
    return np.concatenate([[0.0], np.cumsum(inc) / inc.sum()])


def taper(knob, P, pot):
    return np.interp(knob, np.arange(11), law(P, pot))


def par(a, b):
    return a * b / (a + b)


def network(s, P, c):
    lb, la, hb, ha = (taper(c.get(k, 0), P, k) for k in ("lb", "la", "hb", "ha"))
    bw = taper(c.get("bw", 5), P, "bw")
    kcs, sel, cps = c.get("kcs", 12), c.get("sel", 10), c.get("cps", 30)
    eps = 1e-3
    zlc = 1 / (s * P[f"C1_{kcs}"]) + s * P[f"L1_{kcs}"] + bw * P["RQ"] + P["Roff"]
    za = (1 - hb) * P["RHB"] + eps + par(hb * P["RHB"] + eps, zlc)
    zhc = (1 - ha) * P["RHC"] + eps + par(ha * P["RHC"] + eps, P["R1"] + 1 / (s * P[f"Chf_{sel}"]))
    zb = par(la * P["RLC"] + eps, 1 / (s * P[f"Cc_{cps}"]))
    z5 = par(lb * P["RLB"] + eps, 1 / (s * P[f"Cb_{cps}"]))
    zs = zb + P["R2"] + R3
    zp = par(zhc, zs)
    v5 = z5 / (za + zp + z5); v2 = (zp + z5) / (za + zp + z5)
    return v5 + (v2 - v5) * R3 / zs


def model(P, c, f=FREQS):
    s = 1j * TP * f
    h = network(s, P, c) / network(1j * TP * 1000.0, P, {}).real
    return h * chassis(s, P)


def chassis(s, P):
    """The unit around the network: transformer 2nd-order + coupling 1st-order high-pass, gentle top lift."""
    w0, w1, wh = TP * P["hpF"], TP * P["hp1F"], TP * P["hsF"]
    wb = TP * P["bF"]; bell = (s * s + s * wb / P["bQ"] * P["bG"] + wb * wb) / (s * s + s * wb / P["bQ"] + wb * wb)
    return P["g0"] * s * s / (s * s + s * w0 / P["hpQ"] + w0 * w0) * s / (s + w1) * (s / wh * P["hsG"] + 1) / (s / wh + 1) * bell


def unpack(x):
    return dict(zip(NAMES, np.exp(x)))


def residual(x, idx):
    P = unpack(x); r = []
    for i in idx:
        c = CASES[i]
        if "out" in c: continue
        e = np.log(model(P, c)[BAND] / HM[i][BAND])
        r.append(20 / np.log(10) * e.real); r.append(PHASE_W * np.angle(np.exp(1j * e.imag)))  # 1 dB ~ 14 degrees
    return np.concatenate(r)


PHASE_W = 4.0
BOUNDS = {"hpF": (1.0, 40.0), "hpQ": (0.3, 1.0), "hp1F": (0.5, 60.0), "hsF": (2000.0, 40000.0), "hsG": (0.8, 1.3),
          "bF": (1000.0, 20000.0), "bQ": (0.2, 3.0), "bG": (0.8, 1.25),
          "RHB": (500.0, 1e5), "RQ": (50.0, 2e4), "Roff": (0.1, 2000.0), "RHC": (50.0, 1e4), "R1": (1.0, 1000.0),
          "RLC": (1e3, 1e6), "R2": (1e-12, 5000.0), "RLB": (100.0, 1e5)}


def fit():
    import os
    x0 = np.log([v for _, v in SPEC])
    if TARGET != "ik" and os.path.exists("fit_ik.npy"):  # start from the IK fit (saved before the bell existed)
        ik = np.load("fit_ik.npy"); old = [n for n in NAMES if n not in ("bF", "bQ", "bG")]
        if len(ik) == len(old):
            for n, v in zip(old, ik): x0[NAMES.index(n)] = v
    lo = np.array([np.log(BOUNDS[n][0]) if n in BOUNDS else -np.inf for n in NAMES])
    hi = np.array([np.log(BOUNDS[n][1]) if n in BOUNDS else np.inf for n in NAMES])
    x0 = np.clip(x0, lo + 1e-9, hi - 1e-9)
    idx = range(len(CASES))
    sol = least_squares(residual, x0, args=(idx,), bounds=(lo, hi), method="trf", x_scale=1.0, max_nfev=4000, verbose=1)
    np.save(f"fit_{TARGET}.npy", sol.x)
    return sol.x


def show(x):
    P = unpack(x)
    for n in NAMES: print(f"{n:8s} {P[n]:.6g}")
    worst = []
    for i, c in enumerate(CASES):
        if "out" in c: continue
        e = 20 * np.log10(abs(model(P, c)[BAND])) - 20 * np.log10(abs(HM[i][BAND]))
        worst.append((np.sqrt(np.mean(e ** 2)), np.max(abs(e)), c))
    worst.sort(key=lambda t: -t[0])
    allr = np.array([w[0] for w in worst])
    print(f"rms over cases: median {np.median(allr):.3f}  mean {allr.mean():.3f}  max {allr.max():.3f} dB")
    for w in worst[:12]: print(f"  rms {w[0]:.3f} max {w[1]:.3f}  {w[2]}")


def cpp(x):
    """The Voicing initialiser for PultecModule.h."""
    P = unpack(x); g = lambda k: f"{P[k]:.6g}"
    arr = lambda ks: ", ".join(g(k) for k in ks)
    print(f"    {{ {g('RHB')}, {g('RQ')}, {g('Roff')}, {g('RHC')}, {g('R1')}, {g('RLC')}, {g('RLB')},")
    print(f"      {{ {arr([f'C1_{k}' for k in KCS])} }},")
    print(f"      {{ {arr([f'L1_{k}' for k in KCS])} }},")
    print(f"      {{ {arr([f'Chf_{k}' for k in SEL])} }},")
    print(f"      {{ {arr([f'Cc_{k}' for k in CPS])} }},")
    print(f"      {{ {arr([f'Cb_{k}' for k in CPS])} }},")
    for pot in POTS:
        print("      { " + ", ".join(f"{v:.5f}" for v in law(P, pot)) + " }, // " + pot)
    print(f"      {{ {g('hpF')}, {g('hpQ')}, {g('hp1F')}, {g('hsF')}, {g('hsG')}, {g('bF')}, {g('bQ')}, {g('bG')} }},")
    print(f"      // latency offset removed: {TAU * 1e6:.2f} us")


if __name__ == "__main__":
    mode = sys.argv[2] if len(sys.argv) > 2 else "fit"
    x = fit() if mode == "fit" else np.load(f"fit_{TARGET}.npy")
    (cpp if mode == "cpp" else show)(x)
