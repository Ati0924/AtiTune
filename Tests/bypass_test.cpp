#include "../Source/PitchCore.h"
#include <cstdio>
using namespace atitune;
int main(){
  const double sr=44100; PitchCorrector pc; pc.prepare(sr,2,70.f);
  const int N=(int)(sr*4), D=pc.latencySamples();
  std::vector<float> x(N),y(N);
  double ph=0; for(int i=0;i<N;i++){ ph+=2*kPi*(440*std::pow(2.0,0.35/12.0))/sr; float e=std::min(1.0,i/2000.0); x[i]=0.2f*e*(float)(std::sin(ph)+0.4*std::sin(2*ph)+0.2*std::sin(3*ph)); }
  Params P; P.retuneMs=0; P.vibrato=0; P.allowed=scaleNotes(Chromatic,0);
  // half the notes: toggle bypass at 2 s
  std::vector<float> yb(N);
  for(int pass=0;pass<2;pass++){
    pc.reset();
    for(int pos=0;pos<N;pos+=256){
      int n=std::min(256,N-pos); P.bypass = pass==0 ? true : (pos>=(int)(2*sr));
      pc.setParams(P);
      float l[256],r[256]; for(int i=0;i<n;i++) l[i]=r[i]=x[pos+i];
      const float* in[2]={l,r}; float* out[2]={l,r}; pc.process(in,out,n);
      for(int i=0;i<n;i++) (pass==0?yb:y)[pos+i]=l[i];
    }
  }
  double maxd=0; for(int i=D+10;i<N;i++) maxd=std::max(maxd,(double)std::fabs(yb[i]-x[i-D]));
  printf("full bypass vs input delayed by %d samples: max diff %.3g\n",D,maxd);
  double mj=0,mx=0; for(int i=1;i<N;i++){ mj=std::max(mj,(double)std::fabs(y[i]-y[i-1])); mx=std::max(mx,(double)std::fabs(x[i]-x[i-1])); }
  printf("bypass engaged at 2 s while correcting +35c: max sample jump %.3f (input's own max %.3f) -> %s\n",mj,mx,mj<=mx*1.5?"no click":"CLICK");
}
