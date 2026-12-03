from g import *
import sys
from concurrent.futures import ThreadPoolExecutor
style=sys.argv[1]
cases=[]
for atk in (0.1,1,10,50):
  for rng in (40,100):
    for gap in (2000,100,300):   # silence (ms at -70) before the -20 note: 2000 = fully closed; 100/300 = re-open mid-release
      cases.append((atk,rng,gap))
def one(c):
    atk,rng,gap=c
    lev=np.concatenate([np.full(int(FS*0.3),-70.0),np.full(int(FS*1.0),-20.0),np.full(int(FS*gap/1000),-70.0),np.full(int(FS*0.4),-20.0),np.full(int(FS*0.1),-70.0)])
    x=quad(lev)
    g=qgain(pg(x,style,Threshold=-40,Ratio=100,Range=rng,Attack=atk,Release=150,Hold=0),x)
    return c,(lev.astype(np.float32),g.astype(np.float32))
with ThreadPoolExecutor(8) as ex: res=dict(ex.map(one,cases))
np.save(f"atk_{style}.npy",np.array([res],dtype=object),allow_pickle=True)
print(style,len(res))
