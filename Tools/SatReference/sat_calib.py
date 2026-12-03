"""Energy calibration of a fitted curve (Iron or Tube), run after sat_fit.py (and held_fit.py for Iron), before
gen_tables.py. The time-domain least squares in sat_fit.py averages Decapitator's sign-swinging even harmonics toward
zero, so the fitted types distort too little at low level and at the hottest settings (Iron: Drive 0 at -18 dBFS 1-5 dB
under N above 300 Hz; Tube: ~1 dB under T from 160 Hz to 2 kHz, 2-2.7 dB at Drive 0 -18 and Drive 100 -10 dBFS).
This rescales the fitted residual where its distortion ENERGY is wrong, judged the way sat_probe.py heldout judges
(distortion spectrum, 1/3 octaves), on the fit's own sung windows (Gloria / Natal / Dia, -18 / -10 dBFS, Drive 0/50/100):
    r'(u) = m_e(|u|) r_e(u) + m_o(|u|) r_o(u)      even / odd parts, multipliers piecewise linear on MK, 1 beyond
plus one front-end strength (Iron: the flux amount; Tube: the bias kernel, k1 / k2 / c0 together). Penalties keep the
validation's tone behaviour (per type, below); multipliers are pulled to 1.
Iron: the dip (Drive 100, -12 dBFS burst, 50-70 vs 300-500 ms, >= 6 dB), the held note's steady H2 (-16.7 dBc +- 1.5),
  steady -18 dBFS THD 0.558 / 2.636 / 10.639 % (hard outside +-18 % at Drive 0 / 100; Drive 50 soft: N builds that H2 up
  on HELD tones, which a static curve can only follow by distorting vocals more too). Freeing the held bias gained 0.4 on
  held-out vocals but pushed Drive 100 THD out of the validation's band: not used.
Tube: the dip (Drive 100, -9 dBFS burst, 20-30 vs 150-250 ms, 3.2-4.8 dB; T 3.9), steady -18 dBFS THD 0.928 / 2.619 /
  9.422 % (hard outside +-18 %), the top's level shift (10.9 kHz re 1 kHz vs small signal: Drive 0 -18 dBFS -0.54,
  Drive 100 -18 dBFS -1.51; with sat_fit.py's small depths this 48 kHz model reads it as the module does).
Idempotent: it starts from the fitted residual (kept as "residualFit") and sat_fit.FRONT's front end.
--fine: multipliers on 10 knots (0 .. 4 in |u|) instead of 5, warm-started from the stored calibration.
Usage: python3 sat_calib.py iron|tube [--fine]   (~1 h each)"""
import json, os, sys
import numpy as np
from scipy.optimize import minimize
from scipy.signal import lfilter, sosfilt, sosfreqz
import sat_fit as SF
from sat_fit import FS, P0, KN, STEP, dec, onepole

NAME = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] in ("iron", "tube") else "iron"
st = SF.STYLES[NAME]; HERE = os.path.dirname(os.path.abspath(__file__)); PATH = os.path.join(HERE, "sat_fit.json")
fit = json.load(open(PATH)); R0 = np.array(fit[NAME].get("residualFit", fit[NAME]["residual"]))
sec = np.array(fit[NAME]["sections"]); sos = SF.hp_sos(sec); meas = SF.measure(); FR = SF.FRONT[st]
MK_COARSE = np.array([0.0, 0.25, 0.5, 1.0, 2.0, 4.0])
MK = np.array([0.0, 0.125, 0.25, 0.375, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0]) if "--fine" in sys.argv else MK_COARSE
NM_ = len(MK) - 1                                          # multipliers per part; 1 beyond the last knot
R_E = 0.5 * (R0 + np.interp(-KN, KN, R0)); R_O = R0 - R_E
DEC_THD = {"N": {0: 0.558, 2.5: 2.636, 5: 10.639}, "T": {0: 0.928, 2.5: 2.619, 5: 9.422}}[st]
if st == "T":
    KM = np.array(fit["modKnots"]); HF = np.array(fit[NAME]["hf"]); LF = np.array(fit[NAME]["lf"]); md = fit[NAME]["modulation"]
    (BH, AH), (BB, AB) = SF.mod_filters(md)

def curve(th):
    me = np.interp(np.abs(KN), MK, np.append(th[:NM_], 1.0)); mo = np.interp(np.abs(KN), MK, np.append(th[NM_: 2 * NM_], 1.0))
    return KN + me * R_E + mo * R_O

