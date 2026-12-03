"""Complex harmonics H1..H9 of Scheps 73 (EQ out, preamp only) at 1 kHz vs level, every PreAmp position + Drive.
-> s73_nl.npz: pos labels, levels (dBFS RMS), C[pos, level, k] = complex amplitude of harmonic k (k = 1..9) / input peak."""
import json, sys, numpy as np
from n73_probe import render, n73, FS
POS = [f"{v}L" for v in (10, 5, 0, -5, -10, -15, -20)] + [f"{-v}M" for v in range(20, 85, 5)]
DRIVE = [f"drive{-v}M" for v in range(20, 85, 5)]
LV = np.arange(-42, 9, 3)
F0 = 1000.0
def harmonics(lv, sets):
    n = FS; t = np.arange(n) / FS
    a = np.sqrt(2) * 10 ** (lv / 20)
    y = render(a * np.sin(2 * np.pi * F0 * t), sets)[n // 2:]
    tt = np.arange(len(y)) / FS
    return np.array([2 * np.mean(y * np.exp(-2j * np.pi * k * F0 * tt)) for k in range(1, 10)]) / a
labels = POS + DRIVE
C = np.zeros((len(labels), len(LV), 9), complex)
for i, p in enumerate(labels):
    drive = p.startswith("drive"); pre = p.replace("drive", "")
    for j, lv in enumerate(LV):
        C[i, j] = harmonics(lv, n73(pre=pre, drive=drive, eq=False))
    h = 20 * np.log10(abs(C[i]) / abs(C[i][:, :1]) + 1e-15)
    print(p, "gain", np.round(20 * np.log10(abs(C[i, :, 0])), 2)[::4], "H2", np.round(h[::4, 1], 1), "H3", np.round(h[::4, 2], 1), flush=True)
np.savez("s73_nl.npz", labels=json.dumps(labels), levels=LV, C=C)
