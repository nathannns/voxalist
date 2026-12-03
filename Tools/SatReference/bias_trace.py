"""Per-cycle operating point of a Decapitator style, from the 1 kHz parts of sat_fit's tone bursts, and a bias kernel
fitted to it. Alternating least squares: one static curve f + a free bias b per 1 kHz cycle (cycle means removed, so
the output high-pass doesn't matter), then b(t) per level is fitted with
    b = k1 LP_t1(g) - k2 LP_t2(g) + c0 LP_10ms(|v|) (+ a constant gauge),   g = max(|v| - th, 0)^p.
Tube (T) gives the post-attack overshoot (b jumps on a loud note, peaks ~25 ms after the attack, settles by ~80 ms);
its kernel is sat_fit.FRONT["T"]. Iron's swing is slower (out and back over ~250 ms): pulse_trace.py. Usage: python3 bias_trace.py T|N|A"""
import sys
import numpy as np
from scipy.optimize import least_squares
from sat_fit import *

st = sys.argv[1] if len(sys.argv) > 1 else "T"
meas = measure()
sec = fit_response(meas, st)[0]
segs = []
for D, levels in ((5, BURST_LEVELS[5]), (2.5, BURST_LEVELS[2.5]), (0, BURST_LEVELS[0])):
    x, y = meas[("bursts", st, D)]; y = y / meas[("ss", st, D)]
    m = 1 << int(np.ceil(np.log2(len(x) + 8192)))
    yt = np.fft.irfft(np.fft.rfft(y, m) / true_response(st, sec, meas[("ir", st)], m), m)[: len(x)]
    G = 10 ** (STEP[st] * D / 20)
    for k, L in enumerate(levels):
        off = P0 + int(k * FS); nc = 290
        xc = (G * x[off: off + nc * 48]).reshape(nc, 48); yc = (G * yt[off: off + nc * 48]).reshape(nc, 48)
        segs.append((D, k, L, G * np.sqrt(2) * 10 ** (L / 20), xc, yc - yc.mean(1, keepdims=True)))

kn = 0.05 * np.sinh(np.linspace(-np.arcsinh(400), np.arcsinh(400), 97))
B = [np.zeros(len(s[4])) for s in segs]
def fit_f(B):
    A, b = [], []
    for s, bb in zip(segs, B):
        W = hat_on(s[4] + bb[:, None]); W = W - W.mean(1, keepdims=True)
        A.append(W.reshape(-1, len(kn)) / s[3]); b.append(s[5].ravel() / s[3])
    A = np.vstack(A); b = np.concatenate(b); j = len(kn) // 2
    e = np.zeros(len(kn)); e[j + 1] = 1 / (kn[j + 1] - kn[j - 1]); e[j - 1] = -e[j + 1]
    T = np.linalg.lstsq(np.vstack([A, np.diff(np.eye(len(kn)), 2, axis=0) * 1e-3, 30 * e[None]]),
                        np.concatenate([b, np.zeros(len(kn) - 2), [30]]), rcond=None)[0]
    return T, np.sum((A @ T - b) ** 2) / np.sum(b ** 2)
def hat_on(u):
    i = np.clip(np.searchsorted(kn, u) - 1, 0, len(kn) - 2); t = (u - kn[i]) / (kn[i + 1] - kn[i])
    W = np.zeros(u.shape + (len(kn),)); np.put_along_axis(W, i[..., None], (1 - t)[..., None], -1)
    np.put_along_axis(W, (i + 1)[..., None], t[..., None], -1)
    return W
cand = np.linspace(-8, 8, 321)
for it in range(6):
    T, e = fit_f(B)
    print(f"iteration {it}: curve + per-cycle bias explain the bursts to {10 * np.log10(e):.2f} dB")
    for si, s in enumerate(segs):
        errs = np.array([np.sum(((lambda f: f - f.mean(1, keepdims=True))(np.interp(s[4] + bv, kn, T)) - s[5]) ** 2, 1) for bv in cand])
        B[si] = cand[np.argmin(errs, 0)]
    off = np.median(B[0]); B = [bb - off for bb in B]

ms = [1, 3, 5, 10, 15, 20, 25, 30, 40, 50, 60, 80, 100, 150, 200, 280]
use = [i for i, s in enumerate(segs) if s[3] > 0.3 and np.max(np.abs(np.diff(B[i]))) < 1.0]
def bmodel(q, D, k):
    x = meas[("bursts", st, D)][0]; v = 10 ** (STEP[st] * D / 20) * x; av = np.abs(v)
    g = np.maximum(av - q[0], 0) ** q[1]
    b = q[2] * onepole(g, np.exp(q[3])) - q[4] * onepole(g, np.exp(q[5])) + q[6] * onepole(av, 0.01)
    off = P0 + int(k * FS)
    return b[off: off + 290 * 48].reshape(290, 48).mean(1) + q[7]
res = lambda q: np.concatenate([(bmodel(q, segs[i][0], segs[i][1]) - B[i])[2:] for i in use])
best = min((least_squares(res, [0.6, 1.0, k, np.log(t1), 0.5 * k, np.log(t2), 0.0, 0.0],
                          bounds=([0, 0.5, -30, np.log(5e-4), -30, np.log(2e-3), -2, -1], [3, 2.5, 30, np.log(0.5), 30, np.log(2), 2, 1]))
            for t1 in (0.003, 0.01) for t2 in (0.03, 0.08) for k in (0.5, 2.0)), key=lambda r: r.cost)
q = best.x
print(f"kernel: th {q[0]:.4f} p {q[1]:.3f} k1 {q[2]:.4f} t1 {np.exp(q[3]):.5f} k2 {q[4]:.4f} t2 {np.exp(q[5]):.5f} c0 {q[6]:.4f}"
      f"  (rms {np.sqrt(np.mean(best.fun ** 2)):.3f})\nbias per cycle at ms {ms}, measured / kernel:")
for i in use:
    s = segs[i]; bc = bmodel(q, s[0], s[1])
    print(f"  Drive {s[0]:<3g} {s[2]:+d} dBFS: " + " ".join(f"{B[i][m]:+5.2f}" for m in ms) + "\n" + " " * 21 + " ".join(f"{bc[m]:+5.2f}" for m in ms))