def front(x, D, s):
    """everything before the curve, with the front-end strength s (Iron: flux amount, Tube: bias kernel)"""
    G = 10 ** (STEP[st] * D / 20); v = G * x
    if st == "T":
        av = np.abs(v); g = np.maximum(av - FR["th"], 0) ** FR["p"]
        return v + s * (FR["k1"] * onepole(g, FR["t1"]) - FR["k2"] * onepole(g, FR["t2"]) + FR["c0"] * onepole(av, FR["t3"])), G
    a = 1 - np.exp(-2 * np.pi * FR["ironHz"] / FS); z = lfilter([a], [1, -(1 - a)], v)
    v = v + lfilter([1, -(1 - a)], [a], s * FR["ironAmount"] * (z / np.sqrt(1 + (z / FR["ironKnee"]) ** 2) - z))
    g = np.maximum(np.abs(v) - FR["pulseTh"], 0) ** FR["pulseP"]; ef = onepole(g, FR["pulseFast"], 2); es = onepole(ef, FR["pulseSlow"], 3)
    u = v - FR["pulseMax"] * np.tanh(FR["pulseGain"] * (ef - es) / FR["pulseMax"])
    hs = np.tanh(FR["holdK"] * onepole(np.maximum(np.abs(v) - FR["holdTh"], 0) ** FR["holdP"], FR["holdTau"], int(FR["holdPoles"])))
    return u - FR["holdBias"] * hs, G

RM = {}
def out(x, D, T, s):
    """the model in Decapitator's domain (its true response, unity small signal)"""
    u, G = front(x, D, s); y = np.interp(u, KN, T)
    if st == "T":   # Tube's top moves with the instantaneous level: depths on u x one-pole high-pass / band-pass of y
        l = np.clip(u, KM[0], KM[-1]); y = y + np.interp(l, KM, HF) * lfilter(BH, AH, y) + np.interp(l, KM, LF) * lfilter(BB, AB, y)
    o = sosfilt(sos, y) / G; n = len(o); m = 1 << int(np.ceil(np.log2(n + 8192)))
    if m not in RM:
        F = np.fft.rfftfreq(m, 1 / FS); _, hpf = sosfreqz(sos, np.maximum(F, 8.0), fs=FS)
        R = SF.true_response(st, sec, meas[("ir", st)], m) / hpf; R[F < 8.0] = R[np.argmin(abs(F - 8.0))]; RM[m] = R
    return np.fft.irfft(np.fft.rfft(o, m) * RM[m], m)[:n]

def dist_spec(y, lin):
    """distortion spectrum (output minus its linear response) in 1/3 octaves, dB re the output (sat_probe's)"""
    def bands(s):
        Fq = np.fft.rfftfreq(len(s), 1 / FS); P = np.abs(np.fft.rfft(s * np.hanning(len(s)))) ** 2
        c = 1000 * 2.0 ** (np.arange(-17, 14) / 3)
        return c, np.array([10 * np.log10(np.sum(P[(Fq >= f / 2 ** (1 / 6)) & (Fq < f * 2 ** (1 / 6))]) + 1e-30) for f in c])
    c, Dd = bands((y - lin)[P0:]); _, Y = bands(y[P0:])
    return c, Dd - 10 * np.log10(np.sum(10 ** (Y / 10)))

TRAIN = []
for nm in ("gloria", "natal", "dia"):
    for lv in (-18, -10):
        for D in (0, 2.5, 5):
            x, y = meas[(f"{nm}{lv}", st, D)]; ss = meas[("ss", st, D)]
            c, dd = dist_spec(y / ss, dec(x * 1e-3, st, D) * 1e3 / ss); TRAIN.append((x, D, dd))
SEL = (c > 60) & (c < 16000); LIN = {}
def train_err(th):
    T = curve(th); e = []
    for i, (x, D, dd) in enumerate(TRAIN):
        if i not in LIN: LIN[i] = out(x * 1e-3, D, KN, 1.0) * 1e3
        _, dm = dist_spec(out(x, D, T, th[2 * NM_]), LIN[i]); e.append(np.sqrt(np.mean((dm[SEL] - dd[SEL]) ** 2)))
    return float(np.sum(e))

def tone(L, sec_, lead=0.5, f=1000.0):
    t = np.arange(int(sec_ * FS)) / FS
    return np.concatenate([np.zeros(P0 + int(lead * FS)), np.sqrt(2) * 10 ** (L / 20) * np.sin(2 * np.pi * f * t)]), P0 + int(lead * FS)
def amp(y, o, a_ms, b_ms, k=1, f=1000.0):
    s = y[o + int(a_ms * 48): o + int(b_ms * 48)]; tt = np.arange(len(s)) / FS + a_ms / 1000
    return 2 * abs(np.sum(s * np.exp(-2j * np.pi * k * f * tt))) / len(s)
XB, OB = tone(-12 if st == "N" else -9, 1.6); XT, OT = tone(-18, 1.6)
XTOP = {f: tone(-18, 0.4, 0.05, f) for f in (1000.0, 10922.0)}
def top_shift(T, s, D):
    """10.9 kHz re 1 kHz at -18 dBFS minus the same at small signal (the validation's topShift)"""
    g = {}
    for f, (x, o) in XTOP.items():
        for lvl, sc in (("hi", 1.0), ("lo", 10 ** (-42 / 20))):
            g[(f, lvl)] = 20 * np.log10(amp(out(x * sc, D, T, s), o, 200, 380, 1, f) / sc)
    return (g[(10922.0, "hi")] - g[(1000.0, "hi")]) - (g[(10922.0, "lo")] - g[(1000.0, "lo")])

