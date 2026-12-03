"""Black-box comparison of FET (1176) and opto (LA-2A) compressor plugins with Voxalist's modules.
Targets: CLA76B / CLA76U (Waves CLA-76 Blacky / Bluey), IK76 (IK Black 76), CLA2A, IK2A, VXFET, VXOPTO.
Usage: python3 comp_probe.py <test> [targets...]   tests: static timing harmonics response"""
import hashlib, os, re, subprocess, sys, tempfile
import numpy as np
from scipy.io import wavfile

FS = 48000
HOST = os.path.expanduser("~/Projects/Threadline/build-timefx/TimeFXHost/TimeFXHost_artefacts/Release/TimeFXHost")
VX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/CompReference/vx_render")
CACHE = os.path.join(tempfile.gettempdir(), "voxalist-compref"); os.makedirs(CACHE, exist_ok=True)
PRE = 0.5  # seconds of silence before every stimulus

PLUGINS = {
    "CLA76B": ("aufx,76CS,ksWV", ["Revision=Blacky", "Analog=Off", "Mix=100", "Auto Makeup=Off", "Trim=0"]),
    "CLA76U": ("aufx,76CS,ksWV", ["Revision=Bluey", "Analog=Off", "Mix=100", "Auto Makeup=Off", "Trim=0"]),
    "IK76":   ("aufx,Tr15,Ikmm", []),
    "CLA2A":  ("aufx,LA2S,ksWV", ["Analog=Off", "Mix=100", "Auto Makeup=Off", "Trim=0"]),
    "IK2A":   ("aufx,Tr16,Ikmm", []),
    "CLA3A":  ("aufx,LA3S,ksWV", ["Analog=Off", "Mix=100", "Auto Makeup=Off", "Trim=0"]),
    "DBX160": ("aufx,VN5S,ksWV", ["Noise=Off", "Mix L/M=100", "Mix R/S=100", "Comp Mode=STEREO", "Input L/M=0", "Input R/S=0"]),
    "SSLC":   ("aufx,SLCS,ksWV", ["ANLG=Out", "Mix=100", "Trim=0", "SC Filter=Off", "AutoFade=Off", "IN=In"]),
    "IKBUS":  ("aufx,Tr23,Ikmm", []),
    "PRODS":  ("aumf,FPSr,FabF", ["Lookahead Enabled=1", "Lookahead=10", "Stereo Link=100", "Input Level=0", "Output Level=0", "Oversampling=0"]),
    "PRODS0": ("aumf,FPSr,FabF", ["Lookahead Enabled=0", "Lookahead=10", "Stereo Link=100", "Input Level=0", "Output Level=0", "Oversampling=0"]),
    "PROC2":  ("aumf,FC2p,FabF", ["Style=0", "Auto Gain=0", "Range=60", "Lookahead=0", "Hold=0", "Mix=100", "Wet Gain=0", "Oversampling=0"]),
    "RVOX":   ("aufx,MXVS,ksWV", []),
    "MV2":    ("aufx,MV2S,ksWV", []),
    "VR":     ("aufx,RDRS,ksWV", ["Music Sensitivity=0", "Automation Mode=0"]),
}
VXTYPES = {"VXFETB": (7, {"fetRev": 1}), "VXFETU": (7, {"fetRev": 0}), "VXOPTO": (8, {}), "VXOPTO3": (12, {}),
           "VX160": (5, {"c160OverEasy": 0}), "VXBUS": (6, {}), "VXCOMP": (4, {"platMakeup": 0}), "VXDS": (9, {}), "VXRIDER": (14, {}), "VXDYNAMIX": (13, {}), "VXRENVOX": (15, {})}


def render(target, x, **p):
    """x mono -> mono output (latency removed). p: the target's own parameter names/values."""
    x = np.concatenate([np.zeros(int(PRE * FS)), np.asarray(x, np.float64)]).astype(np.float32)
    key = hashlib.sha1(repr((target, sorted(p.items()), os.path.getmtime(VX) if target in VXTYPES else 0)).encode() + x.tobytes()).hexdigest()[:16]
    out = os.path.join(CACHE, key + ".wav"); latf = out + ".lat"
    if not os.path.exists(out):
        inp = os.path.join(CACHE, key + ".in.wav"); wavfile.write(inp, FS, np.stack([x, x], 1))
        if target in VXTYPES:
            typ, fixed = VXTYPES[target]
            r = subprocess.run([VX, inp, out, f"type={typ}", *[f"{k}={v}" for k, v in {**fixed, **p}.items()]], capture_output=True, text=True)
        else:
            plug, base = PLUGINS[target]
            sets = [a for s in base + [f"{k}={v}" for k, v in p.items()] for a in ("--set", s)]
            r = subprocess.run([HOST, plug, *sets, "--in", inp, "--out", out], capture_output=True, text=True, timeout=900)
        m = re.search(r"latency (\d+)", r.stdout)
        if not m or not os.path.exists(out):
            raise RuntimeError(f"{target} {p}: {r.stdout[-400:]} {r.stderr[-400:]}")
        open(latf, "w").write(m.group(1)); os.remove(inp)
    lat = int(open(latf).read())
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    y = np.concatenate([y[lat:], np.zeros(lat)])
    return y[int(PRE * FS):]


def tone(f, levels, seg):
    """Staircase of sine RMS levels (dBFS), seg seconds each."""
    lv = np.repeat(np.asarray(levels, float), int(seg * FS))
    return np.sqrt(2) * 10 ** (lv / 20) * np.sin(2 * np.pi * f * np.arange(len(lv)) / FS), lv


def rms_db(s):
    return 20 * np.log10(np.sqrt(np.mean(s ** 2)) + 1e-15)


def amp_at(s, f):
    """Amplitude of the f component over a whole number of cycles (s long enough)."""
    n = len(s); t = np.arange(n) / FS
    return 2 * np.abs(np.mean(s * np.exp(-2j * np.pi * f * t)))


# ------------------------------------------------------------------ settings per target

def fet(target, inp, ratio="4", atk=4, rel=4, out=0.0):
    """inp: the target's own Input value; ratio: 4 8 12 20 All."""
    if target.startswith("CLA76"):
        return dict(Input=inp, Output=out, Attack=atk, Release=rel, Ratio=ratio)
    if target == "IK76":
        return {"Input Gain": inp, "Output Gain": out, "Ratio": ratio, "Attack": atk, "Release": rel}
    idx = {"4": 0, "8": 1, "12": 2, "20": 3, "All": 4}[ratio]
    return dict(fetIn=inp, fetOut=out, fetAtk=atk, fetRel=rel, fetRatio=idx)


def static_curve(target, inp, ratio, f=1000.0, levels=np.arange(-60, 1, 2.0), seg=0.35):
    x, lv = tone(f, levels, seg)
    y = render(target, x, **fet(target, inp, ratio))
    n = int(seg * FS); w = int(0.15 * FS)
    gains = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(levels)])
    return levels, gains - gains[0]   # GR relative to the quietest step


def test_static(targets):
    ins = INPUT
    for ratio in ("4", "8", "12", "20", "All"):
        print(f"\nratio {ratio}: gain change (dB) vs input level (dBFS RMS, 1 kHz), Input per target {[(t, ins[t]) for t in targets]}")
        rows = {t: static_curve(t, ins[t], ratio) for t in targets}
        lv = rows[targets[0]][0]
        print("  level " + " ".join(f"{t:>8s}" for t in targets))
        for i, L in enumerate(lv):
            if i % 2 == 0:
                print(f"  {L:5.0f} " + " ".join(f"{rows[t][1][i]:8.2f}" for t in targets))



INPUT = {"CLA76B": -20, "CLA76U": -20, "IK76": -20, "VXFETB": 10, "VXFETU": 10}   # VX Input = CLA Input + 30
LOUD = {"CLA76B": -20, "CLA76U": -24, "IK76": -16, "VXFETB": -20, "VXFETU": -24}   # ~10 dB GR at ratio 4


