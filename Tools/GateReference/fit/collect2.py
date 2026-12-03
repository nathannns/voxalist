# grid 2: release law, hold law, detector (drop depth) per style
from g import *
import sys
from concurrent.futures import ThreadPoolExecutor
style=sys.argv[1]
cases=[]
for rel in (1,5,10,20,50,100,200,400,800,1500,3000,5000):
    for rng in (40,100): cases.append(("rel",rel,rng,0,-20.0,1000))
for hold in (10,25,50,100,250):
    for rel in (20,150,1500): cases.append(("hold",rel,100,hold,-20.0,1000))
for L0 in (-10.0,-30.0,-36.0,-39.0):
    for rel in (20,1500): cases.append(("det",rel,100,0,L0,1000))
for on in (10,30,60,100,200,300,500,1000):
    for rel in (20,150,1500): cases.append(("note",rel,100,0,-20.0,on))
cases=list(dict.fromkeys(cases))
def one(c):
    kind,rel,rng,hold,L0,on=c
    lev=np.concatenate([np.full(int(FS*0.3),-70.0),np.full(int(FS*on/1000),L0),np.full(int(FS*(2.0 if rel<1000 else 5.0)),-70.0)])
    x=quad(lev)
    g=qgain(pg(x,style,Threshold=-40,Ratio=100,Range=rng,Attack=1,Release=rel,Hold=hold),x)
    return c,(lev.astype(np.float32),g.astype(np.float32))
with ThreadPoolExecutor(10) as ex: res=dict(ex.map(one,cases))
np.save(f"g2_{style}.npy",np.array([res],dtype=object),allow_pickle=True)
print(style,len(res))
