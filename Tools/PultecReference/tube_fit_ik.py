"""Static tube curve for the MODERN voicing, fitted to IK's harmonics (frequency-independent on clean data):
y = x + a2 x^2 + a3 x^3 + a5 x^5, straight beyond +-1.5 (IK keeps expanding there; EQ 1A does not). -> tube_ik.npy"""
import numpy as np
from scipy.optimize import least_squares
D = np.load("ik_harm.npz"); F = list(D["freqs"]); L = np.array(D["levels"], float); H = D["H"]
ROWS = [F.index(f) for f in (63, 117, 290, 1013, 2490, 4987)]
TH = np.arange(4096) * 2 * np.pi / 4096
def curve(x, p): return x + p[0] * x * x + p[1] * x ** 3 + p[2] * x ** 5
def harm(p, lv):
    A = np.sqrt(2) * 10 ** (lv / 20); s = np.fft.rfft(curve(A * np.sin(TH), p)) / 2048
    a = np.abs(s[:6]); return 20 * np.log10(a[1] / A), [20 * np.log10(a[k] / a[1] + 1e-15) for k in (2, 3)]
def res(p):
    r = []; g0 = harm(p, -36)[0]
    for j, lv in enumerate(L):
        if lv > -3: continue
        g, h = harm(p, lv)
        for i in ROWS: r += [h[0] - H[i, j, 1], h[1] - H[i, j, 2]]
        r.append(10 * ((g - g0) - (H[F.index(1013), j, 0] - H[F.index(1013), 0, 0])))
    return np.array(r)
sol = least_squares(res, [0.00435, 0.00685, 0.00907], x_scale=[1e-3, 1e-3, 1e-3])
p = sol.x
print("a2 a3 a5 =", [float(f"{v:.6g}") for v in p], " rms", np.sqrt(np.mean(res(p) ** 2)))
for j, lv in enumerate(L):
    g, h = harm(p, lv); i = F.index(1013)
    print(f"{lv:+4.0f} dBFS  model H2 {h[0]:6.1f} H3 {h[1]:6.1f}  |  IK 1k H2 {H[i,j,1]:6.1f} H3 {H[i,j,2]:6.1f}  gain {g:+.3f}")
np.save("tube_ik.npy", p)
