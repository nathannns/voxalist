"""Black-box fit of Voxalist's Saturation to Soundtoys Decapitator (installed AU aufx,"DEC ",SToy):
Tube = style T, Iron = style N, Tape = style A. Writes sat_fit.json; gen_tables.py turns it into the header.

Model per style (one circuit; Decapitator's Drive is an input gain into it, STEP dB per Drive unit):
  v = G x -> [Iron: flux] -> u = v + bias(v) -> y = f(u) (one curve, linear between asinh-spaced knots)
  -> y + hf(l) HP1(y) + lf(l) BP(y) (Tube: l = u; Tape: l = an envelope of |v|) -> the style's small-signal response -> / G
The front end (FRONT) is kept fixed here: Tube's bias kernel was fitted to the per-cycle bias that bias_trace.py
measures on Decapitator's tone bursts (a vocal-error refinement collapsed the post-attack overshoot for no net gain,
so it is not used); Iron's flux was refined by Nelder-Mead on the time-domain error. This script fits the curve: a linear least
squares (variable projection) in the time domain on tone bursts + three sung takes (Gloria, Natal, Dia; VOX_1 is held
out), against Decapitator's TRUE response and latency (its reported latency is ~0.9 sample short), each sample weighted
by the local level and each case by its own distortion energy.
Usage: python3 sat_fit.py        (renders are cached by Threadline's Tools/TimeFX kit; ~5 min)"""
import glob, json, os, sys
sys.path.insert(0, os.environ.get("TIMEFX_DIR", os.path.expanduser("~/Projects/Threadline/Tools/TimeFX")))
import numpy as np
import kit
from concurrent.futures import ThreadPoolExecutor
from scipy.io import wavfile
from scipy.optimize import least_squares
from scipy.signal import bilinear, bilinear_zpk, lfilter, resample_poly, sosfilt, sosfreqz, zpk2sos

DEC, FS, P0 = 'aufx,DEC ,SToy', kit.FS, kit.P0
STYLES = {"tube": "T", "iron": "N", "tape": "A"}          # Voxalist type -> Decapitator style
STEP = {"T": 2.4, "N": 3.0, "A": 3.35}                     # dB of input gain per Decapitator Drive unit (drive_steps())
# Front ends. T: b = k1 LP_t1(g) - k2 LP_t2(g) + c0 LP_t3(|v|), g = max(|v| - th, 0)^p (per-cycle bias: a jump on
# loud notes, overshoot ~25 ms after the attack, settle). N: flux = soft limit on a 1-pole low-passed copy, residual
# differentiated back (Decapitator's N distorts more at LF), the pulse (pulse_trace.py), and a held-note bias
# u -= holdBias tanh(holdK LP(max(|v| - holdTh, 0)^holdP)), LP = holdPoles one-poles of holdTau: fitted by held_fit.py
# AFTER the curve, on top of it, so front() here leaves it out. A: none (a bias did not help).
FRONT = {"T": dict(biased=True, th=0.541195987, p=0.944410027, k1=12.1474754, t1=0.0148424645, k2=10.5466802,
                   t2=0.0194433035, c0=-0.318562689, t3=0.01),
         "N": dict(ironHz=143.181669, ironKnee=0.0959807881, ironAmount=0.020024187, pulsed=True, pulseTh=0.147,
                   pulseP=2.785, pulseFast=0.0327, pulseSlow=0.0253, pulseGain=3.310, pulseMax=1.412,
                   holdK=0.503357182, holdTh=1.16612235, holdP=1.21027853, holdTau=0.11829039, holdPoles=4, holdBias=1.58801752),
         "A": dict()}
# Level-dependent response after the curve: z = y + hf(l) HP1(y) + lf(l) BP(y) (one-pole high-pass at hpHz, band-pass
# at bpHz / bpQ); depths hf, lf piecewise linear on KM. Tube: l = u (Decapitator T's top moves within the cycle: an
# envelope instead matches its tones but costs VOX_1 2.4 -> 3.9 dB), depths fitted on single tones at these circuit
# levels (Drive 0) with the curve; the quiet levels keep them at 0 where T is still flat (-36 dBFS). Tape: l = a 10 ms
# envelope of |v| that reads a sine's peak (envTau), depths solved per level on Decapitator A's tone fundamentals
# (level_top(); a time-domain fit at 48 kHz chased the aliased harmonics of its hot tones and vocals went 0.5 -> 7 dB).
# Iron's response barely moves with level (< 0.15 dB).
MOD = {"T": dict(hpHz=9000.0, bpHz=160.0, bpQ=0.9, levels=(-42, -36, -30, -24, -18, -12, -6, 0)), "N": None,
       "A": dict(hpHz=9000.0, bpHz=4500.0, bpQ=0.7, envTau=0.01, onset=-20.0)}
