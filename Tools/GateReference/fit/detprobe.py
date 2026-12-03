import json, sys
from g import *
from fit import run, NAMES
from concurrent.futures import ThreadPoolExecutor
n=int(FS*2.0)
FREQS=(5,10,15,20,30,50,80,120,200)
def stim(f):
    t=np.arange(n)/FS
    L=10**(-30/20)*np.sin(2*np.pi*f*t); R=np.full(n,10**(-80/20))
    L[:FS//4]=0
    return np.stack([L,R],1)
def pgone(a):
    style,f=a; x=stim(f)
    y=pg(x,style,Threshold=-20,Ratio=2,Range=80,Attack=0,Release=0,Hold=0)
    g=20*np.log10(np.abs(y[:,1])/x[:,1])
    return a,g
if __name__=="__main__":
    styles=sys.argv[1].split(",")
    with ThreadPoolExecutor(8) as ex: res=dict(ex.map(pgone,[(s,f) for s in styles for f in FREQS]))
    np.save("detprobe.npy",np.array([res],dtype=object),allow_pickle=True)
    for (s,f),g in sorted(res.items()):
        seg=g[FS:]
        print(f"{s:7s} {f:4d} Hz: mean {seg.mean():6.2f} min {seg.min():6.2f} max {seg.max():6.2f}")
