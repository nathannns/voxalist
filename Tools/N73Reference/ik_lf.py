"""IK EQ-73 low-end response at 0.09 Hz resolution (64 s noise, EQ out and EQ in, Line) -> ik_lf.npz."""
import numpy as np, ik_probe as I, n73_probe as P
from scipy import signal
x = np.random.default_rng(11).standard_normal(64 * P.FS) * 10 ** (-30 / 20)
out = {}
for k, s in (("eqoff", I.ik(eq=False)), ("eqon", I.ik()), ("mic", I.ik(eq=False, mic=True))):
    y = P.render(x, s, I.PLUG)
    f, sxy = signal.csd(x, y, P.FS, nperseg=1 << 19); _, sxx = signal.welch(x, P.FS, nperseg=1 << 19)
    m = f <= 400; out[k] = (sxy / sxx)[m]; out["f"] = f[m]
    print(k, flush=True)
np.savez("ik_lf.npz", **out)