# Steady 1 kHz tones (Drive, input dBFS), scored after 0.32 s (past Iron's pulse), pull the curve toward Decapitator's
# steady harmonics. Per style: (how, weight, lowest circuit level): "time" adds them as time-domain cases (Tube),
# "harm" as rows on their complex harmonics 1..6, each relative to its own size floored at -50 dBc (Iron: its
# harmonics swing too fast with level for time-domain rows to notice). Tape's are already within 10 %: none.
TONES = [(0, L) for L in range(-30, 1, 3)] + [(5, L) for L in (-12, -9, -6, -3, 0)] + [(2.5, -18)]
TONEFIT = {"T": ("time", 3.0, -21), "N": ("harm", 1.0, -24), "A": None}
SEC_DELAY = {"T": 0.90, "N": 0.78, "A": 0.95}             # samples of latency past the reported 62
SNIPPET = {"T": (2.0, 1.6), "N": (1.0, 3.0), "A": (1.0, 3.0)}  # vocal training windows the front ends were refined on
TAKES = {"gloria": "~/Desktop/NATAL/Gloria/Vox_1.wav", "natal": "~/Desktop/NATAL/Natal di hatiku/Vocals).wav",
         "dia": "~/Desktop/NATAL/Dia lahir untuk kami/*ocal*", "vox1": "~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"}
K, KC, KMAX = 97, 0.05, 16.0
KN = KC * np.sinh(np.linspace(-np.arcsinh(KMAX / KC), np.arcsinh(KMAX / KC), K))   # curve knots
KM = KC * np.sinh(np.linspace(-np.arcsinh(KMAX / KC), np.arcsinh(KMAX / KC), 33))  # modulation-depth knots
W0 = 4800                                                  # warm-up samples per fit case, not scored


# ---------------------------------------------------------------- Decapitator and test signals

def dec(x, style, drive):
    """Decapitator, Mix 100 %, AutoGain Off; the pre-roll lets a Style change finish (it does so on the message thread)."""
    y, lat = kit.render(DEC, x, [f"Style={style}", f"Drive={drive}", "AutoGain=Off", "Mix=100", "Punish=Off",
                                 "LowCut=20", "HighCut=20000", "Tone=0", "LowThump=Off"], extra=("--preroll", "500"))
    return np.concatenate([y[lat:, 0], np.zeros(lat)])


def tone(f, dbrms, sec=1.0):
    t = np.arange(int(sec * FS)) / FS
    return np.concatenate([np.zeros(P0), np.sqrt(2) * 10 ** (dbrms / 20) * np.sin(2 * np.pi * f * t)])


def harmonics(y, f, n=20, t0=0.4, sec=0.5):
    """Complex amplitudes of harmonics 1..n, phase against the tone's sine (a sine A sin -> -1j A)."""
    n0 = P0 + int(t0 * FS); s = y[n0: n0 + int(sec * FS)]
    t = (np.arange(len(s)) + n0 - P0) / FS; w = np.hanning(len(s))
    return np.array([2 * np.sum(s * w * np.exp(-2j * np.pi * k * f * t)) / w.sum() for k in range(1, n + 1)])


