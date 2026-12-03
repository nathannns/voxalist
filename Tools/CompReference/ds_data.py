"""Sibilant-rich vocal for the De-Esser fit: every "s" event of a take (5 ms windows whose 7.5-14 kHz band is loud and
close to the full level), each with 0.25 s around it, concatenated (60 ms of silence between). Resampled to 48 kHz."""
import numpy as np, os
from scipy.io import wavfile
from scipy.signal import butter, sosfilt, resample_poly
import comp_probe as cp

FS = cp.FS
TAKES = {"vox1": "~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav", "gloria": "~/Desktop/NATAL/Gloria/Vox_1.wav",
         "dialahir": "~/Desktop/NATAL/Dia lahir untuk kami/(Vocals)_1.wav", "natal": "~/Desktop/NATAL/Natal di hatiku/Vocals).wav"}


def load(name):
    sr, v = wavfile.read(os.path.expanduser(TAKES[name]))
    v = v.astype(np.float64); v = v[:, 0] if v.ndim > 1 else v
    if np.abs(v).max() > 2: v /= 2147483648.0 if np.abs(v).max() > 40000 else 32768.0
    return resample_poly(v, 160, 147) if sr == 44100 else v


def s_events(name, t0=0.0, t1=1e9, pad=0.25, max_seconds=60.0):
    x = load(name)[int(t0 * FS):int(t1 * FS)]
    win = int(0.005 * FS); nw = len(x) // win
    rd = lambda z: np.array([cp.rms_db(z[i * win:(i + 1) * win]) for i in range(nw)])
    s = rd(sosfilt(butter(6, [7500, 14000], "bandpass", fs=FS, output="sos"), x)); full = rd(x)
    hit = (s > -48) & (s - full > -14)
    idx = np.where(hit)[0]
    if len(idx) == 0: return np.zeros(0), 0
    spans, a, b = [], idx[0], idx[0]
    for i in idx[1:]:
        if i - b > int(pad / 0.005): spans.append((a, b)); a = i
        b = i
    spans.append((a, b))
    out, gap, n = [], np.zeros(int(0.06 * FS)), 0
    for a, b in spans:
        seg = x[max(0, a * win - int(pad * FS)):(b + 1) * win + int(pad * FS)]
        out += [seg, gap]; n += 1
        if sum(len(o) for o in out) > max_seconds * FS: break
    return np.concatenate(out), n


if __name__ == "__main__":
    for name in TAKES:
        z, n = s_events(name)
        print(f"{name}: {n} events, {len(z) / FS:.1f} s, peak {20 * np.log10(np.abs(z).max() + 1e-12):.1f} dBFS")


SETTINGS = [(-36, 6, 0, 0), (-42, 10, 0, 0), (-30, 12, 0, 0), (-36, 6, 1, 0), (-30, 12, 1, 0), (-42, 10, 0, 1)]


def export(path, takes, settings=SETTINGS, thr_shift=None, lookahead=True):
    """kind 4 cases (fit_common format, 5 ms windows): weight 10 where Pro-DS cuts > 0.3 dB, 1 elsewhere above
    the take's max - 50 dB. thr_shift[name] moves every Threshold (quiet takes)."""
    cases = []
    win = int(0.005 * FS)
    for name in takes:
        x, _ = s_events(name)
        nw = len(x) // win
        vin = np.array([cp.rms_db(x[i * win:(i + 1) * win]) for i in range(nw)])
        for st in settings:
            st = (st[0] + (thr_shift or {}).get(name, 0),) + tuple(st[1:])
            y = cp.render("PRODS" if lookahead else "PRODS0", x, **cp.prods(*st))
            g = np.array([cp.rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
            wt = (vin > vin.max() - 50) * (1.0 + 9.0 * (g < -0.3))
            wt[-3:] = 0
            cases.append((4, 0.005, list(st) + [7500, 14000, 0.0 if lookahead else 1.0], x, g, wt))
    cp.write_cases(path, cases)


if __name__ == "__main__" and False:
    pass


BANDS_TRAIN = [(7500, 14000), (6000, 20000), (4000, 10000), (5000, 14000), (8500, 17000)]
BANDS_UNSEEN = [(6500, 12000), (3000, 8000)]


def export_bands(path, bands):
    """kind 3 cases: Pro-DS Allround cut of one -20 dBFS tone swept across each detection band (Threshold -40, Range 12)."""
    cases = []
    t = np.arange(int(1.5 * FS)) / FS
    for hp, lp in bands:
        for f in np.round(np.geomspace(hp / 2.2, min(lp * 1.5, 21000), 12), -1):
            x = np.sqrt(2) * 10 ** (-20 / 20) * np.sin(2 * np.pi * f * t)
            y = cp.render("PRODS", x, **cp.prods(-40, 12, 1, 0, hp, lp))
            a, b = int(0.6 * len(x)), int(0.95 * len(x))
            cases.append((3, float(f), [-40, 12, 1, 0, hp, lp], x, [20 * np.log10(cp.amp_at(y[a:b], f) / cp.amp_at(x[a:b], f))], [1.0]))
    cp.write_cases(path, cases)
