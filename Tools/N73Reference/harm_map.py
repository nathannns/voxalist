"""Harmonics of Scheps 73 vs frequency, per PreAmp position: python3 harm_map.py [pre ..] -> s73_harm.npz (+ log)."""
import json, sys, numpy as np
from n73_probe import harmonics, n73, HERE
import os
FR = (31, 45, 61, 89, 117, 173, 251, 397, 613, 1013, 1597, 2503, 3989, 6007)
LV = (-30, -12)
POS = sys.argv[1:] or ["-20L", "0L", "10L", "-20M", "-35M", "-50M", "-65M", "-80M", "drive-20M", "drive-50M", "drive-80M"]
out = {}
for p in POS:
    drive = p.startswith("drive"); pre = p.replace("drive", "")
    rows = []
    for f0 in FR:
        for lv in LV:
            h, g = harmonics(f0, lv, n73(pre=pre, drive=drive))
            rows.append([f0, lv, g, *h])
            print(f"{p:>10} {f0:5d} Hz {lv:+4d}  gain {g:+6.2f}  H2 {h[0]:+6.1f} H3 {h[1]:+6.1f} H4 {h[2]:+6.1f} H5 {h[3]:+6.1f}", flush=True)
    out[p] = rows
np.savez(os.path.join(HERE, "s73_harm.npz"), data=json.dumps(out))
