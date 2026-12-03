"""IK EQ-73 preamp: complex harmonics H1..H9 vs level (EQ out, Gain 0), Line and Mic -> ik_nl.npz.
Gain is a pure gain in front of the curve (checked: harmonics follow Gain + level), so level covers it."""
import numpy as np, sys, ik_probe as I, n73_probe as P
FS = P.FS
LEVELS = np.arange(-40, 9, 1.0)


def harm(f0, lv, sets, seg=2.0):
    n = int(seg * FS); t = np.arange(n) / FS; a = np.sqrt(2) * 10 ** (lv / 20); x = a * np.sin(2 * np.pi * f0 * t)
    y = P.render(x, sets, I.PLUG)[n // 2:]; tt = t[n // 2:]
    return np.array([2 * np.mean(y * np.exp(-2j * np.pi * k * f0 * tt)) for k in range(1, 10)]) / (a * -1j)  # / the input's own phasor


if __name__ == "__main__":
    out = {}
    for mic in (False, True):
        for f0 in (1013.0, 117.0):
            lv = LEVELS if f0 == 1013.0 else LEVELS[::4]
            out[f"{'mic' if mic else 'line'} {f0:g}"] = np.array([harm(f0, l, I.ik(eq=False, mic=mic)) for l in lv])
            print("done", mic, f0, flush=True)
    np.savez("ik_nl.npz", levels=LEVELS, **out)
