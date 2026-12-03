"""Iron (style N) dip: per-cycle operating point on 1.2 s 1 kHz bursts and the pulse kernel fitted to it.
Alternating least squares as bias_trace.py (one static curve + a free bias per 1 kHz cycle, cycle means removed), then
    b = -max tanh (gain (F - S) / max),  F = 2 one-poles (fast) of g = max(|v| - th, 0)^p,  S = 3 more (slow) after F
fitted on the circuit levels up to +6 dBFS (above that the per-cycle estimate jumps between branches). The bias swings
away from rest over ~100 ms after an onset and back by ~250 ms while the note holds, sooner when louder.
Its result is sat_fit.FRONT["N"] (pulse*). Usage: python3 pulse_trace.py   (~3 min)"""
import numpy as np
from scipy.optimize import least_squares
from sat_fit import *

st, ON = "N", 1.2
SPECS = [(5, L) for L in (-21, -18, -15, -12, -9, -6, -3, 0)] + [(0, -6), (0, -3), (0, 0)] + [(2.5, L) for L in (-12, -9, -6, -3)]
nc = int(ON * 1000) - 5
meas = measure(); sec = fit_response(meas, st)[0]
segs = []
for D, L in SPECS:
    t = np.arange(int(ON * FS)) / FS
    x = np.concatenate([np.zeros(P0), np.sqrt(2) * 10 ** (L / 20) * np.sin(2 * np.pi * 1000 * t), np.zeros(FS // 2)])
    y = dec(x, st, D) / meas[("ss", st, D)] if ("ss", st, D) in meas else dec(x, st, D)
    m = 1 << int(np.ceil(np.log2(len(x) + 8192)))
    yt = np.fft.irfft(np.fft.rfft(y, m) / true_response(st, sec, meas[("ir", st)], m), m)[: len(x)]
    G = 10 ** (STEP[st] * D / 20)
    xc = (G * x[P0: P0 + nc * 48]).reshape(nc, 48); yc = (G * yt[P0: P0 + nc * 48]).reshape(nc, 48)
    segs.append((D, L, G * np.sqrt(2) * 10 ** (L / 20), xc, yc - yc.mean(1, keepdims=True)))
kn = 0.05 * np.sinh(np.linspace(-np.arcsinh(400), np.arcsinh(400), 97))
def hat_on(u):
    i = np.clip(np.searchsorted(kn, u) - 1, 0, len(kn) - 2); t = (u - kn[i]) / (kn[i + 1] - kn[i])
    W = np.zeros(u.shape + (len(kn),)); np.put_along_axis(W, i[..., None], (1 - t)[..., None], -1)
    np.put_along_axis(W, (i + 1)[..., None], t[..., None], -1)
    return W
B = [np.zeros(nc) for _ in segs]; cand = np.linspace(-6, 6, 241); j = len(kn) // 2
e = np.zeros(len(kn)); e[j + 1] = 1 / (kn[j + 1] - kn[j - 1]); e[j - 1] = -e[j + 1]
for it in range(7):
    A, b = [], []
    for s, bb in zip(segs, B):
        W = hat_on(s[3] + bb[:, None]); W = W - W.mean(1, keepdims=True)
        A.append(W.reshape(-1, len(kn)) / s[2]); b.append(s[4].ravel() / s[2])
    A = np.vstack(A); b = np.concatenate(b)
    T = np.linalg.lstsq(np.vstack([A, np.diff(np.eye(len(kn)), 2, axis=0) * 1e-3, 30 * e[None]]),
                        np.concatenate([b, np.zeros(len(kn) - 2), [30]]), rcond=None)[0]
    print(f"iteration {it}: curve + per-cycle bias explain the bursts to {10 * np.log10(np.sum((A @ T - b) ** 2) / np.sum(b ** 2)):.2f} dB", flush=True)
    for si, s in enumerate(segs):
        errs = np.array([np.sum(((lambda f: f - f.mean(1, keepdims=True))(np.interp(s[3] + bv, kn, T)) - s[4]) ** 2, 1) for bv in cand])
        B[si] = cand[np.argmin(errs, 0)]
    off = np.median(B[0][:5]); B = [bb - off for bb in B]

use = [i for i, (D, L) in enumerate(SPECS) if L + STEP[st] * D <= 6.1]
V = {i: segs[i][2] * np.sin(2 * np.pi * 1000 * np.arange(nc * 48) / FS) for i in use}
def kern(q, v):
    g = np.maximum(np.abs(v) - q[0], 0) ** q[1]; f = onepole(g, q[2], 2); s = onepole(f, q[3], 3)
    return -q[5] * np.tanh(q[4] * (f - s) / q[5])
res = lambda q: np.concatenate([kern(q, V[i]).reshape(nc, 48).mean(1) - B[i] - q[6] for i in use])
best = min((least_squares(res, [th, 1.0, ta, ts, 3.0, 1.7, 0.0], bounds=([0, 0.3, 5e-4, 3e-3, 0.01, 0.1, -0.5], [3, 3, 0.3, 0.5, 100, 5, 0.5]))
            for ta in (0.005, 0.015, 0.04) for ts in (0.02, 0.05) for th in (0.1, 0.5)), key=lambda r: r.cost)
q = best.x
print(f"pulse: pulseTh {q[0]:.3f} pulseP {q[1]:.3f} pulseFast {q[2]:.4f} pulseSlow {q[3]:.4f} pulseGain {q[4]:.3f} pulseMax {q[5]:.3f}"
      f"  (rms {np.sqrt(np.mean(best.fun ** 2)):.3f})")
ms = [1, 10, 20, 30, 40, 60, 80, 100, 130, 160, 200, 240, 280, 320, 400, 600]
for i in use:
    D, L = SPECS[i]; bc = kern(q, V[i]).reshape(nc, 48).mean(1) - q[6]
    print(f"  Drive {D:<3g} {L:+3d} dBFS: " + " ".join(f"{B[i][m]:+5.2f}" for m in ms) + "\n" + " " * 22 + " ".join(f"{bc[m]:+5.2f}" for m in ms))
