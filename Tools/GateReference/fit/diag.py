import json, sys, numpy as np
from voxeval import *
res=np.load("vox_pg.npy",allow_pickle=True)[0]
style=sys.argv[1]; extra=sys.argv[2] if len(sys.argv)>2 else "{}"
P=json.load(open(f"p_{style}.json"))
x,y,p=res[(1,-95,style,extra)]
yv=simgain(x,style,p,P)
gp,lev=bgain(y,x,5.0); gv,_=bgain(yv,x,5.0)
d=gv-gp; busy=(gp<-1)|(gv<-1)
print("mean signed (model-PG) on busy:",d[busy].mean(), "median",np.median(d[busy]))
# bucket by PG gain
for lo,hi in ((-1,0),(-5,-1),(-15,-5),(-30,-15),(-39,-30),(-41,-39),(-81,-41)):
    m=busy&(gp>=lo)&(gp<hi)
    if m.sum(): print(f"PG gain [{lo},{hi}): n {m.sum():5d} signed median {np.median(d[m]):6.2f} |d| median {np.median(np.abs(d[m])):5.2f}")
# phases: opening (gp rising) vs releasing
dg=np.gradient(gp)
for nm,m in (("rising",busy&(dg>0.5)),("falling",busy&(dg<-0.5)),("steady",busy&(np.abs(dg)<=0.5))):
    print(f"{nm:8s} n {m.sum():5d} signed median {np.median(d[m]):6.2f} |d| median {np.median(np.abs(d[m])):5.2f}")
