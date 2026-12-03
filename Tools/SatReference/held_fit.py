"""Iron (style N) held-note bias, fitted on top of sat_fit.py's curve (run after it, before gen_tables.py).
On a loud held note Decapitator N's operating point moves away again after the pulse: its H2 dips near 0.38 s, swings
back up to a peak near 0.66 s and settles by ~1 s, while the fundamental compresses a little more (circuit +3 dBFS:
steady H2 -16.7 dBc where the curve + pulse alone give -23.5, gain -6.0 dB vs -4.8). Modelled as
    u -= holdBias tanh(holdK LP(max(|v| - holdTh, 0)^holdP)),  LP = 4 one-poles of holdTau
(a ONE-pole hold rises inside the 300-500 ms window and eats the dip; four keep it out of it). Fitted by Nelder-Mead to
the steady part (1.0-1.6 s) of 1.6 s 1 kHz tones at circuit -21..+12 dBFS (gain x3, H2, H3 x0.5, dB, harmonics floored
at -55 dBc, levels from -18), with the first 0.5 s (pulse, dip) penalised for moving. The curve is NOT refitted: with the
bias inside the curve fit, held-out vocals improved (33.0 -> 30.4) but the dip fell to 4.1 dB.
Writes the hold* parameters into sat_fit.json (iron model). Usage: python3 held_fit.py   (~10 min)"""
import json, os
import numpy as np
from scipy.optimize import minimize
from scipy.signal import lfilter, sosfreqz
import sat_fit as SF
from sat_fit import FS, P0, KN, K, STEP, dec, onepole

st = "N"; ON, OFF, NW = 1.6, 1.2, 960
LEVELS = np.arange(-21, 12.01, 1.5)                        # circuit dBFS: Drive 2.5 up to 0, Drive 5 above
STEADY, EARLY = slice(50, 80), slice(0, 25)                # 20 ms windows: 1.0-1.6 s, 0-0.5 s
HERE = os.path.dirname(os.path.abspath(__file__)); PATH = os.path.join(HERE, "sat_fit.json")
fit = json.load(open(PATH)); sec = np.array(fit["iron"]["sections"])
T0 = np.array(fit["iron"].get("residualFit", fit["iron"]["residual"])) + KN   # the fitted curve (sat_calib.py rescales a copy)
meas = SF.measure(); sos = SF.hp_sos(sec)
NWIN = int(ON * FS) // NW; WIN = np.tile(np.hanning(NW), NWIN) * 2 / np.hanning(NW).sum(); TT = np.arange(NWIN * NW) / FS
PH = [np.exp(-2j * np.pi * k * 1000 * TT) * WIN for k in (1, 2, 3)]
HPK = sosfreqz(sos, [1000.0, 2000.0, 3000.0], fs=FS)[1]

def windows(y):
    """complex harmonics 1..3 per 20 ms window, [k, w]"""
    return np.array([(y * p).reshape(NWIN, NW).sum(1) for p in PH])

def db(P):
    return np.stack([20 * np.log10(np.abs(P[0])), *(np.maximum(20 * np.log10(np.abs(P[k]) / np.abs(P[0])), -55) for k in (1, 2))])

DATA = []   # (circuit level, D, x with 0.3 s lead-in, target harmonics in dB) per tone
for D, sel in ((2.5, LEVELS <= 0), (5, LEVELS > 0)):
    t = np.arange(int(ON * FS)) / FS; parts = [np.zeros(P0)]
    for L in LEVELS[sel] - STEP[st] * D: parts += [np.sqrt(2) * 10 ** (L / 20) * np.sin(2 * np.pi * 1000 * t), np.zeros(int(OFF * FS))]
    x = np.concatenate(parts); y = dec(x, st, D) / meas[("ss", st, D)]
    m = 1 << int(np.ceil(np.log2(len(x) + 8192))); F = np.fft.rfftfreq(m, 1 / FS)
    _, hpf = sosfreqz(sos, np.maximum(F, 8.0), fs=FS); R = SF.true_response(st, sec, meas[("ir", st)], m) / hpf
    R[F < 8.0] = R[np.argmin(abs(F - 8.0))]; tg = np.fft.irfft(np.fft.rfft(y, m) / R, m)[: len(x)]   # in the fit domain
    for i, c in enumerate(LEVELS[sel]):
        a = P0 + int(i * (ON + OFF) * FS); lead = int(0.3 * FS)
        DATA.append((c, D, x[a - lead: a + NWIN * NW], db(windows(tg[a: a + NWIN * NW]))))

