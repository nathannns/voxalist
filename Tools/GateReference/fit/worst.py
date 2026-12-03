import json, sys, numpy as np
from fit import *
style=sys.argv[1]; P=json.load(open(f"p_{style}.json")); pv=[P[k] for k in NAMES]
rows=[]
for xl,xr,st,pg,key in load_cases(style)+load_atk2(style):
    sim=run(xl,xr,st,pv); e=err(sim[::24],pg[::24],st[2]); rows.append((np.sqrt(np.mean(e**2)),key))
for xc in load_vox(style)+load_mono(style):
    e=vox_err(xc,pv); rows.append((np.sqrt(np.mean(e[e!=0]**2)) if np.any(e!=0) else 0,xc[4]))
rows.sort(key=lambda r:-r[0])
for r,k in rows[:15]: print(f"{r:7.2f} {k}")
groups={}
for r,k in rows: groups.setdefault(k[0],[]).append(r)
for g,v in groups.items(): print(g, "median rms %.2f"%np.median(v), "n",len(v))