def gain_track(y, x, f, hop_ms=0.25):
    def amp(s):
        t = np.arange(len(s)) / FS
        w = max(4, int(FS / f * 2))
        return np.abs(np.convolve(s * np.exp(-2j * np.pi * f * t), np.ones(w) / w, mode="same"))
    g = 20 * np.log10(np.maximum(amp(y), 1e-12) / np.maximum(amp(x), 1e-12))
    hop = int(FS * hop_ms / 1000)
    return np.arange(len(y))[::hop] / FS, g[::hop]


def test_timing(targets):
    """-50 -> loud (~10 dB GR) for 1 s -> -50 for 2 s, 1 kHz, ratio 4. Attack ms to 63/90 %, release gain at times."""
    TR = (0.01, 0.05, 0.1, 0.2, 0.4, 0.8, 1.6)
    for dial in (1, 4, 7):
        print(f"\nAttack = Release = {dial}")
        for t in targets:
            x, _ = tone(1000, [-50, LOUD[t], -50], 0.5)
            x, _ = tone(1000, [-50] * 1 + [LOUD[t]] * 2 + [-50] * 4, 0.5)
            y = render(t, x, **fet(t, INPUT[t], "4", dial, dial))
            tt, g = gain_track(y, x, 1000)
            g0 = np.median(g[(tt > 0.3) & (tt < 0.45)])
            g = g - g0
            final = np.median(g[(tt > 1.3) & (tt < 1.48)])
            att = [next(((tt[i] - 0.5) * 1000 for i in range(len(tt)) if tt[i] >= 0.5 and g[i] <= frac * final), np.nan) for frac in (0.63, 0.9)]
            rel = [float(np.interp(1.5 + d, tt, g)) for d in TR]
            print(f"  {t:7s} GR {final:6.2f}  attack63 {att[0]:6.2f} ms  90 {att[1]:6.2f} ms | release " + " ".join(f"{int(d*1000)}:{v:6.2f}" for d, v in zip(TR, rel)))


def test_harmonics(targets):
    """H2 / H3 (dBc) of a 100 Hz and a 1 kHz sine at levels around threshold, ratio 4, attack 4 release 4."""
    for f in (100.0, 1000.0):
        print(f"\n{f:.0f} Hz: level -> GR | H2 H3 (dBc)")
        for t in targets:
            row = []
            for off in (-20, -8, 0, 10):
                L = LOUD[t] + off
                x, _ = tone(f, [L], 1.5)
                y = render(t, x, **fet(t, INPUT[t], "4", 4, 4))
                s = y[int(0.9 * FS):int(1.4 * FS)]; si = x[int(0.9 * FS):int(1.4 * FS)]
                a1 = amp_at(s, f); gr = 20 * np.log10(a1 / amp_at(si, f))
                h2 = 20 * np.log10(amp_at(s, 2 * f) / a1 + 1e-12); h3 = 20 * np.log10(amp_at(s, 3 * f) / a1 + 1e-12)
                row.append(f"{off:+3d}dB: {gr:6.1f} | {h2:6.1f} {h3:6.1f}")
            print(f"  {t:7s} " + "   ".join(row))


def test_response(targets):
    """Small-signal frequency response (no GR), gain re 1 kHz."""
    F = (20, 30, 50, 100, 200, 1000, 5000, 10000, 15000, 18000, 20000)
    print("  Hz      " + " ".join(f"{f:>6d}" for f in F))
    for t in targets:
        g = []
        for f in F:
            x, _ = tone(f, [-60], 1.0)
            y = render(t, x, **fet(t, INPUT[t], "4", 4, 4))
            g.append(20 * np.log10(amp_at(y[int(0.5 * FS):int(0.9 * FS)], f) / amp_at(x[int(0.5 * FS):int(0.9 * FS)], f)))
        g = np.array(g) - g[F.index(1000)]
        print(f"  {t:7s} " + " ".join(f"{v:6.2f}" for v in g))



def export_fet(path="fet_targets.bin"):
    """CLA-76 data for fet_fit: per revision, 5 static curves (Input -20) then 3 timing tracks (dials 1, 4, 7)."""
    import struct
    with open(path, "wb") as fh:
        for rev, t in ((0, "CLA76U"), (1, "CLA76B")):
            for ri, ratio in enumerate(("4", "8", "12", "20", "All")):
                lv, g = static_curve(t, -20, ratio)
                fh.write(struct.pack("iiif", rev, 0, ri, 0.0)); fh.write(struct.pack("i", len(g))); fh.write(np.asarray(g, np.float32).tobytes())
            for dial in (1, 4, 7):
                x, _ = tone(1000, [-50] + [LOUD[t]] * 2 + [-50] * 4, 0.5)
                y = render(t, x, **fet(t, INPUT[t], "4", dial, dial))
                tt, g = gain_track(y, x, 1000)
                g = g - np.median(g[(tt > 0.3) & (tt < 0.45)])
                fh.write(struct.pack("iiif", rev, 1, dial, float(LOUD[t]))); fh.write(struct.pack("i", len(g))); fh.write(np.asarray(g, np.float32).tobytes())
    print("wrote", path)


def test_export(targets):
    export_fet()


# ------------------------------------------------------------------ opto (LA-2A)

def opto(target, peak, gain=None, limit=False, hf=50.0):
    """peak / gain on the 2A's 0..100 scale; CLA-3A's 0..10 dials get a tenth of it."""
    if target == "CLA3A":
        return {"Gain": 5.5 if gain is None else gain / 10.0, "Peak Reduction": peak / 10.0, "Comp/Limiter": "Limit" if limit else "Comp", "Hi Freq": hf}
    if target == "CLA2A":
        return {"Gain": 40.0 if gain is None else gain, "Peak Reduction": peak, "Comp/Limiter": "Limit" if limit else "Comp", "Hi Freq": hf}
    if target == "VXOPTO3":
        return dict(o3Gain=5.5 if gain is None else gain / 10.0, o3Peak=peak / 10.0, optoLimit=1.0 if limit else 0.0, optoEmph=hf)
    if target == "IK2A":
        return {"Gain": 37.4 if gain is None else gain, "Peak Reduction": peak, "Limit / Compress": "Limit" if limit else "Compress"}
    return dict(optoGain=32.0 if gain is None else gain, optoPeak=peak, optoLimit=1.0 if limit else 0.0, optoEmph=hf)


def test_ostatic(targets):
    for peak, limit in ((30, False), (50, False), (70, False), (50, True)):
        print(f"\nPeak Reduction {peak} {'Limit' if limit else 'Comp'}: gain change (dB) vs level (dBFS RMS, 1 kHz)")
        rows = {}
        for t in targets:
            x, lv = tone(1000, np.arange(-60, 1, 3.0), 1.2)
            y = render(t, x, **opto(t, peak, limit=limit))
            n = int(1.2 * FS); w = int(0.3 * FS)
            g = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(lv[::n])])
            rows[t] = g - g[0]
        print("  level " + " ".join(f"{t:>8s}" for t in targets))
        for i, L in enumerate(np.arange(-60, 1, 3.0)):
            if i % 2 == 0 or L > -30:
                print(f"  {L:5.0f} " + " ".join(f"{rows[t][i]:8.2f}" for t in targets))


OPTO_LOUD = -12  # dBFS RMS burst