def model(q, c, D, x):
    """the curve's output harmonics (dB) with the held bias q (None = without)"""
    u, G = SF.front(x, st, D)
    if q:
        v = G * x; m = SF.FRONT[st]; a = 1 - np.exp(-2 * np.pi * m["ironHz"] / FS); z = lfilter([a], [1, -(1 - a)], v)
        v = v + lfilter([1, -(1 - a)], [a], m["ironAmount"] * (z / np.sqrt(1 + (z / m["ironKnee"]) ** 2) - z))
        u = u - q["holdBias"] * np.tanh(q["holdK"] * onepole(np.maximum(np.abs(v) - q["holdTh"], 0) ** q["holdP"], q["holdTau"], 4))
    u = u[-NWIN * NW:]; P = windows(np.interp(u, KN, T0)) * HPK[:, None] / G
    return db(P)

def err(q, which):
    e = []
    for c, D, x, dt in DATA:
        if c < -18: continue
        dm = model(q, c, D, x); e.append(np.concatenate([3 * (dm[0] - dt[0])[which], (dm[1] - dt[1])[which], 0.5 * (dm[2] - dt[2])[which]]))
    return float(np.sqrt(np.mean(np.concatenate(e) ** 2)))

if __name__ == "__main__":
    E0 = err(None, EARLY); best = [1e9, None]
    def obj(z):
        q = dict(holdTh=z[0], holdP=np.exp(z[1]), holdK=np.exp(z[2]), holdBias=z[3], holdTau=np.exp(z[4]))
        if not (0 <= q["holdTh"] < 2 and abs(q["holdBias"]) < 2 and 0.03 < q["holdTau"] < 1.0): return 1e3
        e = err(q, STEADY) + 0.5 * max(err(q, EARLY) - E0, 0)
        if e < best[0]: best[:] = [e, q]
        return e
    for z0 in ([0.2, np.log(1.5), np.log(3.0), 0.05, np.log(0.15)], [0.2, np.log(1.5), np.log(3.0), -0.05, np.log(0.15)]):
        minimize(obj, z0, method="Nelder-Mead", options=dict(maxiter=500, xatol=1e-3, fatol=1e-4))
    q = best[1]
    print(f"held: steady {err(None, STEADY):.2f} -> {err(q, STEADY):.2f} dB rms, first 0.5 s {E0:.2f} -> {err(q, EARLY):.2f}; "
          + " ".join(f"{k} {v:.6g}" for k, v in q.items()))
    for c, D, x, dt in DATA:
        if c in (-10.5, -6, 0, 3, 6, 9):
            d0, d1 = model(None, c, D, x), model(q, c, D, x); a = 20 * np.log10(np.sqrt(2) * 10 ** ((c - STEP[st] * D) / 20))
            f = lambda X: f"{X[0, 65] - a:+5.1f} dB {X[1, 65]:5.1f} dBc"
            print(f"  circuit {c:+5.1f} at 1.3 s, gain / H2: Decapitator {f(dt)} | curve + pulse {f(d0)} | + hold {f(d1)}")
    fit["iron"]["model"].update(q, holdPoles=4)
    json.dump(fit, open(PATH, "w"), indent=1)
    print("wrote the hold parameters into sat_fit.json; copy them into sat_fit.FRONT['N'] so a refit keeps them")
