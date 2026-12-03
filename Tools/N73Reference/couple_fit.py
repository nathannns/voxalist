"""Drive's coupling: the pre-stage's distortion product d = f1(x) - x passes a first-order high-pass before the gain and
rail (its DC, growing with level, shifts the rail's bias). Its corner from Scheps' H2 vs frequency (harm_map.py data,
31 Hz .. 6 kHz at -30 / -12 dBFS RMS), time-domain simulation at 4 x 48 kHz. python3 couple_fit.py"""
import json, re, numpy as np
from scipy import signal
import nl_fit as N
P = json.load(open("nl_fit.json"))["drive"]
c, e1, e, e2, p1, p2, g0, ap, am, q = P
FS = 192000
meas = {}
for line in open("harm_map.log"):
    m = re.match(r"\s*drive(-\d+M)\s+(\d+) Hz\s+([+-]\d+)\s+gain\s+([+-][\d.]+)\s+H2\s+([+-][\d.]+)\s+H3\s+([+-][\d.]+)", line)
    if m: meas[(m.group(1), int(m.group(2)), int(m.group(3)))] = (float(m.group(4)), float(m.group(5)), float(m.group(6)))
def sim(pos, f0, lv, fc):
    k = (int(pos[:-1]) * -1 - 20) // 5
    n = int(FS * max(0.25, 12 / f0)); t = np.arange(n) / FS
    a = np.sqrt(2) * 10 ** (lv / 20); x = a * np.sin(2 * np.pi * f0 * t)
    d = N.soft(x, c, e1, e, e2, p1, p2) - x
    b, aa = signal.butter(1, fc / (FS / 2), "high"); d = signal.lfilter(b, aa, d)
    u = g0 * 10 ** (5 * k / 20) * (x + d)
    y = N.np.where(u >= 0, u / (1 + np.abs(u / ap) ** q) ** (1 / q), u / (1 + np.abs(u / am) ** q) ** (1 / q))
    seg = y[n // 2:]; tt = t[n // 2:]
    cyc = int(round(len(seg) * f0 / FS)); L = int(round(cyc * FS / f0)); seg, tt = seg[:L], tt[:L]
    h = [abs(2 * np.mean(seg * np.exp(-2j * np.pi * kk * f0 * tt))) for kk in (1, 2, 3)]
    return 20 * np.log10(h[0] / a), 20 * np.log10(h[1] / h[0]), 20 * np.log10(h[2] / h[0])
keys = sorted(meas)
import sys
for fc in [float(v) for v in sys.argv[1:]] or (150, 200, 300, 400, 600, 900):
    errs = []
    for kk in keys:
        g, h2, h3 = sim(kk[0], kk[1], kk[2], fc)
        errs.append(h2 - meas[kk][1])
    errs = np.array(errs)
    print(f"fc {fc:7.1f} Hz  H2 err rms {np.sqrt(np.mean(errs ** 2)):.2f}  max {abs(errs).max():.2f}", flush=True)
