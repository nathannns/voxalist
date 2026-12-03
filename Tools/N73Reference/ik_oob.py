"""Out-of-band sanity of the VNTG fits (they were fitted to 20 Hz..22 kHz; the module runs at >= 176.4 kHz):
each section's magnitude 22..90 kHz (and the preamp / EQ-in low end under 8 Hz). python3 ik_oob.py"""
import json, numpy as np
c = json.load(open("ik_coeffs.json")); b = json.load(open("ik_base.json"))
G = [round(-16 + 1.6 * i, 1) for i in range(21)]
key = lambda d, g: np.array(d[next(k for k in d if abs(float(k) - g) < 1e-6)])
def cub(p, f, f0):
    e = np.exp(p); w = 1j * f / f0
    return (((e[0] * w + e[1]) * w + e[2]) * w + e[3]) / (((w + e[4]) * w + e[5]) * w + e[6])
def bell(p, f):
    wz, wp, qz, qp, k = np.exp(p); s = 2j * np.pi * f
    return k * (s * s + wz / qz * s + wz * wz) / (s * s + wp / qp * s + wp * wp)
hf = np.array([22e3, 30e3, 45e3, 60e3, 90e3]); db = lambda h: 20 * np.log10(abs(h))
def show(name, h, ref):
    d = db(h) - db(ref); flag = "  <-- " if abs(d).max() > 3 else ""
    print(f"{name:18s} 22k {db(ref):+6.2f} | change to 30/45/60/90k: " + " ".join(f"{v:+6.2f}" for v in d[1:]) + flag)
def eqhigh(f):  # ik_hf_fit.py: a bell x a 2nd-order low-pass, ln of { wz, wp, Qz, Qp, K, wl, Ql }
    e = b["eqHigh"]; wl, ql = np.exp(e[5:]); s = 2j * np.pi * f
    return bell(e[:5], f) * wl * wl / (s * s + wl / ql * s + wl * wl)
show("eqHigh", eqhigh(hf), eqhigh(22e3))
show("eqLow", cub(b["base"][:7], hf, 30.0), cub(b["base"][:7], 22e3, 30.0))
show("pre", cub(b["pre"], hf, 10.0), cub(b["pre"], 22e3, 10.0))
for g in (-16, -8, 8, 16):
    show(f"high {g:+}", cub(key(c["high 12"], g), hf, 12000.0), cub(key(c["high 12"], g), 22e3, 12000.0))
    for lf in (35, 220): show(f"low {lf} {g:+}", cub(key(c[f"low {lf}"], g), hf, lf), cub(key(c[f"low {lf}"], g), 22e3, lf))
    for mf in ("0.36", "7.2"): show(f"mid {mf} {g:+}", bell(key(c[f"mid {mf}"], g), hf), bell(key(c[f"mid {mf}"], g), 22e3))
lo = np.array([1.0, 2.0, 4.0, 8.0])
print("pre  1/2/4/8 Hz:", " ".join(f"{v:+6.1f}" for v in db(cub(b["pre"], lo, 10.0))))
print("eqLow 1/2/4/8 Hz:", " ".join(f"{v:+6.1f}" for v in db(cub(b["base"][:7], lo, 30.0))))