def bursts(levels):
    """1 kHz and 150 Hz bursts per level (0.3 s on, 0.2 s off), then a level step and two short 400 Hz hits."""
    z = lambda s: np.zeros(int(s * FS)); sine = lambda f, L, s: tone(f, L, s)[P0:]
    parts = [np.zeros(P0)]
    for L in levels:
        parts += [sine(1000, L, 0.3), z(0.2), sine(150, L, 0.3), z(0.2)]
    L = levels[len(levels) // 2]
    parts += [sine(1000, L - 18, 0.3), sine(1000, L, 0.3), sine(1000, L - 18, 0.3), z(0.15), sine(400, L, 0.05), z(0.05),
              sine(400, L, 0.05), z(0.2)]
    return np.concatenate(parts)


BURST_LEVELS = {0: (-24, -12, -6, 0), 2.5: (-18, -10, -4), 5: (-30, -21, -15, -9, -3)}


def take(name, sec=8.0, dbrms=-18.0):
    """The densest `sec` seconds of a sung take, its active RMS (whole file) set to `dbrms`."""
    sr, x = wavfile.read(glob.glob(os.path.expanduser(TAKES[name]))[0])
    x = x.astype(np.float64); x = x[:, 0] if x.ndim > 1 else x
    if sr != FS: x = resample_poly(x, FS, sr)
    x = x / np.sqrt(np.mean(x[np.abs(x) > 1e-4] ** 2))
    c = np.concatenate([[0], np.cumsum(x ** 2)]); m = int(sec * FS)
    start = np.argmax((c[m:] - c[:-m])[:: FS // 10]) * (FS // 10)
    return np.concatenate([np.zeros(P0), x[start: start + m] * 10 ** (dbrms / 20)])


def drive_steps(meas):
    """Level shift (dB) that lines each Drive's compression and H3-vs-level curves up with Drive 0's."""
    L = np.array(LEVELS, float)
    for st in STYLES.values():
        cur = {}
        for d in range(6):
            H = [meas[("tone", st, d, l)] for l in LEVELS]; a = np.sqrt(2) * 10 ** (L / 20)
            g0 = abs(H[0][0]) / a[0]
            cur[d] = (np.array([20 * np.log10(abs(h[0]) / aa / g0) for h, aa in zip(H, a)]), np.array([20 * np.log10(abs(h[2]) / abs(h[0])) for h in H]))
        for d in range(1, 6):
            def err(sh):
                e = []
                for k in (0, 1):
                    ref = np.interp(L + sh, L, cur[0][k], left=np.nan, right=np.nan)
                    m = ~np.isnan(ref) & (cur[d][k] > -70) & (ref > -70); e += list(cur[d][k][m] - ref[m])
                return np.sqrt(np.mean(np.square(e))) if len(e) > 3 else 99
            sh = min(np.arange(0, 30.01, 0.25), key=err)
            print(f"  {st} Drive {d}: +{sh:.2f} dB (rms {err(sh):.2f})")


# ---------------------------------------------------------------- measurements

LEVELS = tuple(range(-42, 1, 3)); FR = np.round(np.geomspace(20, 20000, 30)).astype(int); NI, IRPRE = 1 << 15, 512


def measure():
    jobs = [("ir", st) for st in STYLES.values()] + [("ss", st, d) for st in STYLES.values() for d in (0, 1, 2, 2.5, 3, 4, 5)]
    jobs += [("tone", st, d, L) for st in STYLES.values() for d in range(6) for L in LEVELS]
    jobs += [("resp", st, f) for st in STYLES.values() for f in FR]
    jobs += [("bursts", st, D) for st in STYLES.values() for D in BURST_LEVELS]
    jobs += [(f"{nm}{lv}", st, D) for nm in ("gloria", "natal", "dia") for lv in (-18, -10) for st in STYLES.values() for D in (0, 2.5, 5)]
    def run(j):
        kind, st = j[:2]
        if kind == "ir":          # impulse at P0; keep the oversampler's pre-ringing (before the reported latency)
            x = np.zeros(P0 + NI); x[P0] = 0.002
            return j, dec(x, st, 0)[P0 - IRPRE: P0 - IRPRE + NI] / 0.002
        if kind == "ss":
            return j, abs(harmonics(dec(tone(1000, -48), st, j[2]), 1000, 1)[0]) / (np.sqrt(2) * 10 ** (-48 / 20))
        if kind == "tone":
            return j, harmonics(dec(tone(1000, j[3]), st, j[2]), 1000)
        if kind == "resp":
            return j, harmonics(dec(tone(j[2], -50, 0.8), st, 0), j[2], 1, sec=0.3)[0]
        x = bursts(BURST_LEVELS[j[2]]) if kind == "bursts" else take(kind[:-3], dbrms=int(kind[-3:]))
        return j, (x, dec(x, st, j[2]))
    with ThreadPoolExecutor(6) as ex:
        return dict(ex.map(run, jobs))


def sections_db(p, f):
    """HP2 (fc, Q) . bell (fc, Q, dB) . bell (fc, Q, dB) . high shelf (fc, Q, dB): TptSvf's analog prototypes."""
    return 20 * np.log10(np.abs(sections(p, f)))


def sections(p, f):
    s = lambda fc: 1j * np.asarray(f, float) / fc
    hp = s(p[0]) ** 2 / (s(p[0]) ** 2 + s(p[0]) / p[1] + 1)
    def bell(fc, q, g):
        A = 10 ** (g / 40); z = s(fc); return (z * z + z * A / q + 1) / (z * z + z / (A * q) + 1)
    def hs(fc, q, g):
        A = 10 ** (g / 40); z = s(fc) / np.sqrt(A); k = 1 / q
        return A * A + (k * (1 - A) * A * z + 1 - A * A) / (z * z + k * z + 1)
    return hp * bell(*p[2:5]) * bell(*p[5:8]) * hs(*p[8:11])


def fit_response(meas, st):
    """Small-signal response from -50 dBFS tones (the impulse response is unreliable below ~200 Hz for N and A)."""
    m = np.array([20 * np.log10(abs(meas[("resp", st, f)])) for f in FR])
    m -= np.interp(1000, FR, m)
    x0 = [22, 0.7, 120, 0.7, 0.5, 800, 0.7, -0.3, 12000, 0.7, 1.0]
    lo = [5, 0.3, 40, 0.2, -6, 200, 0.2, -6, 2000, 0.3, -12]; hi = [60, 2, 400, 4, 6, 8000, 4, 6, 24000, 2, 12]
    r = least_squares(lambda p: sections_db(p, FR) - m, x0, bounds=(lo, hi))
    return r.x, float(np.sqrt(np.mean(r.fun ** 2))), float(np.max(np.abs(r.fun)))


# ---------------------------------------------------------------- the model and the fit

def onepole(x, tau, n=1):
    a = 1 - np.exp(-1 / (tau * FS))
    for _ in range(n): x = lfilter([a], [1, -(1 - a)], x)
    return x


def front(x, st, D):
    """Everything before the curve: input gain, flux, bias. Returns (u, G). Iron's held-note bias is left out: it was
    fitted afterwards, on top of this curve (held_fit.py)."""
    G = 10 ** (STEP[st] * D / 20); v = G * x; m = FRONT[st]
    if m.get("ironAmount"):
        a = 1 - np.exp(-2 * np.pi * m["ironHz"] / FS)
        z = lfilter([a], [1, -(1 - a)], v)
        r = m["ironAmount"] * (z / np.sqrt(1 + (z / m["ironKnee"]) ** 2) - z)
        v = v + lfilter([1, -(1 - a)], [a], r)
    u = v
    if m.get("biased"):
        av = np.abs(v); g = np.maximum(av - m["th"], 0) ** m["p"]
        u = u + m["k1"] * onepole(g, m["t1"]) - m["k2"] * onepole(g, m["t2"]) + m["c0"] * onepole(av, m["t3"])
    if m.get("pulsed"):   # fast envelope (2 poles) minus its slow follower (3 more): bias_trace.py N
        g = np.maximum(np.abs(v) - m["pulseTh"], 0) ** m["pulseP"]
        ef = onepole(g, m["pulseFast"], 2); es = onepole(ef, m["pulseSlow"], 3)
        u = u - m["pulseMax"] * np.tanh(m["pulseGain"] * (ef - es) / m["pulseMax"])
    return u, G


def hp_sos(sec):
    w = 2 * FS * np.tan(np.pi * sec[0] / FS)
    zd, pd, kd = bilinear_zpk(np.zeros(2), np.roots([1, w / sec[1], w * w]), 1.0, FS)
    sos = zpk2sos(zd, pd, kd); _, h = sosfreqz(sos, [0.45 * FS], fs=FS); sos[0, :3] /= abs(h[0])
    return sos


def mod_filters(md):
    """TPT one-pole high-pass and TptSvf band-pass (unity peak) = bilinear, prewarped at their corners."""
    g = np.tan(np.pi * md["hpHz"] / FS); w = 2 * FS * np.tan(np.pi * md["bpHz"] / FS)
    return (np.array([1, -1]) / (1 + g), np.array([1, (g - 1) / (1 + g)])), bilinear([w / md["bpQ"], 0], [1, w / md["bpQ"], w * w], FS)


def true_response(st, sec, ir, m):
    """Decapitator's response (1 kHz = 0 dB) on an m-point rfft grid: tone-fitted sections + latency below 2 kHz,
    the impulse response (pre-ringing at negative time) above 4 kHz."""
    F = np.fft.rfftfreq(m, 1 / FS)
    hm = np.zeros(m); hm[: NI - IRPRE] = ir[IRPRE:]; hm[m - IRPRE:] = ir[:IRPRE]
    Hi = np.fft.rfft(hm); Hi /= abs(Hi[np.argmin(abs(F - 1000))])
    Hs = sections(sec, np.maximum(F, 1e-3)) / abs(sections(sec, [1000.0])[0]) * np.exp(-2j * np.pi * F * SEC_DELAY[st] / FS)
    w = 0.5 - 0.5 * np.cos(np.pi * np.clip(np.log2(np.maximum(F, 1e-3) / 2000.0), 0, 1))
    return Hs * (1 - w) + Hi * w


LT_F, LT_LEVELS = (4000, 8000, 10922, 14000), (-48, -42, -36, -30, -24, -18, -12, -6, 0)
def level_top(st, md):
    """Tape: (1 + d HP(f) + c BP(f)) / (the same at 1 kHz) = Decapitator's (f re 1 kHz at L) / (the same at -60 dBFS),
    least squares per level on the fundamentals of LT_F (analog HP / BP: the module runs at >= 88.2 kHz), at Drive 0 /
    2.5 / 5; the depths are tabulated against the envelope (a sine reads its peak, sqrt2 10^(c/20)), 0 up to the onset
    level, linear in log(level) between levels (3-point running mean), held above the loudest."""
    hp = lambda f: (1j * f / md["hpHz"]) / (1 + 1j * f / md["hpHz"])
    bp = lambda f: (1j * f / md["bpHz"] / md["bpQ"]) / (1 - (f / md["bpHz"]) ** 2 + 1j * f / md["bpHz"] / md["bpQ"])
    on, off = 0.4, 0.4; t = np.arange(int(on * FS)) / FS; pts = []
    seq = [np.zeros(P0)]
    for f in (1000,) + LT_F:
        for L in (-60,) + LT_LEVELS: seq += [np.sqrt(2) * 10 ** (L / 20) * np.sin(2 * np.pi * f * t), np.zeros(int(off * FS))]
    x = np.concatenate(seq)
    for D in (0, 2.5, 5):
        y = dec(x, st, D); H = {}; i = 0
        for f in (1000,) + LT_F:
            for L in (-60,) + LT_LEVELS:
                a = P0 + int(i * (on + off) * FS) + int(0.2 * FS); n = int(0.18 * FS); w = np.hanning(n)
                H[(f, L)] = np.sum(y[a: a + n] * w * np.exp(-2j * np.pi * f * (np.arange(n) + int(0.2 * FS)) / FS)) / 10 ** (L / 20); i += 1
        for L in LT_LEVELS:
            R = np.array([(H[(f, L)] / H[(1000, L)]) / (H[(f, -60)] / H[(1000, -60)]) for f in LT_F])
            A = np.array([[hp(f) - hp(1000), bp(f) - bp(1000)] for f in LT_F])
            dc = np.linalg.lstsq(np.vstack([A.real, A.imag]), np.concatenate([(R - 1).real, (R - 1).imag]), rcond=None)[0]
            pts.append((L + STEP[st] * D, *dc))
    pts.sort(); e0 = np.sqrt(2) * 10 ** (md["onset"] / 20)
    xs = np.log(np.concatenate([[e0], [np.sqrt(2) * 10 ** (c / 20) for c, *_ in pts if c > md["onset"]]]))
    out = []
    for k in (1, 2):
        ys = np.concatenate([[0.0], [p[k] for p in pts if p[0] > md["onset"]]])
        ys = np.convolve(np.pad(ys, 1, mode="edge"), np.ones(3) / 3, "valid"); ys[0] = 0.0
        out.append(np.array([np.interp(np.log(u), xs, ys) if u > e0 else 0.0 for u in KM]))
    return out


def hat(u, kn=KN):
    u = np.clip(u, kn[0], kn[-1]) if kn is KM else u   # modulation depths are held beyond their knots
    i = np.clip(np.searchsorted(kn, u) - 1, 0, len(kn) - 2); t = (u - kn[i]) / (kn[i + 1] - kn[i])
    W = np.zeros((len(u), len(kn))); r = np.arange(len(u)); W[r, i] = 1 - t; W[r, i + 1] = t
    return W


LVF = (60, 150, 400, 6000, 11000, 14000)
def lvseq(L, on=0.25, off=0.1):
    """Single tones at LVF, each 0.25 s, at one level: the response's level dependence."""
    t = np.arange(int(on * FS)) / FS; parts = [np.zeros(P0)]
    for f in LVF: parts += [np.sqrt(2) * 10 ** (L / 20) * np.sin(2 * np.pi * f * t), np.zeros(int(off * FS))]
    return np.concatenate(parts)


def cases(meas, st, sec):
    """Fit cases as (D, x, target in the fit domain, weights, warm-up), in three groups: "base" = bursts + three sung
    takes, "tones" = steady 1 kHz tones (TONEFIT), "lv" = the level-response tones (MOD). Each case counts by its own
    distortion energy."""
    sos = hp_sos(sec); ir = meas[("ir", st)]; tf = TONEFIT[st]
    raw = {"base": [(D, *(v[P0 - W0:] for v in meas[("bursts", st, D)]), W0) for D in BURST_LEVELS], "tones": [], "lv": []}
    t0, dur = SNIPPET[st]                            # seconds into each take's densest 8 s, length; + 0.1 s warm-up
    for nm in ("gloria", "natal", "dia"):
        for lv in (-18, -10):
            for D in (0, 2.5, 5):
                x, y = meas[(f"{nm}{lv}", st, D)]; a = P0 + int(t0 * FS); b = P0 + int((t0 + dur) * FS)
                raw["base"].append((D, x[a - W0: b], y[a - W0: b], W0))
    for D, L in (TONES if tf else ()):
        if L + STEP[st] * D >= tf[2]:
            x = tone(1000, L); raw["tones"].append((D, x[P0: P0 + FS // 2], dec(x, st, D)[P0: P0 + FS // 2], int(0.32 * FS)))
    body = np.zeros(len(lvseq(0)))                 # level-response tones: scored on their bodies only, not on the gaps
    for i in range(len(LVF)):
        a = P0 + int(i * 0.35 * FS); body[a + int(0.02 * FS): a + int(0.25 * FS)] = 1.0
    for L in (MOD[st] or {}).get("levels", ()):
        x = lvseq(L); raw["lv"].append((0, x[P0 - W0:], dec(x, st, 0)[P0 - W0:], W0, body[P0 - W0:]))
    out = {}
    for group, items in raw.items():
        out[group] = []
        for D, x, y, warm, *mask in items:
            y = y / meas[("ss", st, D)]
            m = 1 << int(np.ceil(np.log2(len(x) + 8192))); H = true_response(st, sec, ir, m)
            F = np.fft.rfftfreq(m, 1 / FS); _, hpf = sosfreqz(sos, np.maximum(F, 8.0), fs=FS)
            R = H / hpf; R[F < 8.0] = R[np.argmin(abs(F - 8.0))]
            tg = np.fft.irfft(np.fft.rfft(y, m) / R, m)[: len(x)]
            lin = np.fft.irfft(np.fft.rfft(x, m) * H, m)[: len(x)]
            env = onepole(np.abs(x), 0.02); env = np.maximum(env, onepole(np.abs(x)[::-1], 0.02)[::-1])
            w = 1 / (env + 0.05 * np.sqrt(np.mean(x[np.abs(x) > 1e-5] ** 2)))
            if mask: w = w * mask[0]
            rel = np.sum(((y - lin) * w)[warm:] ** 2) / np.sum((y * w)[warm:] ** 2); w /= np.sqrt(max(rel, 1e-4))
            if group == "tones" and tf[0] == "time": w = w * tf[1]
            out[group].append((D, x, tg, w, warm))
    return out


def harmonic_rows(st, sos, tones, nh=6):
    """Rows (curve columns -> complex harmonics 1..nh of a steady tone) and their targets, each scaled by 1 / its own
    size (floored at -50 dBc of the fundamental). The fundamental pins the steady compression: without it Iron at
    Drive 100 compressed a steady 0 dBFS tone 11.3 dB where Decapitator N does 17.7, and loud Gloria missed by 3.8 dB."""
    rows, rhs = [], []
    for D, x, tg, w, warm in tones:
        u, G = front(x, st, D); A = sosfilt(sos, hat(u), axis=0) / G; n = len(x) - warm
        E = np.exp(-2j * np.pi * 1000 * np.outer(np.arange(1, nh + 1), np.arange(n) / FS)) * np.hanning(n)
        PA = E @ A[warm:]; Pt = E @ tg[warm:]
        for k in range(nh):
            s_ = 1 / max(abs(Pt[k]), 10 ** (-50 / 20) * abs(Pt[0]))
            rows += [PA[k].real * s_, PA[k].imag * s_]; rhs += [Pt[k].real * s_, Pt[k].imag * s_]
    return np.array(rows), np.array(rhs)


def fit(meas, st, sec, rounds=4, lam=1e-4, lam_curv=1e-4, lam_mod=1e-3, dec_=3):
    """Variable projection in the time domain, alternating two linear solves: the curve T (values at KN) with the
    modulation depths fixed, and the depths (hf, lf at KM, zero at u = 0) with the curve fixed.
    Model in the fit domain: HP2(z) / G, z = f(u) + hf(u) HP1(f(u)) + lf(u) BP(f(u))."""
    sos = hp_sos(sec); md = MOD[st] if MOD[st] and "levels" in MOD[st] else None; tf = TONEFIT[st]; groups = cases(meas, st, sec)
    csT = groups["base"] + (groups["tones"] if tf and tf[0] == "time" else [])   # the curve's cases
    csM = groups["base"] + groups["lv"]                                          # the depths' cases
    frT = [front(x, st, D) for D, x, *_ in csT]; frM = [front(x, st, D) for D, x, *_ in csM]
    hrows = harmonic_rows(st, sos, groups["tones"]) if tf and tf[0] == "harm" else None
    j = K // 2; e = np.zeros(K); e[j + 1] = 1 / (KN[j + 1] - KN[j - 1]); e[j - 1] = -e[j + 1]
    h = np.diff(KN); C = np.zeros((K - 2, K))     # true curvature (slope change per unit u), so the dense knots near 0
    for i in range(1, K - 1):                      # stay smooth: else the small-signal gain wanders (+0.3 dB at -40 dBFS)
        c = 1 / np.sqrt(0.5 * (h[i - 1] + h[i])); C[i - 1, i - 1: i + 2] = c / h[i - 1], -c * (1 / h[i - 1] + 1 / h[i]), c / h[i]
    T = np.interp(KN, KN, KN); hf = np.zeros(len(KM)); lf = np.zeros(len(KM))
    idx = [k for k in range(len(KM)) if k != len(KM) // 2]
    (bh, ah), (bb, ab) = mod_filters(md) if md else ((None, None), (None, None))
    for it in range(rounds if md else 1):
        AtA = np.zeros((K, K)); Atb = np.zeros(K); n = 0
        for (D, x, tg, w, warm), (u, G) in zip(csT, frT):
            W = hat(u)
            if md:
                Hm = hat(u, KM)
                W = W + (Hm @ hf)[:, None] * lfilter(bh, ah, W, axis=0) + (Hm @ lf)[:, None] * lfilter(bb, ab, W, axis=0)
            A = sosfilt(sos, W, axis=0)[warm::dec_] / G * w[warm::dec_, None]; b = tg[warm::dec_] * w[warm::dec_]
            AtA += A.T @ A; Atb += A.T @ b; n += len(b)
        if hrows is not None:
            Hr, hb = hrows; AtA += tf[1] * n * Hr.T @ Hr / len(hb); Atb += tf[1] * n * Hr.T @ hb / len(hb)
        D2 = np.diff(np.eye(K), 2, axis=0) * np.sqrt(lam)
        T = np.linalg.solve(AtA + n * D2.T @ D2 + lam_curv * n * C.T @ C + 1e3 * n * np.outer(e, e), Atb + 1e3 * n * e)
        T = T - np.interp(0.0, KN, T); T = T / ((T[j + 1] - T[j - 1]) / (KN[j + 1] - KN[j - 1]))
        if not md: break
        P = 2 * len(idx); AtA = np.zeros((P, P)); Atb = np.zeros(P); n = 0; err = sig = 0.0
        for (D, x, tg, w, warm), (u, G) in zip(csM, frM):
            y = np.interp(u, KN, T); Hm = hat(u, KM)[:, idx]
            W = sosfilt(sos, np.hstack([Hm * lfilter(bh, ah, y)[:, None], Hm * lfilter(bb, ab, y)[:, None]]), axis=0) / G
            r = tg - sosfilt(sos, y) / G
            A = W[warm::dec_] * w[warm::dec_, None]; b = r[warm::dec_] * w[warm::dec_]
            AtA += A.T @ A; Atb += A.T @ b; n += len(b); sig += np.sum(b * b)
        D2 = np.diff(np.eye(len(idx)), 2, axis=0)
        sol = np.linalg.solve(AtA + n * (np.kron(np.eye(2), D2.T @ D2) * lam_mod + 1e-6 * np.eye(P)), Atb)
        hf[idx] = sol[: len(idx)]; lf[idx] = sol[len(idx):]
        print(f"  {st} round {it}: residual after the curve {10 * np.log10(sig / max(np.sum([np.sum((c[2] * c[3])[c[4]::dec_] ** 2) for c in csM]), 1e-30)):.2f} dB, "
              f"hf at u = 0.25 / 0.5 / 1 / 2: " + " ".join(f"{np.interp(v, KM, hf):+.3f}" for v in (0.25, 0.5, 1, 2)), flush=True)
    return T, hf, lf


if __name__ == "__main__":
    meas = measure()
    if "--steps" in sys.argv: drive_steps(meas)
    only = [a for a in sys.argv[1:] if a in STYLES]
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sat_fit.json")
    out = json.load(open(path)) if only and os.path.exists(path) else {}
    out.update({"knots": KN.tolist(), "knotC": KC, "knotMax": KMAX, "modKnots": KM.tolist()})
    base = dict(stepDb=0.0, ironHz=0.0, ironKnee=1.0, ironAmount=0.0, biased=False, th=0.0, p=1.0, k1=0.0, t1=0.0,
                k2=0.0, t2=0.0, c0=0.0, t3=0.0, pulsed=False, pulseTh=0.0, pulseP=1.0, pulseFast=0.0, pulseSlow=0.0,
                pulseGain=0.0, pulseMax=1.0, holdK=0.0, holdTh=0.0, holdP=1.0, holdTau=0.0, holdPoles=0, holdBias=0.0)
    for name, st in STYLES.items():
        if only and name not in only: continue
        sec, rms, worst = fit_response(meas, st)
        T, hf, lf = fit(meas, st, sec)
        md = dict(dict(hpHz=9000.0, bpHz=160.0, bpQ=0.9, envTau=0.0), **(MOD[st] or {}))
        if md["envTau"]: hf, lf = level_top(st, md)
        out[name] = {"style": st, "model": dict(base, stepDb=STEP[st], **FRONT[st]), "residual": (T - KN).tolist(),
                     "sections": sec.tolist(), "modulation": {k: md[k] for k in ("hpHz", "bpHz", "bpQ", "envTau")},
                     "hf": hf.tolist(), "lf": lf.tolist()}
        print(f"{name} ({st}): response fit {rms:.3f} dB rms (worst {worst:.2f}); curve at u = 0.5 / 1 / 2: "
              + " / ".join(f"{np.interp(u, KN, T):+.3f}" for u in (0.5, 1.0, 2.0)), flush=True)
    json.dump(out, open(path, "w"), indent=1)
