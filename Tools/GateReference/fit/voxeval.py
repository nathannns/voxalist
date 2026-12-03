import json, sys, numpy as np
from fit import run, FS
ST={"Classic":0,"Clean":1,"Vocal":2}
def bgain(y,x,ms=10.0):
    w=int(FS*ms/1000); m=len(x)//w
    X=x[:m*w].reshape(m,w).astype(np.float64); Y=y[:m*w].reshape(m,w).astype(np.float64)
    return 10*np.log10((Y**2).sum(1)/((X**2).sum(1)+1e-30)+1e-30), 10*np.log10((X**2).mean(1)+1e-30)
def stats(gp,gv,lev):
    busy=(gp<-1)|(gv<-1); d=np.abs(gp-gv)[busy]
    return busy.mean()*100, np.median(d), np.percentile(d,90)
def simgain(x,style,p,params):
    s=[p["Threshold"],p["Ratio"],p["Range"],p["Attack"],p["Hold"],p["Release"],0]
    from fit import NAMES
    g=run(x,x,s,[params[k] for k in NAMES]); return x*10**(g/20)
if __name__=="__main__":
    res=np.load("vox_pg.npy",allow_pickle=True)[0]
    P={s:json.load(open(f"p_{s}.json")) for s in ST if __import__("os").path.exists(f"p_{s}.json")}
    vx="--vx" in sys.argv
    for k,(x,y,p) in sorted(res.items()):
        ti,hiss,style,extra=k
        if style not in P and not vx: continue
        if vx:
            import g as G
            yv=G.vx(x.astype(np.float64),style,**p)
        else: yv=simgain(x,style,p,P[style])
        gp,lev=bgain(y,x); gv,_=bgain(yv,x)
        b,med,p90=stats(gp,gv,lev)
        print(f"take{ti} hiss{hiss} {style:7s} {extra:32s}: gating {b:4.1f}% |PG-model| median {med:5.2f} p90 {p90:5.2f} dB")
