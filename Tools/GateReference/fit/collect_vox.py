import json
from g import *
from scipy.signal import resample_poly
from concurrent.futures import ThreadPoolExecutor
TAKES=[os.path.expanduser("~/Desktop/NATAL/TRIMAKASIH TUHAN/VOX_1.wav"), os.path.expanduser("~/Music/MULTITRACK/Denganmu Tuhan/(Vocals).wav")]
def env_db(x, ms):
    w=int(FS*ms/1000); m=len(x)//w; return 10*np.log10(np.mean(x[:m*w].reshape(m,w)**2,axis=1)+1e-30)
def take(path, hiss):
    sr,x=wavfile.read(path); x=x.astype(np.float64)
    x=(x[:,0] if x.ndim>1 else x); x=x/np.abs(x).max()
    x=resample_poly(x,160,147)[:FS*60] if sr==44100 else x[:FS*60]
    e=env_db(x,50.0); act=e>e.max()-40
    x=x*10**((-18-10*np.log10(np.mean(10**(e[act]/10))))/20)
    return (x+np.random.default_rng(9).standard_normal(len(x))*10**(hiss/20)).astype(np.float32)
SETS=[("Classic",dict()),("Clean",dict()),("Vocal",dict()),
      ("Classic",dict(Range=80)),("Clean",dict(Range=80)),("Vocal",dict(Range=80)),
      ("Classic",dict(Hold=100)),("Clean",dict(Release=100)),("Vocal",dict(Release=1000)),("Clean",dict(Ratio=2,Range=60)),("Classic",dict(Threshold=-30,Release=100))]
def one(a):
    ti,hiss,(style,extra)=a
    x=take(TAKES[ti],hiss)
    p=dict(Threshold=-40,Ratio=5,Range=40,Attack=1,Hold=25,Release=300); p.update(extra)
    y=pg(x.astype(np.float64),style,**p)
    return a,(x,y.astype(np.float32),p)
jobs=[(ti,hiss,s) for ti in (0,1) for hiss in (-95,-75) for s in SETS]
with ThreadPoolExecutor(8) as ex: res=list(ex.map(one,jobs))
out={(ti,hiss,style,json.dumps(extra)):v for (ti,hiss,(style,extra)),v in res}
np.save("vox_pg.npy",np.array([out],dtype=object),allow_pickle=True)
print(len(out))
