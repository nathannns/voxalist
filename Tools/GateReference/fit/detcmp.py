import json, sys, numpy as np
from fit import run, NAMES, FS
from detprobe import stim, FREQS
res=np.load("detprobe.npy",allow_pickle=True)[0]
style=sys.argv[1]; P=json.load(open(sys.argv[2] if len(sys.argv)>2 else f"p_{style}.json"))
for f in FREQS:
    x=stim(f).astype(np.float32); g=run(np.ascontiguousarray(x[:,0]),np.ascontiguousarray(x[:,1]),[-20,2,80,0,0,0,0],[P[k] for k in NAMES])
    pg=res[(style,f)]
    print(f"{f:4d} Hz: PG mean {pg[FS:].mean():6.2f} min {pg[FS:].min():6.2f} | sim mean {g[FS:].mean():6.2f} min {g[FS:].min():6.2f}")