def test_otiming(targets, peak=50):
    """-50 -> -12 dBFS for D, then -50 for 8 s, 1 kHz: GR at end of burst, attack, release at times."""
    TR = (0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 4.0, 7.0)
    for D in (0.1, 1.0, 5.0):
        print(f"\nburst {D:.1f} s, Peak Reduction {peak}")
        for t in targets:
            segs = [-50] * 2 + [OPTO_LOUD] * int(D * 10) + [-50] * 80
            x, _ = tone(1000, segs, 0.1)
            y = render(t, x, **opto(t, peak))
            tt, g = gain_track(y, x, 1000, hop_ms=1.0)
            g = g - np.median(g[(tt > 0.1) & (tt < 0.19)])
            end = 0.2 + D
            gr = float(np.interp(end - 0.005, tt, g))
            att = [next(((tt[i] - 0.2) * 1000 for i in range(len(tt)) if tt[i] >= 0.2 and g[i] <= frac * np.median(g[(tt > end - 0.05) & (tt < end - 0.005)])), np.nan) for frac in (0.63, 0.9)]
            rel = [float(np.interp(end + d, tt, g)) for d in TR]
            print(f"  {t:7s} GR {gr:6.2f} attack63 {att[0]:5.1f} ms 90 {att[1]:6.1f} ms | " + " ".join(f"{d:g}s:{v:6.2f}" for d, v in zip(TR, rel)))


def test_ohf(targets, peak=50):
    """Sidechain emphasis: GR at -12 dBFS vs frequency for Hi Freq / emphasis 0, 50, 100 (CLA + VX only)."""
    F = (100, 1000, 3000, 6000, 10000)
    for hf in (0.0, 50.0, 100.0):
        print(f"\nHi Freq {hf:.0f}: GR (dB) at -12 dBFS")
        for t in targets:
            if t == "IK2A": continue
            row = []
            for f in F:
                x, _ = tone(f, [-50, -12], 1.5)
                y = render(t, x, **opto(t, peak, hf=hf))
                a0 = amp_at(y[int(1.0 * FS):int(1.4 * FS)], f) / amp_at(x[int(1.0 * FS):int(1.4 * FS)], f)
                a1 = amp_at(y[int(2.5 * FS):int(2.95 * FS)], f) / amp_at(x[int(2.5 * FS):int(2.95 * FS)], f)
                row.append(f"{f}:{20 * np.log10(a1 / a0):6.2f}")
            print(f"  {t:7s} " + " ".join(row))


def test_oharm(targets, peak=50):
    for f in (100.0, 1000.0):
        print(f"\n{f:.0f} Hz: level -> gain | H2 H3 (dBc)")
        for t in targets:
            row = []
            for L in (-40, -24, -12, -3):
                x, _ = tone(f, [L], 2.5)
                y = render(t, x, **opto(t, peak))
                s = y[int(2.0 * FS):int(2.45 * FS)]; si = x[int(2.0 * FS):int(2.45 * FS)]
                a1 = amp_at(s, f)
                row.append(f"{L:+3d}: {20*np.log10(a1/amp_at(si, f)):+5.1f} | {20*np.log10(amp_at(s, 2*f)/a1+1e-12):6.1f} {20*np.log10(amp_at(s, 3*f)/a1+1e-12):6.1f}")
            print(f"  {t:7s} " + "   ".join(row))


def test_oresponse(targets):
    F = (20, 30, 50, 100, 200, 1000, 5000, 10000, 15000, 18000, 20000)
    print("  Hz      " + " ".join(f"{f:>6d}" for f in F))
    for t in targets:
        g = []
        for f in F:
            x, _ = tone(f, [-60], 1.0)
            y = render(t, x, **opto(t, 0.0))
            g.append(20 * np.log10(amp_at(y[int(0.5 * FS):int(0.9 * FS)], f) / amp_at(x[int(0.5 * FS):int(0.9 * FS)], f)))
        g = np.array(g) - g[F.index(1000)]
        print(f"  {t:7s} " + " ".join(f"{v:6.2f}" for v in g))


OPTO_STATIC = [(30, False), (50, False), (70, False), (90, False), (50, True), (70, True)]
OPTO_LEVELS = np.arange(-45, 1, 3.0)
OPTO_HF = (0, 25, 50, 75, 100)
OPTO_F = (100, 200, 400, 700, 1000, 1500, 2000, 3000, 4000, 6000, 8000, 10000, 14000)


def opto_static(t, peak, limit):
    x, lv = tone(1000, OPTO_LEVELS, 1.2)
    y = render(t, x, **opto(t, peak, limit=limit))
    n = int(1.2 * FS); w = int(0.3 * FS)
    g = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(OPTO_LEVELS)])
    return g - g[0]


def opto_hf(t, hf, f):
    x, _ = tone(f, [-50, -12], 1.5)
    y = render(t, x, **opto(t, 50, hf=hf))
    a0 = amp_at(y[int(1.0 * FS):int(1.4 * FS)], f) / amp_at(x[int(1.0 * FS):int(1.4 * FS)], f)
    a1 = amp_at(y[int(2.5 * FS):int(2.95 * FS)], f) / amp_at(x[int(2.5 * FS):int(2.95 * FS)], f)
    return 20 * np.log10(a1 / a0)


def opto_timing(t, D):
    x, _ = tone(1000, [-50] * 2 + [OPTO_LOUD] * int(D * 10) + [-50] * 80, 0.1)
    y = render(t, x, **opto(t, 50))
    tt, g = gain_track(y, x, 1000, hop_ms=1.0)
    return g - np.median(g[(tt > 0.1) & (tt < 0.19)])


HARM_F, HARM_L = (50.0, 100.0, 200.0), (-40, -24, -18)
RESP_F = (20, 30, 50, 100, 200, 1000, 5000, 10000, 15000, 18000, 20000)


def opto_harm(t):
    """H2, H3 (dBc) at Gain 55 % of the dial, no reduction, per HARM_F x HARM_L."""
    out = []
    for f in HARM_F:
        for L in HARM_L:
            x, _ = tone(f, [L], 1.5)
            y = render(t, x, **opto(t, 0.0, gain=55.0))
            s = y[int(1.0 * FS):int(1.4 * FS)]; a1 = amp_at(s, f)
            out += [20 * np.log10(amp_at(s, 2 * f) / a1 + 1e-12), 20 * np.log10(amp_at(s, 3 * f) / a1 + 1e-12)]
    return out


def opto_resp(t):
    g = []
    for f in RESP_F:
        x, _ = tone(f, [-60], 1.0)
        y = render(t, x, **opto(t, 0.0))
        g.append(20 * np.log10(amp_at(y[int(0.5 * FS):int(0.9 * FS)], f) / amp_at(x[int(0.5 * FS):int(0.9 * FS)], f)))
    return list(np.array(g) - g[RESP_F.index(1000)])


# Heavy reduction: (Peak Reduction, Hz, dBFS RMS) -> gain and H3 (the cell's ripple on bass grows with the reduction).
OPTO_RIPPLE = [(70, 100.0, -12), (70, 100.0, 0), (90, 100.0, -6), (70, 1000.0, -12), (70, 1000.0, 0), (90, 1000.0, -6)]


def opto_ripple(t):
    """[gain dB per case..., H3 dBc per case...] for OPTO_RIPPLE (2.5 s tones, measured 2.0-2.45 s)."""
    gains, h3 = [], []
    for peak, f, L in OPTO_RIPPLE:
        x, _ = tone(f, [L], 2.5)
        y = render(t, x, **opto(t, peak))
        s = y[int(2.0 * FS):int(2.45 * FS)]; si = x[int(2.0 * FS):int(2.45 * FS)]
        a1 = amp_at(s, f)
        gains.append(20 * np.log10(a1 / amp_at(si, f))); h3.append(20 * np.log10(amp_at(s, 3 * f) / a1 + 1e-12))
    return gains + h3


def test_oripple(targets):
    print("  case (PR, Hz, dBFS): gain dB | H3 dBc")
    rows = {t: opto_ripple(t) for t in targets}
    n = len(OPTO_RIPPLE)
    for i, c in enumerate(OPTO_RIPPLE):
        print(f"  {str(c):18s} " + "   ".join(f"{t}: {rows[t][i]:6.2f} | {rows[t][n + i]:6.1f}" for t in targets))


