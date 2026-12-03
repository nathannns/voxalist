"""Black-box measurement of IK T-RackS EQ-73 (AU aufx,Tr26,Ikmm) for EQ 73's VNTG voicing. Reuses n73_probe's render.
Parameter text as the AU prints it: Mic=On|Off, Gain=-20..+20 (2 dB), Low Freq=35Hz|..|Off, Low/High/Presence=-16..16,
Pres Freq=0.35kHz..7.2kHz|Off, HP Freq=50Hz..300Hz|Off, Output=-20..+20, Eq, Phase."""
import json, os, sys, numpy as np
import n73_probe as P
PLUG = "aufx,Tr26,Ikmm"
LF = {None: "Off", 35: "35Hz", 60: "60Hz", 110: "110Hz", 220: "220Hz"}
HP = {None: "Off", 50: "50Hz", 80: "80Hz", 160: "160Hz", 300: "300Hz"}
PF = {None: "Off", 0.36: "0.35kHz", 0.7: "0.7kHz", 1.6: "1.6kHz", 3.2: "3.2kHz", 4.8: "4.8kHz", 7.2: "7.2kHz"}


def g2(v):  # IK's Gain / Output text (2 dB steps)
    v = int(round(v)); return "0" if v == 0 else f"{v:+d}"


def ik(mic=False, gain=0, hpf=None, lf=None, lg=0.0, mf=None, mg=0.0, hg=0.0, eq=True, out=0, phase=False):
    return [f"Mic={'On' if mic else 'Off'}", f"Gain={g2(gain)}", f"Low Freq={LF[lf]}", f"Low={lg:.1f}", f"Pres Freq={PF[mf]}",
            f"Presence={mg:.1f}", f"High={hg:.1f}", f"HP Freq={HP[hpf]}", f"Eq={'On' if eq else 'Off'}", f"Output={g2(out)}",
            f"Phase={'On' if phase else 'Off'}"]


def response(sets, level=None, nper=16384):
    return P.response(sets, nper=nper, level=level, plug=PLUG)


def harmonics(f0, level_db, sets, seg=2.0):
    return P.harmonics(f0, level_db, sets, seg, plug=PLUG)


def kv(args):
    d = {}
    for a in args:
        k, v = a.split("=")
        d[k] = (v == "1") if k in ("mic", "eq", "phase") else (None if v == "off" else float(v))
    return d


if __name__ == "__main__":
    test = sys.argv[1] if len(sys.argv) > 1 else "flat"
    extra = kv(sys.argv[2:])
    if test == "flat":
        f, h = response(ik(**extra))
        for fq in (10, 15, 20, 30, 50, 100, 300, 1000, 3000, 6000, 10000, 12000, 15000, 18000, 20000, 22000):
            i = np.argmin(abs(f - fq)); print(f"{fq:6d} Hz  {20*np.log10(abs(h[i])):+7.2f} dB  {np.degrees(np.angle(h[i])):+7.1f} deg")
    if test == "thd":
        for f0 in (117, 1013):
            for lv in (-36, -24, -18, -12, -6, 0):
                h, g = harmonics(f0, lv, ik(**extra))
                print(f"{f0:5d} Hz {lv:+4d} dBFS rms  gain {g:+6.2f}  H2 {h[0]:+6.1f} H3 {h[1]:+6.1f} H4 {h[2]:+6.1f} H5 {h[3]:+6.1f} dBc", flush=True)


G = [round(-16 + 1.6 * i, 1) for i in range(21)]  # IK's knobs reach +-16


def dense_cases():
    nz = [g for g in G if g]
    cases = [dict(lf=lf, lg=g) for lf in (35, 60, 110, 220) for g in G]
    cases += [dict(mf=mf, mg=g) for mf in (0.36, 0.7, 1.6, 3.2, 4.8, 7.2) for g in nz]
    cases += [dict(hg=g) for g in nz] + [dict(hpf=h) for h in (50, 80, 160, 300)]
    cases += [dict(), dict(eq=False)]
    # independence and in-between gains
    cases += [dict(lf=110, lg=9, mf=1.6, mg=-6, hg=6), dict(lf=60, lg=-9, mf=3.2, mg=9, hg=-6, hpf=80),
              dict(lf=220, lg=15, mf=0.36, mg=15, hg=15), dict(lf=35, lg=-15, mf=7.2, mg=-15, hg=-15, hpf=300),
              dict(lf=110, lg=6, hpf=160), dict(lf=35, lg=12, hpf=50), dict(mf=7.2, mg=9, hg=9), dict(mf=0.36, mg=-9, lf=220, lg=9)]
    off = (-15.2, -10.4, -5.2, -0.7, 0.8, 4.0, 10.1, 15.2)  # between the knots
    cases += [dict(lf=lf, lg=g) for lf in (60, 220) for g in off]
    cases += [dict(mf=mf, mg=g) for mf in (0.7, 4.8) for g in off]
    cases += [dict(hg=g) for g in off]
    return cases


def run_grid(path, cases):
    H = []
    for i, c in enumerate(cases):
        f, h = response(ik(**c)); H.append(P.interp(f, h))
        print(f"{i + 1}/{len(cases)} {c}", flush=True)
    np.savez(path, freqs=P.FREQS, H=np.array(H), cases=json.dumps(cases))


if __name__ == "__main__" and sys.argv[1:2] == ["dense"]:
    run_grid(os.path.join(P.HERE, "ik_dense.npz"), dense_cases())
