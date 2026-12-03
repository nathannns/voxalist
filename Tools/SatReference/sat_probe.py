"""Voxalist Saturation (build/SatReference/sat_render, run at 96 kHz like inside the slot) vs Decapitator (48 kHz).
  tones: fundamental compression and H2 / H3 (dBc) at 100 Hz / 1 kHz / 4 kHz, -30 / -18 / -6 dBFS, Drive 0..100 %
  vocal: a real take at -18 dBFS RMS: distortion spectrum (output minus the linear response, 1/3 octaves, dB re the
         output) for both, and the RMS difference
  level: the top's level dependence: 10.9 kHz (and 150 Hz) re 1 kHz at each level minus the same at -60 dBFS, dB / deg
  heldout: the vocal metric on 15 s of each take that no fit saw (VOX_1 after 20 s; Gloria / Natal / Dia clear of their
         densest 8 s), -18 / -10 dBFS active RMS, Drive 0 / 50 / 100; total over the 24 cases
Usage: python3 sat_probe.py [tones] [vocal] [level] [heldout]     TAKES=a.wav:b.wav for other takes"""
import glob, os, subprocess, sys, tempfile
from scipy.io import wavfile
from scipy.signal import resample_poly
from sat_fit import *

VX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/SatReference/sat_render")
TYPE = {"tube": 0, "iron": 1, "tape": 2}


def vox(x48, name, drive_pct):
    """x at 48 kHz -> Voxalist at 96 kHz -> back to 48 kHz (the slot's 2x)."""
    d = tempfile.mkdtemp()
    wavfile.write(d + "/i.wav", 96000, resample_poly(x48, 2, 1).astype(np.float32))
    subprocess.run([VX, d + "/i.wav", d + "/o.wav", f"type={TYPE[name]}", f"drive={drive_pct}", "sib=0"], check=True)
    return resample_poly(wavfile.read(d + "/o.wav")[1].astype(np.float64), 1, 2)


def tones():
    for name, st in STYLES.items():
        print(f"{name} = {st}: comp dB / H2 / H3 dBc, Decapitator | Voxalist")
        for dp in (0, 50, 100):
            for f in (100, 1000, 4000):
                row = []
                for L in (-30, -18, -6):
                    x = tone(f, L)
                    s0 = [abs(harmonics(g(tone(f, -50)), f, 1)[0]) for g in (lambda z: dec(z, st, dp / 20), lambda z: vox(z, name, dp))]
                    hs = [harmonics(dec(x, st, dp / 20), f, 3), harmonics(vox(x, name, dp), f, 3)]
                    v = [(20 * np.log10(abs(h[0]) / s * 10 ** (-50 / 20) / 10 ** (L / 20)), *(20 * np.log10(np.abs(h[1:]) / abs(h[0])))) for h, s in zip(hs, s0)]
                    row.append(f"{L:+d}: {v[0][0]:+5.1f} {v[0][1]:5.1f} {v[0][2]:5.1f} | {v[1][0]:+5.1f} {v[1][1]:5.1f} {v[1][2]:5.1f}")
                print(f"  D{dp:3d} {f:5d} Hz  " + "   ".join(row))


def third_octaves(y):
    F = np.fft.rfftfreq(len(y), 1 / FS); P = np.abs(np.fft.rfft(y * np.hanning(len(y)))) ** 2
    c = 1000 * 2.0 ** (np.arange(-17, 14) / 3)
    return c, np.array([10 * np.log10(np.sum(P[(F >= f / 2 ** (1 / 6)) & (F < f * 2 ** (1 / 6))]) + 1e-30) for f in c])


