# mono fit cases with smooth / HF onsets (block gains, like the vocal cases)
from g import *
from scipy.signal import butter, sosfilt
from concurrent.futures import ThreadPoolExecutor
import sys
style=sys.argv[1]
n=int(FS*2.0); t=np.arange(n)/FS; on=int(FS*0.4)
def db(x): return 10**(x/20)
def env(ms, start=on, stop=None):
    e=np.zeros(n); k=int(FS*ms/1000)
    if k: e[start:start+k]=0.5-0.5*np.cos(np.pi*np.arange(k)/k)
    e[start+k:]=1
    if stop is not None:
        e2=np.zeros(n); e2[stop:stop+k]=0.5-0.5*np.cos(np.pi*np.arange(k)/k); e2[stop+k:]=1; e=e*(1-e2)
    return e
rng=np.random.default_rng(1)
hf=sosfilt(butter(4,[7000,15000],'bandpass',fs=FS,output='sos'),rng.standard_normal(n)); hf/=np.sqrt(np.mean(hf**2))
mid=sosfilt(butter(4,[3000,6000],'bandpass',fs=FS,output='sos'),rng.standard_normal(n)); mid/=np.sqrt(np.mean(mid**2))
s1k=np.sin(2*np.pi*1000*t); s200=np.sin(2*np.pi*200*t+.3)
off=on+int(FS*0.8)
S={"hf30":db(-30)*hf*env(5,stop=off),"hf45":db(-45)*hf*env(5,stop=off),"hf55":db(-55)*hf*env(5,stop=off),
   "mid35":db(-35)*mid*env(5,stop=off),"1k+hf40":(db(-20)*s1k+db(-40)*hf)*env(5,stop=off),
   "abrupt1k":db(-20)*np.sin(2*np.pi*1000*t+.7)*env(0,stop=off),"abrupt200":db(-15)*s200*env(0,stop=off),
   "smooth200":db(-15)*s200*env(10,stop=off),"breath+vowel":db(-50)*hf*env(20,on-int(FS*0.15),on)+db(-15)*s200*env(10,stop=off)}
cases=[(k,atk) for k in S for atk in (0.1,10,50)]
def one(c):
    k,atk=c; x=S[k]+db(-95)*rng.standard_normal(n)*0
    y=pg(x,style,Threshold=-40,Ratio=100,Range=80,Attack=atk,Release=150,Hold=10)
    return c,(x.astype(np.float32),y.astype(np.float32),dict(Threshold=-40,Ratio=100,Range=80,Attack=atk,Release=150,Hold=10))
with ThreadPoolExecutor(8) as ex: res=dict(ex.map(one,cases))
np.save(f"mono_{style}.npy",np.array([res],dtype=object),allow_pickle=True); print(style,len(res))
