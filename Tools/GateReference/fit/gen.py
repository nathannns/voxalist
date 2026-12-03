"""Writes the fitted per-style constants (p_Classic.json, p_Clean.json, p_Vocal.json from fitstyle.py)
into the Voicing table of Source/DSP/NoiseGateModule.h. The module mirrors gsim.cpp; nulltest.py checks it."""
import json, os, re
HERE=os.path.dirname(os.path.abspath(__file__))
HDR=os.path.join(HERE,"../../../Source/DSP/NoiseGateModule.h")
def f(v):
    s=f"{v:.6g}"
    if "e" in s: s=f"{v:.8f}".rstrip("0")
    if "." not in s: s+=".0"
    if s.endswith("."): s+="0"
    return s+"f"
rows=[]
for style in ("Classic","Clean","Vocal"):
    p=json.load(open(os.path.join(HERE,f"p_{style}.json")))
    lin=p["domain"]>0.5
    assert abs(p["Xa"]-p["X"])<1e-6 and p.get("s2a",0)<1e-3 and p.get("s3a",0)<1e-3 and (lin or p.get("tailW",0)==0), style
    if lin: assert p.get("s3rA",0)<1e-3 and p.get("s3rB",0)<1e-6; sm=(p["s2rA"],p["s2rB"])
    else: assert p.get("s2rA",0)<0.01 and p.get("s2rB",0)<1e-6; sm=(p["s3rA"],p["s3rB"])
    assert p.get("vocalBoost",0)==(1 if style=="Vocal" else 0) and p.get("scDelay",0)==0
    vals=[p["X"],p["D"],p["hyst"],p["holdScale"],p["holdOff"],p["detHold"],p["detTau"],p.get("tHold",0),p.get("tTau",0),
          p["atkA"],p["atkB"],p.get("hfK",0),p.get("hfDecay",0),p["relA"],p["relB"],p["pmin"],p["tauCup"],sm[0],sm[1],
          p.get("softA",0),p.get("softB",0),p["tauS"] if p.get("softA",0)>0 else 0.0,
          p.get("tailW",0),p.get("tailWB",0),p["tauS"] if p.get("tailW",0)>0 else 0.0,p.get("tauSB",0) if p.get("tailW",0)>0 else 0.0]
    assert not (p.get("softA",0)>0 and p.get("tailW",0)>0) and (p.get("softA",0)==0 or p.get("tauSB",0)==0), style
    rows.append(f"            // {style}\n            {{ {'true' if lin else 'false'}, "+", ".join(f(v) for v in vals)+" },")
src=open(HDR).read()
a=src.index("static const std::array<Voicing, 3> table { {")+len("static const std::array<Voicing, 3> table { {")
b=src.index("        } };",a)
open(HDR,"w").write(src[:a]+"\n"+"\n".join(rows)+"\n"+src[b:])
print("\n".join(rows))
