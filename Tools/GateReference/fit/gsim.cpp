// Parametric gate model for fitting against Pro-G (per-sample gain out, dB).
#include <cmath>
#include <algorithm>
struct Svf { double a1=0,a2=0,a3=0,ic1=0,ic2=0,k=1;
  void hp(double fs,double fc,double q){ double g=std::tan(M_PI*fc/fs); k=1/q; a1=1/(1+g*(g+k)); a2=g*a1; a3=g*a2; }
  double proc(double v0){ double v3=v0-ic2, v1=a1*ic1+a2*v3, v2=ic2+a2*ic1+a3*v3; ic1=2*v1-ic1; ic2=2*v2-ic2; return v0-k*v1-v2; } };
enum { P_detHold, P_detTau, P_hyst, P_holdScale, P_holdOff, P_X, P_Xa, P_atkA, P_atkB, P_relA, P_relB,
       P_pmin, P_tauCup, P_tauCdn, P_s2a, P_s2rA, P_s2rB, P_s3a, P_s3rA, P_s3rB, P_tailW, P_tauS, P_tauSB, P_domain, P_vocalBoost, P_scDelay, P_softA, P_softB, P_D, P_hfK, P_hfDecay, P_tHold, P_tTau, P_tailWB, P_N };
static inline double co(double ms,double fs){ return ms<=1e-6?0.0:std::exp(-1.0/(ms*0.001*fs)); }
extern "C" void sim(const float* xl,const float* xr,int n,double fs,const double* s,const double* p,float* out,float* dbg)
{
  const double thr=s[0], ratio=s[1], range=s[2], atk=s[3], hold=s[4], rel=s[5], knee=s[6];
  const bool lin=p[P_domain]>0.5, vocal=p[P_vocalBoost]>0.5;
  Svf h[2][2]; for(auto&c:h) for(auto&f:c) f.hp(fs,5000,0.7071067811865476);
  const int dHold=(int)std::lround(p[P_detHold]*0.001*fs); const double dDec=co(p[P_detTau],fs);
  const int holdS=(int)std::lround(std::max(0.0,p[P_holdScale]*hold+p[P_holdOff])*0.001*fs);
  const double X=p[P_X], Xa=p[P_Xa];
  const double ca=co(p[P_atkA]+p[P_atkB]*atk,fs), tauR=p[P_relA]+p[P_relB]*rel;
  const double cUp=co(p[P_tauCup],fs), cDn=co(p[P_tauCdn],fs);
  const double c2a=co(p[P_s2a],fs), c2r=co(p[P_s2rA]+p[P_s2rB]*rel,fs), c3a=co(p[P_s3a],fs), c3r=co(p[P_s3rA]+p[P_s3rB]*rel,fs);
  const double w=p[P_tailW]+p[P_tailWB]*rel, cS=co(p[P_tauS]+p[P_tauSB]*rel,fs);
  const double floorDb=-range, floorL=std::pow(10.0,-range/20);
  const bool softOn=p[P_softA]>0; const double softStart=p[P_softA]+p[P_softB]*rel; double soft=0;
  const int scD=(int)std::lround(p[P_scDelay]); double ring[2][64]={{0}}; int rw=0;
  double env=0, env2=0, ehf=0; int envHold=0, env2Hold=0; const bool tSep=p[P_tHold]>0||p[P_tTau]>0;
  const int tHold=(int)std::lround(p[P_tHold]*0.001*fs); const double tDec=co(p[P_tTau],fs); const double hfDec=co(p[P_hfDecay],fs), hfK=p[P_hfK], atkMs=p[P_atkA]+p[P_atkB]*atk; bool open=false; int holdLeft=0; double c=0;
  double s1=lin?floorL:floorDb, s2=s1, s3=s1, slow=floorL; double relScaledCoef=co(tauR,fs), lastPm=-1;
  for(int i=0;i<n;++i){
    double lvl=0, hfl=0; const float* xs[2]={xl,xr};
    for(int ch=0;ch<2;++ch){ double v=xs[ch][i]; ring[ch][rw]=v; v=ring[ch][(rw-scD+64)&63];
      if(vocal){ const double hp=20.0*h[ch][1].proc(h[ch][0].proc(v)); hfl=std::max(hfl,std::fabs(hp)); v+=hp; }
      lvl=std::max(lvl,std::fabs(v)); }
    rw=(rw+1)&63;
    ehf = hfl>=ehf ? hfl : ehf*hfDec;
    if(lvl>=env){env=lvl; envHold=dHold;} else if(envHold>0) --envHold; else env*=dDec;
    if(lvl>=env2){env2=lvl; env2Hold=tHold;} else if(env2Hold>0) --env2Hold; else env2*=tDec;
    const double L=env>1e-10?20*std::log10(env):-200;
    const double L2=tSep ? (env2>1e-10?20*std::log10(env2):-200) : L;
    if(L>=thr){ if(!open) c=0; open=true; holdLeft=holdS; }
    else if(open){ if(L>=thr-p[P_hyst]) holdLeft=holdS; else if(holdLeft>0) --holdLeft; else open=false; }
    if(open) c=1+(c-1)*cUp;
    double T; // dB target
    if(open) T=X; else { const double u=thr-L2, sl=(ratio-1)*(lin?1.0:1.0+knee*(ratio-1)/150.0);
      const double red = u<=knee ? sl*u*u/(2*std::max(1e-3,knee)) : sl*(u-0.5*knee);
      T=std::min(X,std::max(floorDb,p[P_D]-red)); }
    const double pm=p[P_pmin]+(1-p[P_pmin])*c;
    if(pm!=lastPm){ relScaledCoef=co(tauR*pm,fs); lastPm=pm; }
    if(lin){ const double Tl=std::pow(10.0,T/20), Ta=open?std::pow(10.0,Xa/20):Tl;
      if(Ta>s1){ const double c_= hfK>0 ? co(atkMs+hfK*ehf,fs) : ca; s1=Ta+(s1-Ta)*c_; } else s1=Tl+(s1-Tl)*relScaledCoef;
      double m=std::min(1.0,s1);
      s2 = m>s2 ? m+(s2-m)*c2a : m+(s2-m)*c2r;
      s3 = s2>s3 ? s2+(s3-s2)*c3a : s2+(s3-s2)*c3r;
      double g=std::max(floorL,s3);
      if(softOn){ soft = open ? softStart : soft*cS; const double fl=std::max(floorL,soft), u=(g-floorL)/(1-floorL);
        out[i]=(float)(20*std::log10(fl+(1-fl)*u)); }
      else { slow = g>=slow ? g : g+(slow-g)*cS;
      out[i]=(float)(20*std::log10((1-w)*g+w*slow)); }
    } else {
      const double Ta=open?Xa:T;
      if(Ta>s1) s1=Ta+(s1-Ta)*ca; else s1=T+(s1-T)*relScaledCoef;
      double m=std::min(0.0,s1);
      s2 = m>s2 ? m+(s2-m)*c2a : m+(s2-m)*c2r;
      s3 = s2>s3 ? s2+(s3-s2)*c3a : s2+(s3-s2)*c3r;
      double g=std::max(floorDb,s3);
      double gl=std::pow(10.0,g/20);
      slow = gl>=slow ? gl : gl+(slow-gl)*cS;
      out[i]=(float)(20*std::log10((1-w)*gl+w*slow));
    }
    if(dbg) dbg[i]=(float)L;
  }
}
