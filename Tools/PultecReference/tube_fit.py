"""Static tube curve for the VINTAGE voicing, fitted to PuigTec's mid-band harmonics (290 Hz..5 kHz, where they
do not depend on frequency): y = x + a2 x^2 / (1 + (x/k2)^2)^s2 + a3 x^3 / (1 + (x/k3)^2)^s3."""
import numpy as np
from scipy.optimize import least_squares
D = np.load("puig_harm.npz"); F = list(D["freqs"]); L = np.array(D["levels"], float); H = D["H"]
ROWS = [F.index(f) for f in (63, 117, 290, 1013, 2490, 4987)]  # frequency-independent on clean data
TH = np.arange(4096) * 2 * np.pi / 4096


def curve(x, p):
    a2, k2, s2, a3, k3, s3 = p
    return x + a2 * x * x / (1 + (x / k2) ** 2) ** s2 + a3 * x ** 3 / (1 + (x / k3) ** 2) ** s3


def harm(p, lv):
    A = np.sqrt(2) * 10 ** (lv / 20); s = np.fft.rfft(curve(A * np.sin(TH), p)) / 2048
    a = np.abs(s[:6]); return 20 * np.log10(a[1] / A), [20 * np.log10(a[k] / a[1] + 1e-15) for k in (2, 3, 4, 5)]


def res(q):
    p = [q[0], np.exp(q[1]), q[2], q[3], np.exp(q[4]), q[5]]; r = []
    g0 = harm(p, -36)[0]
    for j, lv in enumerate(L):
        g, h = harm(p, lv)
        for i in ROWS:
            r += [h[0] - H[i, j, 1], h[1] - H[i, j, 2]]
            if lv >= -12: r += [0.5 * (h[2] - H[i, j, 3]), 0.5 * (h[3] - H[i, j, 4])]
        r.append(10 * ((g - g0) - (H[F.index(1013), j, 0] - H[F.index(1013), 0, 0])))
    return np.array(r)


best = None
for x0 in ([0.013, np.log(0.5), 0.5, -0.3, np.log(0.05), 1.0], [0.013, np.log(1.0), 0.3, -1.0, np.log(0.02), 1.0], [-0.013, np.log(0.3), 0.6, 0.3, np.log(0.05), 0.8]):
    sol = least_squares(res, x0, max_nfev=3000)
    if best is None or sol.cost < best.cost: best = sol
q = best.x; p = [q[0], np.exp(q[1]), q[2], q[3], np.exp(q[4]), q[5]]
print("a2 k2 s2 a3 k3 s3 =", [float(f"{v:.6g}") for v in p], " rms", np.sqrt(np.mean(res(q) ** 2)))
for j, lv in enumerate(L):
    g, h = harm(p, lv)
    print(f"{lv:+4.0f} dBFS  model H2 {h[0]:6.1f} H3 {h[1]:6.1f} H4 {h[2]:6.1f} H5 {h[3]:6.1f}  |  Puig 1k H2 {H[F.index(1013),j,1]:6.1f} H3 {H[F.index(1013),j,2]:6.1f} H4 {H[F.index(1013),j,3]:6.1f} H5 {H[F.index(1013),j,4]:6.1f}  gain {g:+.3f}")
x = np.linspace(-6, 6, 20001); d = np.gradient(curve(x, p), x)
print("slope min/max over +-6:", d.min(), d.max())
np.save("tube_puig.npy", np.array(p))