def test_oexport(targets):
    """CLA data for opto_fit (target CLA2A or CLA3A): kind 0 static (6 curves), kind 1 Hi Freq table (5 x 13),
    kind 2 timing (3 bursts), kind 3 harmonics (HARM_F x HARM_L x H2/H3), kind 4 small-signal response,
    kind 5 heavy-reduction gain + H3 (OPTO_RIPPLE)."""
    import struct
    t = targets[0] if targets else "CLA2A"
    path = "opto3_targets.bin" if t == "CLA3A" else "opto_targets.bin"
    with open(path, "wb") as fh:
        def put(kind, idx, vals):
            fh.write(struct.pack("iii", kind, idx, len(vals))); fh.write(np.asarray(vals, np.float32).tobytes())
        for i, (peak, limit) in enumerate(OPTO_STATIC):
            put(0, i, opto_static(t, peak, limit))
        for i, hf in enumerate(OPTO_HF):
            put(1, i, [opto_hf(t, hf, f) for f in OPTO_F])
        for i, D in enumerate((0.1, 1.0, 5.0)):
            put(2, i, opto_timing(t, D))
        put(3, 0, opto_harm(t))
        put(4, 0, opto_resp(t))
        put(5, 0, opto_ripple(t))
    print("wrote", path)



# ------------------------------------------------------------------ SSL bus (Waves SSLComp) -> bus_fit

SSL_ATK = ["0.1ms", "0.3ms", "1ms", "3ms", "10ms", "30ms"]
SSL_REL = ["0.1s", "0.3s", "0.6s", "1.2s", "Auto"]
SSL_RATIO = ["2:1", "4:1", "10:1"]
SSL_THR = {0: -24.33, -10: -39.38, 10: -10.54}   # Thresh -> VX busThresh (sine peak of 4:1's 1 dB point)


