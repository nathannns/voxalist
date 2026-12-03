import json, sys, numpy as np
import g as G
from fit import run, NAMES, FS, quad
G.VX=G.os.path.join(G.os.path.dirname(G.os.path.abspath(G.__file__)),"../../../build/GateReference/gate_render")
style=sys.argv[1]; P=json.load(open(sys.argv[2] if len(sys.argv)>2 else f"p_{style}.json"))
res=np.load("vox_pg.npy",allow_pickle=True)[0]
x,y,p=res[(1,-95,style,"{}")]
x=x[:FS*20]
for extra in (dict(),dict(Range=80),dict(Hold=100,Release=50),dict(Knee=12,Ratio=2)):
    q=dict(p); q.update(extra)
    yv=G.vx(x.astype(np.float64),style,**q)
    gs=run(x,x,[q["Threshold"],q["Ratio"],q["Range"],q["Attack"],q["Hold"],q["Release"],q.get("Knee",0)],[P[k] for k in NAMES])
    ys=x*10**(gs/20)
    d=yv-ys
    print(style,extra,"null: max |diff| / max|x| = %.2e  (%.1f dB)"%(np.abs(d).max()/np.abs(x).max(), 20*np.log10(np.abs(d).max()/np.abs(x).max()+1e-30)))
