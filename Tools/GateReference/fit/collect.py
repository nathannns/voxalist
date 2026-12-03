# per-sample PG gain traces for release fitting: note length x release x range x hold, per style
from g import *
import sys, itertools
from concurrent.futures import ThreadPoolExecutor
style=sys.argv[1]
pre,post=int(FS*0.5),int(FS*3.0)
cases=[]
for on_ms in (30,100,300,1000,3000):
  for rel in (30,150,500,1500):
    for rng in (40,100):
      for hold in (0,100):
        if hold and (on_ms not in (300,1000) or rel!=150): continue
        cases.append((on_ms,rel,rng,hold))
def one(c):
    on_ms,rel,rng,hold=c
    on=int(FS*on_ms/1000)
    lev=np.concatenate([np.full(pre,-70.0),np.full(on,-20.0),np.full(post,-70.0)])
    x=quad(lev)
    g=qgain(pg(x,style,Threshold=-40,Ratio=100,Range=rng,Attack=1,Release=rel,Hold=hold),x)
    return c,g[pre-FS//100:].astype(np.float32)
with ThreadPoolExecutor(8) as ex: res=dict(ex.map(one,cases))
np.save(f"rel_{style}.npy",np.array([res],dtype=object),allow_pickle=True)
print(style,len(res))
