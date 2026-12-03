import numpy as np, sys, json, time
from scipy.optimize import least_squares
from fit import *
style=sys.argv[1]
_ip=os.environ.get("INIT",f"p_{style}.json")
init=json.load(open(_ip)) if os.path.exists(_ip) else None
P0x=dict(softA=0.0,softB=0.0,hfK=0.0,hfDecay=10.0,tHold=0.0,tTau=0.0,tailWB=0.0)
P0={"Classic":dict(detHold=2,detTau=2.5,hyst=7,holdScale=1,holdOff=0,X=8,Xa=8,atkA=0,atkB=0.4343,relA=13,relB=0.4343,pmin=1,tauCup=100,tauCdn=1e9,
                   s2a=0,s2rA=10,s2rB=0,s3a=0,s3rA=40,s3rB=0,tailW=0,tauS=800,tauSB=0,domain=0,vocalBoost=0,scDelay=0),
    "Clean":dict(detHold=2,detTau=2.5,hyst=11,holdScale=1,holdOff=0,X=4.4,Xa=4.4,atkA=0.1,atkB=0.5,relA=60,relB=0.15,pmin=0.3,tauCup=150,tauCdn=1e9,
                   s2a=0,s2rA=10,s2rB=0,s3a=0,s3rA=0,s3rB=0,tailW=0.002,tauS=800,tauSB=0,domain=1,vocalBoost=0,scDelay=0),
    "Vocal":dict(detHold=2,detTau=2.5,hyst=7.6,holdScale=2,holdOff=0,X=0,Xa=0,atkA=10,atkB=0.3,relA=35,relB=0.1,pmin=1,tauCup=100,tauCdn=1e9,
                   s2a=10,s2rA=10,s2rB=0.1,s3a=0,s3rA=0,s3rB=0,tailW=0.005,tauS=800,tauSB=0,domain=1,vocalBoost=1,scDelay=0)}[style]
P0={**P0x,**P0}
if init: P0.update(init)
P0.setdefault("D",P0["X"])
for kv in os.environ.get("SET","").split(","):
    if kv: k,v=kv.split("="); P0[k]=float(v)
free=sys.argv[2].split(",")
cases=load_cases(style)
cases+=load_atk2(style)
_all=('{}','{"Range": 80}','{"Release": 100}','{"Release": 1000}','{"Ratio": 2, "Range": 60}','{"Hold": 100}','{"Threshold": -30, "Release": 100}')
VOX=(load_vox(style, which=_all if os.environ.get("VOXALL") else ("{}","{\"Range\": 80}")) if os.environ.get("VOX") else [])+load_mono(style)
VW=float(os.environ.get("VW","1.0"))
STRIDE=int(os.environ.get("STRIDE","24"))
def vec(q):
    p=dict(P0); p.update(dict(zip(free,q))); return [p[k] for k in NAMES], p
def resid(q):
    pv,_=vec(q); r=[]
    for xl,xr,st,pg,key in cases:
        sim=run(xl,xr,st,pv); r.append(err(sim[::STRIDE],pg[::STRIDE],st[2]))
    for xc in VOX: r.append((VW if xc[4][0]=="vox" else 1.0)*vox_err(xc,pv))
    return np.concatenate(r)
q0=[P0[k] for k in free]
r0=resid(q0); print("start rms",np.sqrt(np.mean(r0**2)),"n",len(r0)); sys.stdout.flush()
if os.environ.get("EVAL"): sys.exit()
lo=[{"detHold":0,"detTau":0.01,"hyst":0,"holdScale":0,"holdOff":-50,"X":0,"Xa":0,"atkA":0,"atkB":0,"relA":0,"relB":0,"pmin":0.01,"tauCup":1,"tauCdn":1,"s2a":0,"s2rA":0,"s2rB":0,"s3a":0,"s3rA":0,"s3rB":0,"tailW":0,"tauS":10,"tauSB":0,"scDelay":0,"softA":0,"softB":0,"D":0,"hfK":0,"hfDecay":0.1,"tHold":0,"tTau":0,"tailWB":0}[k] for k in free]
hi=[{"detHold":50,"detTau":100,"hyst":30,"holdScale":5,"holdOff":200,"X":20,"Xa":20,"atkA":100,"atkB":5,"relA":500,"relB":5,"pmin":1,"tauCup":5000,"tauCdn":1e9,"s2a":200,"s2rA":500,"s2rB":5,"s3a":200,"s3rA":500,"s3rB":5,"tailW":0.2,"tauS":10000,"tauSB":10,"scDelay":40,"softA":0.2,"softB":0.001,"D":20,"hfK":100000,"hfDecay":5000,"tHold":100,"tTau":500,"tailWB":0.001}[k] for k in free]
t=time.time()
s=least_squares(resid,q0,bounds=(lo,hi),x_scale="jac",diff_step=1e-3,max_nfev=int(os.environ.get("NFEV","60")))
_,p=vec(s.x)
r=resid(s.x); print("end rms",np.sqrt(np.mean(r**2)),"time",time.time()-t)
print(json.dumps({k:round(float(p[k]),5) for k in free}))
json.dump({k:float(v) for k,v in p.items()},open(os.environ.get("OUT",f"p_{style}.json"),"w"),indent=1)
