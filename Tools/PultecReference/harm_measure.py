"""Harmonics (H2..H5 dBc) and fundamental gain vs level and frequency, flat settings -> <name>_harm.npz.
Usage: python3 harm_measure.py ik|puig"""
import sys, numpy as np, pultec_probe as P
FREQ = (63, 117, 290, 1013, 2490, 4987, 7993)   # off the 50 Hz hum grid
LEVELS = (-36, -30, -24, -18, -12, -6, -3, 0)
name = sys.argv[1]
P.PLUG, sets = ("aufx,Tr09,Ikmm", P.ik_sets()) if name == "ik" else ("aufx,P1AM,ksWV", P.puig_sets())
H = np.zeros((len(FREQ), len(LEVELS), 5))
for i, f0 in enumerate(FREQ):
    for j, lv in enumerate(LEVELS):
        h, g = P.harmonics(f0, lv, sets)
        H[i, j] = [g, *h]
        print(name, f0, lv, np.round(H[i, j], 1), flush=True)
np.savez(f"{name}_harm.npz", freqs=FREQ, levels=LEVELS, H=H)