def tones(th):
    T = curve(th); y = out(XB, 5, T, th[2 * NM_]); m = {}
    if st == "N":
        m["dip"] = 20 * np.log10(amp(y, OB, 300, 500) / amp(y, OB, 50, 70)); m["h2"] = 20 * np.log10(amp(y, OB, 1000, 1500, 2) / amp(y, OB, 1000, 1500))
    else:
        m["dip"] = 20 * np.log10(amp(y, OB, 150, 250) / amp(y, OB, 20, 30)); m["top0"] = top_shift(T, th[2 * NM_], 0); m["top5"] = top_shift(T, th[2 * NM_], 5)
    for D in DEC_THD:
        y = out(XT, D, T, th[2 * NM_]); m[f"thd{D:g}"] = 100 * np.sqrt(sum(amp(y, OT, 1000, 1500, k) ** 2 for k in range(2, 11))) / amp(y, OT, 1000, 1500)
    return m

def penalty(m):
    thd = lambda D, hard: 10 * np.log(m[f"thd{D:g}"] / DEC_THD[D]) ** 2 + hard * 200 * max(0.0, abs(np.log(m[f"thd{D:g}"] / DEC_THD[D])) - np.log(1.18)) ** 2
    if st == "N":
        return 4 * max(0.0, 6.0 - m["dip"]) ** 2 + 2 * max(0.0, abs(m["h2"] + 16.7) - 1.5) ** 2 + sum(thd(D, D != 2.5) for D in DEC_THD)
    return (4 * (max(0.0, 3.2 - m["dip"]) ** 2 + max(0.0, m["dip"] - 4.8) ** 2) + sum(thd(D, 1) for D in DEC_THD)
            + 50 * max(0.0, abs(m["top0"] + 0.54) - 0.12) ** 2 + 20 * max(0.0, abs(m["top5"] + 1.51) - 0.35) ** 2)

def objective(th):
    if np.any(th < 0) or np.any(th > 4): return 1e3, None
    m = tones(th)
    return train_err(th) + penalty(m) + 0.5 * (5 / NM_) * np.sum(np.log(np.maximum(th[: 2 * NM_], 1e-3)) ** 2), m

def run(th0, iters):
    best = [1e9, th0, None]
    def f(th):
        e, m = objective(th)
        if e < best[0]: best[:] = [e, th.copy(), m]
        return e
    step = 0.3 if len(th0) == 11 else 0.15
    minimize(f, th0, method="Nelder-Mead", options=dict(maxiter=iters, xatol=1e-3, fatol=1e-3,
             initial_simplex=np.vstack([th0] + [th0 + step * np.eye(len(th0))[i] for i in range(len(th0))])))
    return best

fmt = lambda m: ", ".join(f"{k} {v:.2f}" for k, v in m.items())
if __name__ == "__main__":
    if "--check" in sys.argv:   # the objective at the stored calibration (reproducibility check)
        th = np.array(fit[NAME]["calibration"]); e, m = objective(th); print(f"{NAME}: objective {e:.4f} at the stored calibration; {fmt(m)}"); sys.exit()
    one = np.ones(2 * NM_ + 1); m0 = tones(one)
    print(f"{NAME}, fitted curve: training {train_err(one):.2f}; {fmt(m0)}", flush=True)
    th0 = one
    if "--fine" in sys.argv and "calibration" in fit[NAME]:   # warm start: the stored calibration on the finer knots
        old = np.array(fit[NAME]["calibration"]); ok = np.array(fit[NAME].get("calibrationKnots", MK_COARSE)); n0 = len(ok) - 1
        th0 = np.concatenate([np.interp(MK[:-1], ok, np.append(old[:n0], 1.0)), np.interp(MK[:-1], ok, np.append(old[n0: 2 * n0], 1.0)), [old[2 * n0]]])
        print(f"  warm start: training {train_err(th0):.2f}; {fmt(tones(th0))}", flush=True)
    b = run(th0, int(os.environ.get("IT", 700 if len(th0) == 11 else 1200))); th = b[1]
    print(f"calibrated: training {train_err(th):.2f}; {fmt(b[2])}")
    print("  even x " + " ".join(f"{v:.3f}" for v in th[:NM_]) + " | odd x " + " ".join(f"{v:.3f}" for v in th[NM_: 2 * NM_])
          + f" (at |u| = {', '.join(f'{k:g}' for k in MK[:-1])}) | {'flux' if st == 'N' else 'bias'} x {th[2 * NM_]:.3f}")
    fit = json.load(open(PATH)); model = fit[NAME]["model"]   # re-read: another style's calibration may have written meanwhile
    fit[NAME]["residualFit"] = R0.tolist(); fit[NAME]["residual"] = (curve(th) - KN).tolist(); fit[NAME]["calibration"] = th.tolist()
    fit[NAME]["calibrationKnots"] = MK.tolist()
    if st == "N": model.update(ironAmount=FR["ironAmount"] * th[2 * NM_])
    else: model.update(k1=FR["k1"] * th[2 * NM_], k2=FR["k2"] * th[2 * NM_], c0=FR["c0"] * th[2 * NM_])
    json.dump(fit, open(PATH, "w"), indent=1)
    print("wrote the calibrated residual and front-end strength into sat_fit.json")
