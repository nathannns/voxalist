"""Black-box comparison of FabFilter Pro-Q 2 (installed AU aumf,FQ2p,FabF) with Voxalist's EQ module
(build/EqReference/eq_render) at the SAME knob values. Magnitudes from impulse responses at 48 kHz.
Usage: python3 eq_probe.py [proto] [compare]      (see README.md)"""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.environ.get("TIMEFX_DIR", os.path.expanduser("~/Projects/Threadline/Tools/TimeFX")))
import numpy as np
import kit
from scipy.io import wavfile
from scipy.optimize import least_squares

FS, PQ, N = kit.FS, "aumf,FQ2p,FabF", 1 << 16
VX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/EqReference/eq_render")
SHAPE = {"bell": 0, "ls": 1, "hp": 2, "hs": 3, "lp": 4}


def proq(shape, f, g=0.0, q=1.0, slope=1, mode=0):
    """One Pro-Q 2 band. mode 0 = Zero Latency, 1 = Natural Phase (analog-true magnitude). slope 1 = 12, 3 = 24 dB/oct."""
    x = np.zeros(kit.P0 + N); x[kit.P0] = 1.0
    sets = [f"Processing Mode={mode}", "Band 1 State=1", f"Band 1 Shape={SHAPE[shape]}", f"Band 1 Frequency={f}",
            f"Band 1 Gain={g}", f"Band 1 Q={q}", f"Band 1 Slope={slope}"]
    return kit.render(PQ, x, sets)[0][kit.P0: kit.P0 + N, 0]


def vox(shape, f, g=0.0, q=1.0, slope=1):
    """The same band on Voxalist: bells on band 3 (band 5 above 8 kHz), shelves on bands 1 / 5, cuts on L / R."""
    a = {"bell": [f"b{5 if f > 8000 else 3}f={f}", f"b{5 if f > 8000 else 3}g={g}", f"b{5 if f > 8000 else 3}q={q}", "b5shelf=0"],
         "ls": [f"b1f={f}", f"b1g={g}", f"b1q={q}"], "hs": [f"b5f={f}", f"b5g={g}", f"b5q={q}"],
         "hp": [f"hpf={f}", f"hpf24={int(slope == 3)}"], "lp": [f"lpf={f}", f"lpf24={int(slope == 3)}"]}[shape]
    x = np.zeros(N); x[0] = 1.0
    d = tempfile.mkdtemp(); wavfile.write(d + "/i.wav", FS, x.astype(np.float32))
    subprocess.run([VX, d + "/i.wav", d + "/o.wav", *a], check=True)
    return wavfile.read(d + "/o.wav")[1].astype(np.float64)


def mag(h, f):
    return np.interp(f, np.fft.rfftfreq(len(h), 1 / FS), 20 * np.log10(np.abs(np.fft.rfft(h)) + 1e-15))


def analog(shape, f, fc, g, Qi):
    """TptSvf's analog prototypes (VoxalistSignalLevel.h) at internal Q Qi."""
    A, k, s = 10 ** (g / 40), 1 / Qi, 1j * f / fc
    if shape == "bell": H = (s * s + s * A / Qi + 1) / (s * s + s / (A * Qi) + 1)
    elif shape == "ls": s = s * np.sqrt(A); H = 1 + (k * (A - 1) * s + A * A - 1) / (s * s + k * s + 1)
    else: s = s / np.sqrt(A); H = A * A + (k * (1 - A) * A * s + 1 - A * A) / (s * s + k * s + 1)
    return 20 * np.log10(np.abs(H))


def proto():
    """Fit the internal Q of TptSvf's prototype to Pro-Q 2 Natural Phase: bell = Q / sqrt 2, shelf = Q^0.46975 / sqrt 2."""
    f = np.geomspace(10, 22000, 240)
    print("knob Q -> fitted internal Q (rms dB), bell +12 / low shelf +12 / high shelf -12 at 1 kHz")
    for q in (0.025, 0.25, 1, 2, 10, 40):
        row = []
        for shape, g in (("bell", 12), ("ls", 12), ("hs", -12)):
            m = mag(proq(shape, 1000, g, q, mode=1), f)
            r = least_squares(lambda p: analog(shape, f, 1000, g, p[0]) - m, [0.7], bounds=([0.005], [60]))
            row.append(f"{r.x[0]:7.4f} ({np.sqrt(np.mean(r.fun ** 2)):.3f})")
        print(f"{q:6g}  " + "  ".join(row))


CASES = [("bell", 1000, 6, 1), ("bell", 300, -4, 3), ("bell", 3000, 9, 0.5), ("bell", 1000, -12, 10), ("bell", 15000, 12, 1),
         ("ls", 120, 6, 1), ("ls", 200, -6, 4), ("ls", 100, 9, 0.3), ("hs", 10000, 6, 1), ("hs", 6000, -6, 4), ("hs", 12000, 9, 0.3),
         ("hp", 80, 0, 1, 1), ("hp", 120, 0, 1, 3), ("lp", 8000, 0, 1, 1), ("lp", 14000, 0, 1, 3)]


def compare():
    """Same knobs, Voxalist vs Pro-Q 2 Zero Latency (and vs Natural Phase = analog), 20 Hz - 20 kHz."""
    f = np.geomspace(20, 20000, 300)
    print("case                        rms / worst dB  VX-ZL      VX-NP      ZL-NP")
    for c in CASES:
        shape, fc, g, q = c[:4]; slope = c[4] if len(c) > 4 else 1
        z, n, v = (mag(h, f) for h in (proq(shape, fc, g, q, slope, 0), proq(shape, fc, g, q, slope, 1), vox(shape, fc, g, q, slope)))
        st = lambda d: f"{np.sqrt(np.mean(d ** 2)):.3f}/{np.max(np.abs(d)):.2f}"
        print(f"{shape:4s} {fc:6d} Hz {g:+3d} dB Q{q:<5g} s{slope}  {st(v - z):10s} {st(v - n):10s} {st(z - n)}")


if __name__ == "__main__":
    for name in sys.argv[1:] or ["proto", "compare"]:
        globals()[name]()
