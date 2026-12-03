import sys, os, subprocess, tempfile
sys.path.insert(0, os.path.expanduser("~/Projects/Threadline/Tools/TimeFX"))
import numpy as np, kit
from scipy.io import wavfile
FS=48000; PG="aumf,FPGr,FabF"
VX=os.path.expanduser("~/Projects/voxalist/build/GateReference/gate_render")
ST={"Classic":0,"Clean":1,"Vocal":2}
def pg(x, style="Clean", **p):
    base=dict(Threshold=-40,Ratio=100,Range=60,Attack=0.1,Release=150,Hold=0,Knee=0,Lookahead=0,Lookahead_Enabled=0)
    base.update(p)
    sets=[f"Style={ST[style]}"]+[f"{k.replace('_',' ')}={v}" for k,v in base.items()]
    y,lat=kit.render(PG,x,sets)
    if np.ndim(x)==1: y=y[:,0]
    if lat: y=np.concatenate([y[lat:],np.zeros((lat,)+y.shape[1:])])
    return y
VXK=dict(Threshold="thr",Ratio="ratio",Range="range",Attack="attack",Release="release",Hold="hold",Knee="knee",Lookahead="lams")
def vx(x, style="Clean", **p):
    base=dict(Threshold=-40,Ratio=100,Range=60,Attack=0.1,Release=150,Hold=0,Knee=0,Lookahead=0)
    base.update(p)
    args=[f"style={ST[style]}","hpf=20","lpf=20000"]+[f"{VXK[k]}={v}" for k,v in base.items() if k in VXK]
    if base.get("Lookahead_Enabled"): args.append("la=1")
    d=tempfile.mkdtemp(dir=os.path.dirname(os.path.abspath(__file__)))
    xi=np.asarray(x,np.float32); wavfile.write(d+"/in.wav",FS,np.stack([xi,xi],1) if xi.ndim==1 else xi)
    r=subprocess.run([VX,d+"/in.wav",d+"/out.wav",*args],capture_output=True,text=True)
    lat=int(r.stdout.split("latency")[1]); y=wavfile.read(d+"/out.wav")[1].astype(np.float64)
    if np.ndim(x)==1: y=y[:,0]
    for f in ("in.wav","out.wav"): os.remove(f"{d}/{f}")
    os.rmdir(d)
    if lat: y=np.concatenate([y[lat:],np.zeros((lat,)+y.shape[1:])])
    return y
def gain(y,x,floor=1e-7):
    g=np.full(len(x),np.nan); ok=np.abs(x)>floor; g[ok]=20*np.log10(np.abs(y[ok]/x[ok])+1e-30); return g

def quad(levdb, f=1000.0):
    """stereo quadrature tone: per-sample level array (dBFS peak) -> (n,2)."""
    ph=2*np.pi*f*np.arange(len(levdb))/FS; a=10**(np.asarray(levdb)/20)
    return np.stack([a*np.sin(ph), a*np.cos(ph)],1)
def qgain(y,x):
    return 10*np.log10((y**2).sum(1)/((x**2).sum(1)+1e-40)+1e-40)
