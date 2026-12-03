import numpy as np, ctypes, sys, os
FS=48000
lib=ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)),os.environ.get("GSIM","libgsim.dylib")))
lib.sim.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_int,ctypes.c_double,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p]
NAMES="detHold detTau hyst holdScale holdOff X Xa atkA atkB relA relB pmin tauCup tauCdn s2a s2rA s2rB s3a s3rA s3rB tailW tauS tauSB domain vocalBoost scDelay softA softB D hfK hfDecay tHold tTau tailWB".split()
def quad(levdb, f=1000.0):
    ph=2*np.pi*f*np.arange(len(levdb))/FS; a=10**(np.asarray(levdb)/20)
    return np.ascontiguousarray((a*np.sin(ph)).astype(np.float32)), np.ascontiguousarray((a*np.cos(ph)).astype(np.float32))
def run(xl,xr,settings,p):
    out=np.zeros(len(xl),np.float32)
    s=np.asarray(settings,np.float64); pp=np.asarray(p,np.float64)
    lib.sim(xl.ctypes.data,xr.ctypes.data,len(xl),float(FS),s.ctypes.data,pp.ctypes.data,out.ctypes.data,None)
    return out
def load_cases(style):
    """-> list of (xl,xr,settings[thr,ratio,range,atk,hold,rel,knee], pg_gain_db)"""
    cases=[]
    r=np.load(f"rel_{style}.npy",allow_pickle=True)[0]
    pre,post=int(FS*0.5),int(FS*3.0)
    for (on_ms,rel,rng,hold),g in r.items():
        lev=np.concatenate([np.full(pre,-70.0),np.full(int(FS*on_ms/1000),-20.0),np.full(post,-70.0)])
        xl,xr=quad(lev); full=np.full(len(lev),np.nan,np.float32); full[pre-FS//100:pre-FS//100+len(g)]=g
        cases.append((xl,xr,[-40,100,rng,1,hold,rel,0],full,("rel",on_ms,rel,rng,hold)))
    a=np.load(f"atk_{style}.npy",allow_pickle=True)[0]
    for (atk,rng,gap),(lev,g) in a.items():
        xl,xr=quad(lev); cases.append((xl,xr,[-40,100,rng,atk,0,150,0],g,("atk",atk,rng,gap)))
    b=np.load(f"g2_{style}.npy",allow_pickle=True)[0]
    for c,(lev,g) in b.items():
        kind,rel,rng,hold,L0,on=c; xl,xr=quad(lev); cases.append((xl,xr,[-40,100,rng,1,hold,rel,0],g,c))
    return cases
def err(sim,pg,rng):
    ok=np.isfinite(pg)
    d=np.clip(sim,-rng,0)-np.clip(pg,-rng,0)
    return d[ok]

BLK=96
def blockdb(x2, y2):
    m=len(x2)//BLK
    return 10*np.log10(y2[:m*BLK].reshape(m,BLK).sum(1)/(x2[:m*BLK].reshape(m,BLK).sum(1)+1e-30)+1e-30)
def load_vox(style, which=("{}","{\"Range\": 80}"), takes=(0,1), hiss=(-95,), seconds=60):
    import json as _j
    res=np.load("vox_pg.npy",allow_pickle=True)[0]; out=[]
    for (ti,hs,st,extra),(x,y,p) in res.items():
        if st!=style or extra not in which or ti not in takes or hs not in hiss: continue
        n=FS*seconds; x=np.ascontiguousarray(x[:n]); y=y[:n].astype(np.float64)
        x2=x.astype(np.float64)**2
        out.append((x,x2,[p["Threshold"],p["Ratio"],p["Range"],p["Attack"],p["Hold"],p["Release"],0],blockdb(x2,y**2),("vox",ti,extra)))
    return out
def vox_err(xc, pv):
    x,x2,st,gp,key=xc
    g=run(x,x,st,pv)
    gs=blockdb(x2, x2*10**(g.astype(np.float64)/10))
    m=len(gp); live=x2[:m*BLK].reshape(m,BLK).sum(1)>BLK*1e-11
    busy=((gp<-0.5)|(gs<-0.5))&live
    d=np.clip(gs,-st[2],0)-np.clip(gp,-st[2],0)
    return np.where(busy,d,0.0)

def load_mono(style):
    if not os.path.exists(f"mono_{style}.npy"): return []
    res=np.load(f"mono_{style}.npy",allow_pickle=True)[0]; out=[]
    for key,(x,y,p) in res.items():
        x=np.ascontiguousarray(x); x2=x.astype(np.float64)**2
        out.append((x,x2,[p["Threshold"],p["Ratio"],p["Range"],p["Attack"],p["Hold"],p["Release"],0],blockdb(x2,y.astype(np.float64)**2),("mono",)+key))
    return out
def load_atk2(style):
    if not os.path.exists(f"atk2_{style}.npy"): return []
    a=np.load(f"atk2_{style}.npy",allow_pickle=True)[0]; out=[]
    for (atk,rng,gap),(lev,g) in a.items():
        xl,xr=quad(lev); out.append((xl,xr,[-40,100,rng,atk,0,150,0],g,("atk2",atk,rng,gap)))
    return out
