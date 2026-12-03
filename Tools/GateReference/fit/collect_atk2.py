from g import *
import sys
from concurrent.futures import ThreadPoolExecutor
style=sys.argv[1]
def ramp(a,b,ms):
    n=int(FS*ms/1000); w=0.5-0.5*np.cos(np.pi*np.arange(n)/n); return a+(b-a)*w
cases=[(atk,rng,gap) for atk in (0.1,3,10,30,100,300) for rng in (40,100) for gap in (2000,60,150,400)]
def one(c):
    atk,rng,gap=c
    lev=np.concatenate([np.full(int(FS*0.3),-70.0),ramp(-70,-20,5),np.full(int(FS*0.5),-20.0),ramp(-20,-70,5),np.full(int(FS*gap/1000),-70.0),ramp(-70,-20,5),np.full(int(FS*0.6),-20.0),np.full(int(FS*0.05),-70.0)])
    x=quad(lev)
    g=qgain(pg(x,style,Threshold=-40,Ratio=100,Range=rng,Attack=atk,Release=150,Hold=0),x)
    return c,(lev.astype(np.float32),g.astype(np.float32))
with ThreadPoolExecutor(6) as ex: res=dict(ex.map(one,cases))
np.save(f"atk2_{style}.npy",np.array([res],dtype=object),allow_pickle=True)
print(style,len(res))
