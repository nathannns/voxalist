"""The high part of IK EQ-73's EQ-in response as one bell x a 2nd-order low-pass (--notch: a notched low-pass, tried, not used), bounded at any rate (a 3rd-order rational
fitted to 40 kHz kept rising toward Nyquist at high internal rates, +25 dB at 192 kHz):
  K (s^2 + wz/Qz s + wz^2) / (s^2 + wp/Qp s + wp^2)  x  (wl / wn)^2 (s^2 + wn/Qn s + wn^2) / (s^2 + wl/Ql s + wl^2),
  ln of { wz, wp, Qz, Qp, K, wl, Ql, wn, Qn }; its gain far above is K (wl / wn)^2 (wn > wl: under K).
Target: EQ in over EQ out with the low part (ik_base.json "base"[:7], s / (2 pi 30 Hz)) divided out: the 48 kHz grid below
300 Hz, the 96 kHz render (ik_hf96.npz) from 300 Hz to 40 kHz; IK's ~4.8 us pure delay taken out. -> ik_base.json "eqHigh"."""
import json, numpy as np
from scipy.optimize import least_squares
import shelf_fit as S
from ik_data import F, get
TP = 2 * np.pi; TAU = 4.78e-6


def model(p, f):
    wz, wp, qz, qp, k, wl, ql, wn, qn = np.exp(p); s = TP * 1j * f
    return (k * (s * s + wz / qz * s + wz * wz) / (s * s + wp / qp * s + wp * wp)
            * (wl / wn) ** 2 * (s * s + wn / qn * s + wn * wn) / (s * s + wl / ql * s + wl * wl))


b = json.load(open("ik_base.json"))
z = np.load("ik_hf96.npz"); f96 = z["f"]; i96 = np.unique([np.argmin(abs(f96 - v)) for v in np.geomspace(300, 40000, 160)])
lo48 = F < 300
fq = np.concatenate([F[lo48], f96[i96]])
tgt = np.concatenate([(get() / get(eq=False))[lo48], z["h"][i96]]) * np.exp(1j * TP * fq * TAU) / S.rat(np.array(b["base"][:7]), fq, TP * 30.0)


W = np.where(fq <= 22000, 1.0, np.where(fq <= 30000, 0.3, 0.1))  # 30..40 kHz may be IK's own warping near its 48 kHz Nyquist
LO = np.log([TP * 200, TP * 200, 0.15, 0.15, 0.5, TP * 25e3, 0.5, TP * 30e3, 0.3])
HI = np.log([TP * 60e3, TP * 60e3, 5.0, 5.0, 2.0, TP * 60e3, 2.0, TP * 150e3, 100.0])
NOTCH = "--notch" in __import__("sys").argv
PW = 0.005  # magnitude first: IK's phase above 10 kHz carries its own oversampling / delay residue
ABOVE = np.geomspace(50e3, 400e3, 24)  # no gain above the band (the module runs up to ~770 kHz)


def full(p):
    return p if NOTCH else np.concatenate([p[:7], [np.log(1e9), 0.0]])


def res(p):
    p = full(p)
    e = np.log(model(p, fq) / tgt) * W
    over = 3.0 * np.maximum(0.0, 20 * np.log10(abs(model(p, ABOVE))))
    return np.concatenate([e.real * 8.686, np.angle(np.exp(1j * e.imag)) * 57.3 * PW, over])


best = None
for fz in (2000, 3500, 6000):
    for fp in (1500, 3000, 5000):
        for fl in (28e3, 38e3, 50e3):
            for fn in (45e3, 60e3):
                for ql in (0.7, 1.2):
                    p0 = np.log([TP * fz, TP * fp, 0.5, 0.5, 1.0, TP * fl, ql, TP * fn, 5.0])
                    n = 9 if NOTCH else 7
                    r = least_squares(res, np.clip(p0, LO + 1e-6, HI - 1e-6)[:n], bounds=(LO[:n], HI[:n]), method="trf", max_nfev=3000)
                    x = full(r.x); e = 20 * np.log10(abs(model(x, fq) / tgt))
                    if best is None or r.cost < best[3]: best = (x, np.sqrt(np.mean(e ** 2)), abs(e).max(), r.cost)
p = best[0]; e = 20 * np.log10(abs(model(p, fq) / tgt))
print(f"high part: rms {best[1]:.3f} worst {best[2]:.2f} dB | in band (<= 22 kHz) worst {abs(e[fq <= 22000]).max():.3f}")
print("  fz %.0f fp %.0f Qz %.3f Qp %.3f K %.4f  low-pass %.0f Hz Q %.3f  notch %.0f Hz Q %.2f"
      % (*(np.exp(p[:2]) / TP), *np.exp(p[2:5]), np.exp(p[5]) / TP, np.exp(p[6]), np.exp(p[7]) / TP, np.exp(p[8])))
ff = np.array([22e3, 30e3, 45e3, 60e3, 90e3, 192e3, 400e3])
print("  above the band:", " ".join(f"{v / 1e3:.0f}k {20 * np.log10(abs(h)):+.1f}" for v, h in zip(ff, model(p, ff))))
b["eqHigh"] = p[:7].tolist(); json.dump(b, open("ik_base.json", "w"), indent=0)
