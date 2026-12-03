"""EQ 1A (Voxalist, IK T-RackS EQP-1A fit) vs Waves PuigTec EQP1A (aufx,P1AM,ksWV), with IK as the third column.
Usage: python3 puig_compare.py [curves]. PuigTec's AU has no "LowBoost" parameter: LowBoost_0..10 are all aliases
of that dial, normalised 0..1 = dial 0..11 (checked: HiBoost_3 = #5/11 renders exactly HiBoost 5). Its dials run
0..11, 10 = full scale. Curves are normalised to each unit's own flat level at 1 kHz (PuigTec sits +1.08 dB hot flat)."""
import os, re, subprocess, sys, hashlib
import numpy as np
from scipy.io import wavfile
from scipy import signal
import pultec_probe as P

VX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build/CompReference/vx_render")
CPS, KCS, SEL = (20, 30, 60, 100), (3, 4, 5, 8, 10, 12, 16), (5, 10, 20)


puig_sets = P.puig_sets


def vx_render(x, c):
    args = {"eqpLf": CPS.index(c.get("cps", 30)), "eqpLb": c.get("lb", 0), "eqpLa": c.get("la", 0),
            "eqpHf": KCS.index(c.get("kcs", 12)), "eqpHb": c.get("hb", 0), "eqpBw": c.get("bw", 5),
            "eqpAs": SEL.index(c.get("sel", 10)), "eqpHa": c.get("ha", 0)}
    x = np.concatenate([np.zeros(int(P.PRE * P.FS)), np.asarray(x, np.float64)]).astype(np.float32)
    key = hashlib.sha1(repr(sorted(args.items())).encode() + str(os.path.getmtime(VX)).encode() + x.tobytes()).hexdigest()[:16]
    out = os.path.join(P.CACHE, "vx" + key + ".wav")
    if not os.path.exists(out + ".lat"):
        inp = out + ".in.wav"; wavfile.write(inp, P.FS, np.stack([x, x], 1))
        r = subprocess.run([VX, inp, out, "type=16", *[f"{k}={v}" for k, v in args.items()]], capture_output=True, text=True)
        open(out + ".lat", "w").write(re.search(r"latency (\d+)", r.stdout).group(1)); os.remove(inp)
    lat = int(open(out + ".lat").read())
    y = wavfile.read(out)[1].astype(np.float64)[:, 0]
    return np.concatenate([y[lat:], np.zeros(lat)])[int(P.PRE * P.FS):], lat


def resp(render):
    y = render(P.NOISE)
    f, sxy = signal.csd(P.NOISE, y, P.FS, nperseg=16384); _, sxx = signal.welch(P.NOISE, P.FS, nperseg=16384)
    h = sxy / sxx
    return 20 * np.log10(np.abs(np.interp(FR, f, h.real) + 1j * np.interp(FR, f, h.imag)))


FR = np.geomspace(20, 20000, 120)
SHOW = (30, 60, 100, 200, 400, 1000, 3000, 5000, 8000, 10000, 12000, 16000, 20000)


def cases():
    c = []
    for cps in CPS:
        for lb, la in ((5, 0), (10, 0), (0, 5), (0, 10), (5, 5), (10, 10)):
            c.append(dict(lb=lb, la=la, cps=cps))
    for kcs in KCS:
        for hb, bw in ((5, 5), (10, 5), (10, 0), (10, 10)):
            c.append(dict(hb=hb, bw=bw, kcs=kcs))
    for sel in SEL:
        for ha in (5, 10):
            c.append(dict(ha=ha, sel=sel))
    c += [dict(lb=10, la=10, cps=60, hb=8, kcs=10, bw=5, ha=4, sel=20), dict(lb=4, la=6, cps=100, hb=6, kcs=5, bw=7)]
    return c


def curves():
    flat = {k: resp(r) for k, r in (("vx", lambda x: vx_render(x, {})[0]), ("pg", lambda x: P.render(x, puig_sets())))}
    P.PLUG = "aufx,Tr09,Ikmm"; flat["ik"] = resp(lambda x: P.render(x, P.ik_sets())); P.PLUG = "aufx,P1AM,ksWV"
    i1k = np.argmin(abs(FR - 1000))
    print("flat level at 1 kHz: EQ 1A %+.2f  PuigTec %+.2f  IK %+.2f dB" % tuple(flat[k][i1k] for k in ("vx", "pg", "ik")))
    print("flat shape vs 1 kHz:", "  ".join(f"{k}: " + " ".join(f"{s}:{flat[k][np.argmin(abs(FR-s))]-flat[k][i1k]:+.1f}" for s in (20, 30, 60, 10000, 20000)) for k in flat))
    rows = []
    for c in cases():
        v = resp(lambda x: vx_render(x, c)[0]) - flat["vx"][i1k]
        g = resp(lambda x: P.render(x, puig_sets(**c))) - flat["pg"][i1k]
        P.PLUG = "aufx,Tr09,Ikmm"; k = resp(lambda x: P.render(x, P.ik_sets(**c))) - flat["ik"][i1k]; P.PLUG = "aufx,P1AM,ksWV"
        rows.append((c, v, g, k))
        d = v - g
        print(f"{str(c):60s} rms EQ1A-Puig {np.sqrt(np.mean(d**2)):5.2f}  max {np.max(abs(d)):5.2f} dB | EQ1A-IK {np.sqrt(np.mean((v-k)**2)):4.2f}", flush=True)
        for name, arr in (("EQ 1A", v), ("Puig ", g), ("IK   ", k)):
            print("     " + name + " " + " ".join(f"{s/1000:g}k:{arr[np.argmin(abs(FR-s))]:+5.1f}" if s >= 1000 else f"{s}:{arr[np.argmin(abs(FR-s))]:+5.1f}" for s in SHOW))
    np.save(os.path.join(P.HERE, "puig_compare.npy"), np.array([(r[1], r[2], r[3]) for r in rows]))


if __name__ == "__main__":
    P.PLUG = "aufx,P1AM,ksWV"
    if len(sys.argv) < 2 or sys.argv[1] == "curves":
        curves()