def test_vexport(targets, path="bus_targets.bin"):
    """SSLComp cases for bus_fit (settings: busThresh, ratio / attack / release index).
    kind 0 static staircase (f = seconds per step), 1 gain track at 1 kHz, 2 H2/H3, 3 steady gain,
    4 real vocal: gain of f-second windows (weight = input above -45 dBFS)."""
    import struct
    cases = []

    def run(x, thresh, ri, ai, li):
        return render("SSLC", x, Thresh=thresh, Ratio=SSL_RATIO[ri], Attack=SSL_ATK[ai], Release=SSL_REL[li], Makeup=0)

    lv = np.arange(-70, 6.1, 1.5)
    for thresh, ri in ((0, 0), (0, 1), (0, 2), (-10, 1), (10, 1), (-10, 2)):
        x, _ = tone(1000, lv, 0.6); y = run(x, thresh, ri, 0, 0)
        n = int(0.6 * FS); w = int(0.2 * FS)
        g = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(lv)])
        cases.append((0, ri, 0, 0, SSL_THR[thresh], 0.6, x, g - g[0], np.ones(len(g))))

    def track(D, ri, ai, li):
        segs = [-50] * 3 + [-12] * max(1, int(round(D * 10))) + [-50] * 25
        x, _ = tone(1000, segs, 0.1); y = run(x, 0, ri, ai, li)
        tt, g = gain_track(y, x, 1000, hop_ms=0.5)
        g = g - np.median(g[(tt > 0.15) & (tt < 0.29)])
        wgt = ((tt > 0.25) & (np.abs(tt - 0.3) > 0.004) & (np.abs(tt - 0.3 - D) > 0.004)).astype(float)
        cases.append((1, ri, ai, li, SSL_THR[0], 1000.0, x, g, wgt))

    for ai in range(6): track(0.5, 1, ai, 0)
    for li in range(4): track(0.5, 1, 2, li)
    for D in (0.1, 0.5, 2.0): track(D, 1, 2, 4)
    for ri in (0, 2): track(0.5, ri, 5, 0)

    for f in (100.0, 1000.0):
        for L in (-18, -6):
            x, _ = tone(f, [L], 1.5); y = run(x, 0, 1, 2, 1)
            s = y[int(1.0 * FS):int(1.4 * FS)]; a1 = amp_at(s, f)
            cases.append((2, 1, 2, 1, SSL_THR[0], f, x, [20 * np.log10(amp_at(s, 2 * f) / a1 + 1e-12), 20 * np.log10(amp_at(s, 3 * f) / a1 + 1e-12)], [0.3, 0.3]))

    tt = np.arange(int(1.5 * FS)) / FS
    for x in (0.5 * np.sin(2 * np.pi * 1000 * tt), 0.5 * np.sign(np.sin(2 * np.pi * 1000 * tt))):
        y = run(x, 0, 1, 0, 0); a, b = int(0.6 * len(x)), int(0.95 * len(x))
        cases.append((3, 1, 0, 0, SSL_THR[0], 1000.0, x, [20 * np.log10(amp_at(y[a:b], 1000) / amp_at(x[a:b], 1000))], [3.0]))

    # Held reduction vs ratio and attack (SSL: a slow attack holds more at high ratios): kind 3, 3 s at -12 dBFS.
    t3 = np.arange(int(3.0 * FS)) / FS
    x3 = np.sqrt(2) * 10 ** (-12 / 20) * np.sin(2 * np.pi * 1000 * t3)
    for thresh, ri, ai, li in [(0, r, a, 0) for r in (0, 1, 2) for a in (2, 4, 5)] + [(-5, 2, 5, 4), (-5, 2, 2, 4)]:
        y = run(x3, thresh, ri, ai, li); a, b = int(0.6 * len(x3)), int(0.95 * len(x3))
        cases.append((3, ri, ai, li, SSL_THR.get(thresh, -32.14), 1000.0, x3, [20 * np.log10(amp_at(y[a:b], 1000) / amp_at(x3[a:b], 1000))], [1.0]))

    # Real vocal (VOCAL env or VOX_1, 20 s): kind 4 = gain of 10 ms windows where the input is above -45 dBFS.
    from scipy.io import wavfile
    vp = os.environ.get("VOCAL", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"))
    sr, vv = wavfile.read(vp); vv = vv.astype(np.float64); vv = vv[:, 0] if vv.ndim > 1 else vv
    if np.abs(vv).max() > 2: vv /= 2147483648.0 if np.abs(vv).max() > 40000 else 32768.0
    vx = vv[int(30 * sr):int(50 * sr)]
    win = int(0.01 * FS); nw = len(vx) // win
    vin = np.array([rms_db(vx[i * win:(i + 1) * win]) for i in range(nw)])
    for thresh, vxthr, ri, ai, li in ((0, -24.33, 1, 2, 4), (-5, -32.14, 0, 4, 4), (0, -24.33, 1, 5, 1), (-10, -39.38, 1, 5, 4),
                                      (0, -24.33, 2, 3, 4), (-5, -32.14, 2, 4, 2)):
        y = render("SSLC", vx, Thresh=thresh, Ratio=SSL_RATIO[ri], Attack=SSL_ATK[ai], Release=SSL_REL[li], Makeup=0)
        g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
        cases.append((4, ri, ai, li, vxthr, 0.01, vx, g, (vin > -45).astype(float)))

    write_cases(path, [(kind, f, (thr, ri, ai, li), x, tg, wt) for kind, ri, ai, li, thr, f, x, tg, wt in cases])


def unseen_vocal(seconds=(60, 100), length=15.0):
    """Vocal segments the fits never saw (they train on 30-50 s): [(x, input dB per 10 ms window), ...]."""
    from scipy.io import wavfile
    vp = os.environ.get("VOCAL", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"))
    sr, vv = wavfile.read(vp); vv = vv.astype(np.float64); vv = vv[:, 0] if vv.ndim > 1 else vv
    if np.abs(vv).max() > 2: vv /= 2147483648.0 if np.abs(vv).max() > 40000 else 32768.0
    out = []
    for t0 in seconds:
        x = vv[int(t0 * sr):int((t0 + length) * sr)]
        win = int(0.01 * FS); nw = len(x) // win
        out.append((x, np.array([rms_db(x[i * win:(i + 1) * win]) for i in range(nw)])))
    return out


def test_vunseen(targets, path="bus_unseen.bin"):
    """Bus Comp vs SSLComp on unseen vocal (kind 4 cases, same settings format as vexport) incl. 10:1."""
    cases = []
    win = int(0.01 * FS)
    for x, vin in unseen_vocal():
        nw = len(vin)
        for thresh, ri, ai, li in ((0, 2, 2, 4), (0, 2, 4, 1), (-5, 2, 5, 4), (0, 1, 2, 4), (-5, 0, 4, 4), (-10, 1, 5, 4)):
            y = render("SSLC", x, Thresh=thresh, Ratio=SSL_RATIO[ri], Attack=SSL_ATK[ai], Release=SSL_REL[li], Makeup=0)
            g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
            cases.append((4, 0.01, (SSL_THR.get(thresh, -32.14), ri, ai, li), x, g, (vin > -45).astype(float)))
    write_cases(path, cases)


def test_cunseen(targets, path="comp_unseen.bin"):
    """Comp vs Pro-C 2 Clean on unseen vocal (kind 4 cases, cexport's settings format)."""
    cases = []
    win = int(0.01 * FS)
    for x, vin in unseen_vocal():
        nw = len(vin)
        for st in ((-24, 3, 0.5, 5, 50, 0), (-24, 4, 0.3, 1, 100, 0), (-30, 2.5, 0.5, 10, 80, 0), (-28, 6, 0.2, 2, 150, 1), (-22, 4, 0.5, 20, 300, 0)):
            y = render("PROC2", x, **proc2(*st))
            g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
            cases.append((4, 0.01, st, x, g, (vin > -45).astype(float)))
    write_cases(path, cases)


def test_dsunseen(targets, path="ds_unseen.bin"):
    """De-Esser vs Pro-DS (Lookahead 10 ms) on unseen vocal: kind 4 cases, dsexport's settings format."""
    cases = []
    win = int(0.005 * FS)
    for x, _ in unseen_vocal():
        nw = len(x) // win
        vin = np.array([rms_db(x[i * win:(i + 1) * win]) for i in range(nw)])
        for st in ((-36, 6, 0, 0), (-42, 10, 0, 0), (-30, 12, 0, 0), (-36, 6, 1, 0), (-42, 10, 0, 1)):
            y = render("PRODS", x, **prods(*st))
            g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
            cases.append((4, 0.005, list(st) + [7500, 14000], x, g, ((vin > vin.max() - 50) & (g < -0.3)).astype(float)))
    write_cases(path, cases)


def write_cases(path, cases):
    """fit_common.h format: kind, nx, nt, f, 8 settings floats, then x / target / weight as float32."""
    import struct
    with open(path, "wb") as fh:
        for kind, f, s, x, tg, wt in cases:
            s = list(s) + [0.0] * (8 - len(s))
            fh.write(struct.pack("iiif8f", kind, len(x), len(tg), f, *s))
            for arr in (x, tg, wt): fh.write(np.asarray(arr, np.float32).tobytes())
    print("wrote", path, len(cases), "cases")


# ------------------------------------------------------------------ Comp (FabFilter Pro-C 2 Clean) -> comp_fit

def proc2(thr, ratio, knee01, atk, rel, auto):
    return {"Threshold": f"{thr} dB", "Ratio": f"{ratio}", "Knee": f"{18.0 * knee01} dB", "Attack": f"{max(atk, 0.005)} ms",
            "Release": f"{rel} ms", "Auto Release": int(auto)}


def test_cexport(targets, path="comp_targets.bin"):
    """Pro-C 2 Clean cases for comp_fit (settings: Threshold, Ratio, Knee 0..1 (x 18 dB), Attack ms, Release ms, Auto)."""
    cases = []
    lv = np.arange(-50, 0.1, 1.5)
    for st in ((-20, 2, 0, 0, 50, 0), (-20, 4, 0, 0, 50, 0), (-20, 10, 0, 0, 50, 0), (-20, 4, 0.5, 0, 50, 0), (-20, 4, 1.0, 0, 50, 0)):
        x, _ = tone(1000, lv, 0.6); y = render("PROC2", x, **proc2(*st))
        n = int(0.6 * FS); w = int(0.2 * FS)
        g = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(lv)])
        cases.append((0, 0.6, st, x, g - g[0], np.ones(len(g))))
    tt = np.arange(int(1.5 * FS)) / FS
    for st in ((-20, 4, 0, 0, 50, 0), (-20, 4, 0, 10, 200, 0)):
        for x in (0.25 * np.sin(2 * np.pi * 1000 * tt), 0.25 * np.sign(np.sin(2 * np.pi * 1000 * tt))):
            y = render("PROC2", x, **proc2(*st)); a, b = int(0.6 * len(x)), int(0.95 * len(x))
            cases.append((3, 1000.0, st, x, [20 * np.log10(amp_at(y[a:b], 1000) / amp_at(x[a:b], 1000))], [3.0]))

    def track(D, st):
        x, _ = tone(1000, [-50] * 3 + [-8] * max(1, int(round(D * 10))) + [-50] * 20, 0.1)
        y = render("PROC2", x, **proc2(*st)); t2, g = gain_track(y, x, 1000, hop_ms=0.5)
        g = g - np.median(g[(t2 > 0.15) & (t2 < 0.29)])
        wgt = ((t2 > 0.25) & (np.abs(t2 - 0.3) > 0.004) & (np.abs(t2 - 0.3 - D) > 0.004)).astype(float)
        cases.append((1, 1000.0, st, x, g, wgt))
    for a in (0.1, 1, 10, 50): track(0.5, (-20, 4, 0, a, 100, 0))
    for r in (50, 200, 1000): track(0.5, (-20, 4, 0, 1, r, 0))
    for D in (0.1, 0.5, 2.0): track(D, (-20, 4, 0, 1, 200, 1))
    # The release tail grows with how long the reduction was held (Pro-C's slow stage charges in ~0.3 s).
    for D in (0.03, 3.0): track(D, (-20, 4, 0, 1, 50, 0))
    for D in (0.03, 3.0): track(D, (-20, 4, 0, 1, 200, 0))
    for f in (100.0, 1000.0):
        x, _ = tone(f, [-8], 1.5); st = (-20, 4, 0, 1, 100, 0); y = render("PROC2", x, **proc2(*st))
        s_ = y[int(1.0 * FS):int(1.4 * FS)]; a1 = amp_at(s_, f)
        cases.append((2, f, st, x, [20 * np.log10(amp_at(s_, 2 * f) / a1 + 1e-12), 20 * np.log10(amp_at(s_, 3 * f) / a1 + 1e-12)], [0.0, 0.3]))

    from scipy.io import wavfile
    vp = os.environ.get("VOCAL", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"))
    sr, vv = wavfile.read(vp); vv = vv.astype(np.float64); vv = vv[:, 0] if vv.ndim > 1 else vv
    if np.abs(vv).max() > 2: vv /= 2147483648.0 if np.abs(vv).max() > 40000 else 32768.0
    vx = vv[int(30 * sr):int(50 * sr)]
    win = int(0.01 * FS); nw = len(vx) // win
    vin = np.array([rms_db(vx[i * win:(i + 1) * win]) for i in range(nw)])
    for st in ((-26, 3, 0.5, 5, 100, 1), (-30, 4, 0.3, 20, 250, 0), (-22, 8, 0, 0.5, 60, 0)):
        y = render("PROC2", vx, **proc2(*st))
        g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
        cases.append((4, 0.01, st, vx, g, (vin > -45).astype(float)))
    write_cases(path, cases)


# ------------------------------------------------------------------ De-Esser (FabFilter Pro-DS) -> ds_fit

DS_PROBE_F = (500.0, 2000.0, 4000.0, 6000.0, 7500.0, 10000.0, 14000.0, 17000.0)   # fit_common.h kind 6


def prods(thr, rng, mode=0, split=0, hp=7500, lp=14000):
    return {"Mode": int(mode), "Band Processing": int(split), "Threshold": thr, "Range": rng, "High-Pass Frequency": hp, "Low-Pass Frequency": lp}


def ds_noise():
    from scipy.signal import butter, sosfilt
    rg = np.random.default_rng(1)
    n = sosfilt(butter(4, [6000, 11000], "bandpass", fs=FS, output="sos"), rg.standard_normal(int(10 * FS)))
    return n / np.sqrt(np.mean(n ** 2))


def ds_vowel(seconds, db):
    t = np.arange(int(seconds * FS)) / FS
    saw = sum(np.sin(2 * np.pi * 151 * k * t) / k for k in range(1, 30))
    return saw * 10 ** (db / 20) * np.sqrt(2) / np.sqrt(np.mean(saw ** 2))


def test_dsexport(targets, path="ds_targets.bin"):
    """Pro-DS cases for ds_fit (settings: Threshold, Range, Mode 0 vocal / 1 allround, Split, HP, LP; Lookahead 10 ms)."""
    cases = []; noise = ds_noise(); stl = np.arange(-64, -3, 4.0); seg = int(0.5 * FS)
    t15 = np.arange(int(1.5 * FS)) / FS
    tone = lambda f, db, n=len(t15): np.sqrt(2) * 10 ** (db / 20) * np.sin(2 * np.pi * f * np.arange(n) / FS)

    for st in ((-36, 6, 0, 0), (-36, 24, 0, 0), (-50, 12, 0, 0), (-20, 12, 0, 0), (-36, 12, 1, 0), (-36, 12, 0, 1)):
        x = np.concatenate([noise[i * seg:(i + 1) * seg] * 10 ** (L / 20) for i, L in enumerate(stl)])
        y = render("PRODS", x, **prods(*st)); w = int(0.2 * FS)
        g = np.array([rms_db(y[(i + 1) * seg - w:(i + 1) * seg]) - rms_db(x[(i + 1) * seg - w:(i + 1) * seg]) for i in range(len(stl))])
        cases.append((0, 0.5, list(st) + [7500, 14000], x, g, np.ones(len(g))))
    for hp, lp, fs_ in ((7500, 14000, (5000, 6000, 7000, 8000, 10000, 13000, 15000, 17000)), (4000, 20000, (3000, 3500, 4000, 5000))):
        for f in fs_:
            x = tone(f, -20); y = render("PRODS", x, **prods(-60, 24, 0, 0, hp, lp)); a, b = int(0.7 * FS), int(1.4 * FS)
            cases.append((3, float(f), [-60, 24, 0, 0, hp, lp], x, [20 * np.log10(amp_at(y[a:b], f) / amp_at(x[a:b], f))], [1.0]))
    for mode in (0, 1):
        for vdb in ((-200, -40, -32, -24, -18, -12) if mode == 0 else (-200, -12)):
            x = tone(9100, -24) + (ds_vowel(1.5, vdb) if vdb > -100 else 0); y = render("PRODS", x, **prods(-36, 12, mode)); a, b = int(0.7 * FS), int(1.4 * FS)
            cases.append((3, 9100.0, [-36, 12, mode, 0, 7500, 14000], x, [20 * np.log10(amp_at(y[a:b], 9100) / amp_at(x[a:b], 9100))], [1.0]))
    for hp in (7500, 4000):
        x = tone(9100, -12) + sum(tone(f, -40) for f in DS_PROBE_F); y = render("PRODS", x, **prods(-36, 12, 1, 1, hp, 20000)); a, b = int(0.7 * FS), int(1.4 * FS)
        cases.append((6, 0.0, [-36, 12, 1, 1, hp, 20000], x, [20 * np.log10(amp_at(y[a:b], f) / amp_at(x[a:b], f)) for f in DS_PROBE_F], [1.0] * 8))
    for st, D in (((-36, 12, 0, 0), 0.3), ((-36, 12, 1, 0), 0.3), ((-36, 24, 0, 0), 0.05), ((-50, 12, 0, 0), 1.0)):
        x, _ = tone_seg = tone(9100, -16, int((0.3 + D + 1.2) * FS)), None
        env = np.full(len(x), 10 ** (-44 / 20)); env[int(0.3 * FS):int((0.3 + D) * FS)] = 1.0; x = x * env
        y = render("PRODS", x, **prods(*st)); t2, g = gain_track(y, x, 9100, hop_ms=0.5)
        g = g - np.median(g[(t2 > 0.15) & (t2 < 0.29)])
        # 9.1 kHz: the tracker's window is ~0.2 ms, so only +-0.5 ms around the steps is skipped (the onset under
        # Lookahead matters: Pro-DS has ~90 % of its cut in place as the "s" starts).
        wgt = ((t2 > 0.25) & (np.abs(t2 - 0.3) > 0.0005) & (np.abs(t2 - 0.3 - D) > 0.0005)).astype(float)
        wgt[(t2 > 0.2995) & (t2 < 0.31)] *= 4.0
        cases.append((1, 9100.0, list(st) + [7500, 14000], x, g, wgt))

    from scipy.io import wavfile
    vp = os.environ.get("VOCAL", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"))
    sr, vv = wavfile.read(vp); vv = vv.astype(np.float64); vv = vv[:, 0] if vv.ndim > 1 else vv
    if np.abs(vv).max() > 2: vv /= 2147483648.0 if np.abs(vv).max() > 40000 else 32768.0
    vx = vv[int(30 * sr):int(50 * sr)]; win = int(0.005 * FS); nw = len(vx) // win
    vin = np.array([rms_db(vx[i * win:(i + 1) * win]) for i in range(nw)])
    # The "s" windows (Pro-DS cutting > 0.3 dB) weigh 10x: otherwise thousands of windows where nothing is cut hide them.
    for st in ((-36, 6, 0, 0), (-42, 10, 0, 1), (-30, 12, 1, 0)):
        y = render("PRODS", vx, **prods(*st))
        g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
        cases.append((4, 0.005, list(st) + [7500, 14000], vx, g, (vin > vin.max() - 50) * (1.0 + 9.0 * (g < -0.3))))
    write_cases(path, cases)
    for k, f, s_, x, tg, wt in cases:
        if k in (3, 6): print(k, f, s_, np.round(tg, 2))
        if k == 0: print(k, s_, np.round(tg[::2], 2))
        if k == 1:
            t2 = np.arange(len(tg)) * 0.0005; e = [0.3, 0.302, 0.31, 0.32, 0.35, 0.5]
            print(k, s_, "on", np.round(np.interp(e, t2, tg), 2), "rel", np.round(np.interp([0.3 + d for d in (0.31, 0.32, 0.35, 0.4, 0.5, 0.8, 1.2)], t2, tg) if s_[0] else 0, 2))


# ------------------------------------------------------------------ Ren Vox (Waves RVox) -> rvox_fit

def rvox(gate=-80.0, comp=-18.0, gain=0.0):
    return {"Gate": "-Inf" if gate <= -79.5 else f"{gate:.1f}", "Compression": f"{comp:.1f}", "Gain": f"{gain:.1f}"}


def rv_vocal(path, t0, sec, db=-18.0):
    """A vocal take at FS, t0..t0+sec s, normalised to db dBFS RMS over its active part."""
    from scipy.signal import resample_poly
    sr, v = wavfile.read(os.path.expanduser(path)); v = v.astype(np.float64); v = v[:, 0] if v.ndim > 1 else v
    if np.abs(v).max() > 2: v /= 2147483648.0 if np.abs(v).max() > 40000 else 32768.0
    if sr != FS: v = resample_poly(v, FS, sr)
    v = v[int(t0 * FS):int((t0 + sec) * FS)]; act = np.abs(v) > 1e-3 * np.abs(v).max()
    return v * 10 ** (db / 20) / np.sqrt(np.mean(v[act] ** 2))


RV_TRAIN = [("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav", 30, 20)]
RV_UNSEEN = [("~/Desktop/NATAL/Gloria/Vox_1.wav", 30, 15), ("~/Desktop/NATAL/Dia lahir untuk kami/(Vocals)_1.wav", 30, 15),
             ("~/Desktop/NATAL/Natal di hatiku/Vocals).wav", 60, 15)]


def rv_case(x, st, dec=4, floor=1e-4):
    """kind 7: RVox's own gain (y / x, exact: RVox is a pure gain after its 64-sample latency) every dec samples."""
    y = render("RVOX", x, **rvox(*st)); x = np.asarray(x, np.float64)
    ok = (np.abs(x) > floor) & (np.abs(y) > 0); ok[-64:] = False  # RVox's last 64 samples are latency padding
    g = np.zeros(len(x)); g[ok] = 20 * np.log10(np.abs(y[ok] / x[ok]))
    return (7, float(dec), st, x, g[::dec], ok[::dec].astype(float))


def rv_burst(L0, L1, D, tail=2.5, ramp=64):
    """DC at L0, a burst at L1 for D s with raised-cosine edges of ramp samples (no true-peak ringing), back to L0."""
    a0, a1, n0, n1 = 10 ** (L0 / 20), 10 ** (L1 / 20), int(PRE * FS), int(D * FS)
    env = np.concatenate([np.full(n0, a0), np.full(n1, a1), np.full(int(tail * FS), a0)])
    r = 0.5 * (1 - np.cos(np.pi * np.arange(ramp) / ramp))
    env[n0:n0 + ramp] = a0 + (a1 - a0) * r; env[n0 + n1:n0 + n1 + ramp] = a1 + (a0 - a1) * r
    return env


def test_rvexport(targets, path="rvox_targets.bin", unseen="rvox_unseen.bin"):
    """RVox per-sample gain cases for rvox_fit (settings: Gate, Comp, Gain): ARC bursts on DC (lengths, levels, Comp)
    and a vocal at six Comp settings; the unseen takes go to their own file (rvox_fit check)."""
    from concurrent.futures import ThreadPoolExecutor
    jobs = [((-60, -12, D), -18.0) for D in (0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.4, 0.7, 1.0, 2.0)] + \
           [((-60, L, D), -18.0) for L in (-24, 0) for D in (0.2, 1.0)] + \
           [((-60, -12, D), c) for c in (-6.0, -30.0) for D in (0.05, 0.2, 1.0)] + [((-40, -12, D), -18.0) for D in (0.2, 1.0)]
    sig = [(rv_burst(*b), (-80.0, c, 0.0)) for b, c in jobs]
    for D in (0.0005, 0.002, 0.005, 0.05):  # hard-edged bursts: the peak reader's ringing at a step
        sig.append((rv_burst(-40, -12, D, tail=1.0, ramp=1), (-80.0, -18.0, 0.0)))
    n = np.arange(int(1.2 * FS))
    sig += [(10 ** (-12 / 20) * np.sign(np.sin(2 * np.pi * 1000 * n / FS + 0.01)), (-80.0, c, 0.0)) for c in (-6.0, -18.0, -30.0)]
    n = np.arange(int(1.5 * FS))  # pitch-pulse trains (harmonics 1/k to 8 kHz, cosine phase): the peaky voice case
    for f0 in (100, 150, 250):
        s = sum(np.cos(2 * np.pi * k * f0 * n / FS) / k for k in range(1, int(8000 / f0))); s /= np.abs(s).max()
        sig += [(10 ** (L / 20) * s, (-80.0, c, 0.0)) for L in (-24, -12) for c in (-12.0, -24.0)]
    for p, t0, sec in RV_TRAIN:
        v = rv_vocal(p, t0, sec)
        sig += [(v, (-80.0, c, 0.0)) for c in (-6.0, -12.0, -18.0, -24.0, -30.0, -36.0)]
    with ThreadPoolExecutor(8) as ex: cases = list(ex.map(lambda s: rv_case(*s), sig))
    write_cases(path, cases)
    sig = [(rv_vocal(p, t0, sec), (-80.0, c, 0.0)) for p, t0, sec in RV_UNSEEN for c in (-10.0, -18.0, -30.0)]
    with ThreadPoolExecutor(8) as ex: cases = list(ex.map(lambda s: rv_case(*s), sig))
    write_cases(unseen, cases)


def test_rvstatic(targets, header="../../Source/DSP/RenaissanceVoxTables.h"):
    """RVox's static map: slow DC sweeps (10 dB/s, -84..+12 dBFS; within 0.001 dB of 2 s holds, where stairs leave
    ringing in its memory) at Comp 0..-36 in 0.5 dB steps -> reduction below the Comp makeup, written as the header."""
    from concurrent.futures import ThreadPoolExecutor
    rate, L0, L1 = 10.0, -84.0, 12.0
    Lt = L0 + np.arange(int((L1 - L0) / rate * FS)) * rate / FS; x = 10 ** (Lt / 20)
    LV, comps = np.arange(-80, 10.01, 1.0), -np.arange(0, 36.01, 0.5)
    Lc = np.concatenate([Lt[32:], Lt[-1] + np.arange(1, 33) * rate / FS])  # the gain at n answers the level ~32 samples ahead
    def row(c):
        y = render("RVOX", x, **rvox(comp=c)); g = 20 * np.log10(np.abs(y[:-64] / x[:-64]))
        return np.interp(LV, Lc[:-64], g)
    with ThreadPoolExecutor(8) as ex: G = np.array(list(ex.map(row, comps)))
    GR = np.maximum(0.0, (-comps[:, None] + 20 * np.log10(0.99)) - G)
    rows = ",\n".join("    { " + ", ".join(f"{v:.4f}f" for v in r) + " }" for r in GR)
    open(header, "w").write(f"""#pragma once

// Rebirth's static compression map, measured on Waves Renaissance Vox (aufx,MXVS,ksWV) with slow DC sweeps
// (Tools/CompReference: comp_probe.py rvstatic; within 0.001 dB of 2 s holds): gain reduction in dB below the Comp
// makeup, for Comp 0, -0.5 .. -36 dB (rows) and a peak level of -80 .. +10 dBFS in 1 dB steps (columns). Every row
// reaches exactly its Comp at 0 dBFS, so 0 dBFS in always leaves at the 0.99 (-0.087 dB) output ceiling.
namespace RenVoxTables
{{
constexpr int numComp = {len(comps)}, numLevel = {len(LV)};
constexpr float compStepDb = 0.5f, levelMinDb = -80.0f, levelStepDb = 1.0f;

inline constexpr float reductionDb[numComp][numLevel] = {{
{rows}
}};
}} // namespace RenVoxTables
""")
    print("wrote", header)


# ------------------------------------------------------------------ Dynamix (Waves MV2) -> mv2_fit

def mv2(lo, hi, out=0.0):
    return {"Low Level": lo, "High Level": hi, "Output Gain": out}


def test_mvexport(targets, path="mv2_targets.bin"):
    """MV2 cases for mv2_fit (settings: Low Level 0..48, High Level -48..0; s[7] = 1 marks absolute static curves)."""
    cases = []; lv = np.arange(-80, 0.1, 4.0); seg = 0.8
    for lo in (0, 12, 24, 36, 48):
        for hi in (0, -12, -24, -36, -48):
            if lo == 0 and hi == 0: continue
            x, _ = tone(1000, lv, seg); y = render("MV2", x, **mv2(lo, hi)); n = int(seg * FS); w = int(0.25 * FS)
            g = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(lv)])
            cases.append((0, seg, (lo, hi, 0, 0, 0, 0, 0, 1), x, g, np.ones(len(g))))
    for lo, hi in ((6, 0), (0, -6), (6, -6)):   # small settings: continuity near 0
        x, _ = tone(1000, lv, seg); y = render("MV2", x, **mv2(lo, hi)); n = int(seg * FS); w = int(0.25 * FS)
        g = np.array([rms_db(y[(i + 1) * n - w:(i + 1) * n]) - L for i, L in enumerate(lv)])
        cases.append((0, seg, (lo, hi, 0, 0, 0, 0, 0, 1), x, g, np.ones(len(g))))
    tt = np.arange(int(1.5 * FS)) / FS
    for lo, hi in ((24, 0), (0, -24)):
        for x in (0.05 * np.sin(2 * np.pi * 1000 * tt), 0.05 * np.sign(np.sin(2 * np.pi * 1000 * tt))):
            y = render("MV2", x, **mv2(lo, hi)); a, b = int(0.6 * len(x)), int(0.95 * len(x))
            cases.append((3, 1000.0, (lo, hi), x, [20 * np.log10(amp_at(y[a:b], 1000) / amp_at(x[a:b], 1000))], [2.0]))
    for lo, hi in ((24, 0), (0, -24), (24, -24)):
        for D in (0.1, 1.0):
            x, _ = tone(1000, [-50] * 6 + [-10] * max(1, int(round(D * 20))) + [-50] * 50, 0.05)
            y = render("MV2", x, **mv2(lo, hi)); t2, g = gain_track(y, x, 1000, hop_ms=0.5)
            g = g - np.median(g[(t2 > 0.15) & (t2 < 0.29)])
            wgt = ((t2 > 0.25) & (np.abs(t2 - 0.3) > 0.002) & (np.abs(t2 - 0.3 - D) > 0.002)).astype(float)
            cases.append((1, 1000.0, (lo, hi), x, g, wgt))
    for L in (-40.0, -20.0, -6.0):
        x, _ = tone(100.0, [L], 1.5); y = render("MV2", x, **mv2(24, -24))
        s_ = y[int(1.0 * FS):int(1.4 * FS)]; a1 = amp_at(s_, 100.0)
        cases.append((2, 100.0, (24, -24), x, [20 * np.log10(amp_at(s_, 200.0) / a1 + 1e-12), 20 * np.log10(amp_at(s_, 300.0) / a1 + 1e-12)], [0.0, 0.3]))
    from scipy.io import wavfile
    vp = os.environ.get("VOCAL", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"))
    sr, vv = wavfile.read(vp); vv = vv.astype(np.float64); vv = vv[:, 0] if vv.ndim > 1 else vv
    if np.abs(vv).max() > 2: vv /= 2147483648.0 if np.abs(vv).max() > 40000 else 32768.0
    vx = vv[int(30 * sr):int(50 * sr)]; win = int(0.01 * FS); nw = len(vx) // win
    vin = np.array([rms_db(vx[i * win:(i + 1) * win]) for i in range(nw)])
    for st in ((12, 0), (0, -12), (18, -18)):
        y = render("MV2", vx, **mv2(*st))
        g = np.array([rms_db(y[i * win:(i + 1) * win]) for i in range(nw)]) - vin
        cases.append((4, 0.01, st, vx, g, (vin > vin.max() - 50).astype(float)))
    write_cases(path, cases)


# ------------------------------------------------------------------ Rider (Waves Vocal Rider) -> rider_fit

def vr(target=-21.0, sens=0.0, mn=-6.0, mx=6.0, idle=0.0, fast=0):
    """Vocal Rider settings. Idle goes in normalised (its text parser reads "0" as the bottom): +-11.5 dB = 0..1."""
    return {"Target": target, "Vocal Sensitivity": sens, "Range Min": mn, "Range Max": mx, "Idle": f"#{0.5 + idle / 23.0:.5f}",
            "Attack": "Fast" if fast else "Slow"}


def vr_steps(levels, segs, f=1000.0):
    lv = np.concatenate([np.full(int(s * FS), L, float) for L, s in zip(levels, segs)])
    return np.sqrt(2) * 10 ** (lv / 20) * np.sin(2 * np.pi * f * np.arange(len(lv)) / FS)


def vr_cases(seed_vocal=(30, 90, 150)):
    """(settings, stimulus, window s, weight function) for rider_fit: settings = target, sens, min, max, idle, fast."""
    R12 = dict(mn=-12.0, mx=12.0)
    c = []
    for fast in (0, 1):   # attack / release steps
        for hi in (-25, -20, -15, -10, -5):
            c.append(((-21, 0, -12, 12, 0, fast), vr_steps([-30, hi, -30], [3, 2.5, 3])))
        c.append(((-21, 0, -12, 12, 0, fast), vr_steps([-30, -10, -30, -10, -30, -10, -30], [4, .05, 2, .2, 2, 1, 4])))
        c.append(((-21, 0, -12, 12, -6, fast), vr_steps([-25, -90, -25], [4, 4, 3])))
    for drop in (-20, -24, -28, -32, -36):   # relative voice detection (Idle +3 so a park shows)
        c.append(((-21, 0, -12, 12, 3, 0), vr_steps([-10, drop], [2, 9])))
    for sens in (-6, 6):
        c.append(((-21, sens, -12, 12, 3, 0), vr_steps([-10, -28], [2, 9])))
    for idle, mn in ((-6, -6), (6, -6), (0, -12)):   # silence park
        c.append(((-21, 0, mn, 12, idle, 0), vr_steps([-25, -90, -25], [3, 6, 3])))
    for sens, L in ((0, -58), (0, -54), (-12, -44), (-12, -40), (12, -70), (12, -66)):   # absolute voice floor
        c.append(((-21, sens, -12, 12, 0, 0), np.concatenate([np.zeros(FS), vr_steps([L], [3])])))
    for T, mn, mx, lv in ((-21, -12, 12, range(-36, 1, 3)), (-21, -6, 6, range(-36, 1, 3)), (-21, 0, 12, range(-36, 1, 3)),
                          (-36, -12, 12, range(-54, -17, 3)), (-10, -12, 12, range(-30, 1, 3))):   # static staircases
        c.append(((T, 0, mn, mx, 0, 0), vr_steps(list(lv), [2.0] * len(lv))))
    cases = [(s, x, 0.005) for s, x in c]
    from scipy.io import wavfile
    vp = os.environ.get("VOCAL", os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"))
    sr, vv = wavfile.read(vp); vv = vv.astype(np.float64); vv = vv[:, 0] if vv.ndim > 1 else vv
    if np.abs(vv).max() > 2: vv /= 2147483648.0 if np.abs(vv).max() > 40000 else 32768.0
    for t0, st in zip(seed_vocal, ((-21, 0, -6, 6, 0, 0), (-21, 0, -12, 12, 0, 1), (-30, -6, -12, 12, -3, 0))):
        cases.append((st, vv[int(t0 * sr):int((t0 + 20) * sr)], 0.01))
    return cases


def test_vrexport(targets, path="rider_targets.bin", seed_vocal=(30, 90, 150)):
    """Vocal Rider cases for rider_fit (kind 4 = gain of 5 / 10 ms windows; tones weighted after 0.5 s, vocals where the input
    is above -45 dBFS). VOCAL env = another take; VRSEG="t0,t1,t2" = other 20 s segments (unseen check)."""
    if os.environ.get("VRSEG"): seed_vocal = tuple(float(v) for v in os.environ["VRSEG"].split(","))
    out = []
    for st, x, win in vr_cases(seed_vocal):
        y = render("VR", x, **vr(*st)); w = int(win * FS); nw = len(x) // w
        vin = np.array([rms_db(x[i * w:(i + 1) * w]) for i in range(nw)])
        g = np.array([rms_db(y[i * w:(i + 1) * w]) for i in range(nw)]) - vin
        wt = (vin > -45).astype(float) if win > 0.006 else ((np.arange(nw) * win > 0.5) & (vin > -100)).astype(float)
        g[vin < -100] = -200.0   # silent windows: no gain to compare
        out.append((4, win, st, x, g, wt))
    write_cases(path, out)


if __name__ == "__main__":
    test = sys.argv[1]; targets = sys.argv[2:] or ["CLA76B", "VXFETB", "CLA76U", "VXFETU"]
    globals()["test_" + test](targets)