def vocal():
    takes = os.environ.get("TAKES", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav")).split(os.pathsep)
    for path in takes:
        sr, x = wavfile.read(path)
        x = x.astype(np.float64); x = x[:, 0] if x.ndim > 1 else x
        if sr != FS: x = resample_poly(x, FS, sr)
        x = x[: int(FS * 20)]; act = np.abs(x) > 1e-4
        x = x * 10 ** (-18 / 20) / np.sqrt(np.mean(x[act] ** 2))
        xin = np.concatenate([np.zeros(kit.P0), x])
        for name, st in STYLES.items():
            for dp in (0, 50, 100):
                out = {}
                for tg, fn in (("DEC", lambda z: dec(z, st, dp / 20)), ("VX", lambda z: vox(z, name, dp))):
                    y = fn(xin); lin = fn(xin * 1e-3) * 1e3
                    n = min(len(y), len(lin))
                    c, D = third_octaves((y[:n] - lin[:n])[kit.P0:]); _, Y = third_octaves(y[:n][kit.P0:])
                    out[tg] = D - 10 * np.log10(np.sum(10 ** (Y / 10)))
                sel = (c > 60) & (c < 16000)
                diff = out["VX"][sel] - out["DEC"][sel]
                tot = [10 * np.log10(np.sum(10 ** (out[k][sel] / 10))) for k in ("DEC", "VX")]
                print(f"{os.path.basename(path)} {name} D{dp:3d}: distortion total {tot[0]:6.1f} / {tot[1]:6.1f} dB re output (Decapitator / Voxalist), "
                      f"band diff rms {np.sqrt(np.mean(diff ** 2)):.1f} dB  [" + " ".join(f"{v:+.0f}" for v in diff[::3]) + "]")


def level():
    FQ, LV = (150, 1000, 10922), (-60, -48, -42, -36, -30, -24, -18, -12, -6, 0)
    t = np.arange(int(0.4 * FS)) / FS; seq = [np.zeros(P0)]
    for f in FQ:
        for L in LV: seq += [np.sqrt(2) * 10 ** (L / 20) * np.sin(2 * np.pi * f * t), np.zeros(int(0.4 * FS))]
    x = np.concatenate(seq)
    def fund(y):
        H = {}; i = 0
        for f in FQ:
            for L in LV:
                a = P0 + int(i * 0.8 * FS) + int(0.2 * FS); n = int(0.18 * FS); w = np.hanning(n)
                H[(f, L)] = np.sum(y[a: a + n] * w * np.exp(-2j * np.pi * f * (np.arange(n) + int(0.2 * FS)) / FS)); i += 1
        return H
    for name, st in STYLES.items():
        for dp in (0, 100):
            H = [fund(dec(x, st, dp / 20)), fund(vox(x, name, dp))]
            for f in (10922, 150):
                q = [[(h[(f, L)] / h[(1000, L)]) / (h[(f, -60)] / h[(1000, -60)]) for L in LV[1:]] for h in H]
                print(f"{name} D{dp:3d} {f:5d} Hz re 1 kHz, Decapitator | Voxalist: " + "  ".join(
                    f"{L:+d} {20 * np.log10(abs(a)):+.2f}/{np.degrees(np.angle(a)):+.1f} | {20 * np.log10(abs(b)):+.2f}/{np.degrees(np.angle(b)):+.1f}"
                    for L, a, b in zip(LV[1:], *q)))


def heldout():
    segs = []
    for nm in ("vox1", "gloria", "natal", "dia"):
        sr, x = wavfile.read(glob.glob(os.path.expanduser(TAKES[nm]))[0])
        x = x.astype(np.float64); x = x[:, 0] if x.ndim > 1 else x
        if sr != FS: x = resample_poly(x, FS, sr)
        x = x / np.sqrt(np.mean(x[np.abs(x) > 1e-4] ** 2)); c = np.concatenate([[0], np.cumsum(x ** 2)])
        dense = np.argmax((c[8 * FS:] - c[: -8 * FS])[:: FS // 10]) * (FS // 10); a = 20 * FS
        if nm != "vox1":   # the busiest 15 s clear of the densest 8 s (the fit's windows)
            ok = [s0 for s0 in range(0, len(x) - 15 * FS, FS // 2) if not (s0 + 15 * FS > dense - FS and s0 < dense + 9 * FS)]
            a = max(ok, key=lambda s0: c[s0 + 15 * FS] - c[s0])
        segs.append((nm, x[a: a + 15 * FS]))
    for name, st in STYLES.items():
        tot = []
        for nm, seg in segs:
            for lv in (-18, -10):
                xin = np.concatenate([np.zeros(P0), seg * 10 ** (lv / 20)])
                for dp in (0, 50, 100):
                    out = []
                    for fn in (lambda z: dec(z, st, dp / 20), lambda z: vox(z, name, dp)):
                        y = fn(xin); lin = fn(xin * 1e-3) * 1e3; n = min(len(y), len(lin))
                        c, Dd = third_octaves((y[:n] - lin[:n])[P0:]); _, Y = third_octaves(y[:n][P0:])
                        out.append(Dd - 10 * np.log10(np.sum(10 ** (Y / 10))))
                    sel = (c > 60) & (c < 16000); tot.append(np.sqrt(np.mean((out[1][sel] - out[0][sel]) ** 2)))
        print(f"{name}: held-out vocal distortion-spectrum difference, total over 24 cases {np.sum(tot):.1f} dB "
              f"(mean {np.mean(tot):.2f}, worst {np.max(tot):.1f})")


if __name__ == "__main__":
    for nm in sys.argv[1:] or ["tones", "vocal"]:
        globals()[nm]()
