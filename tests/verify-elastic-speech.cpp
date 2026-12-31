// Optional local speech PCM qualification; no synthesized speech or provider dependency in CTest.
#include "framework/dsp/graph_transition.hpp"
#include <fstream>
#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>
int main(int argc,char** argv){
 if(argc!=2){std::fprintf(stderr,"usage: verify-elastic-speech <48kHz mono float32 PCM>\n");return 2;}
 using namespace hyperdsp;
 std::ifstream f(argv[1],std::ios::binary|std::ios::ate);
 if(!f)return 2;
 const auto bytes=f.tellg();
 if(bytes<200000*4||bytes>48000*30*4||bytes%4!=0)return 2;
 auto count=size_t(bytes)/sizeof(float); f.seekg(0);
 std::vector<float> source(count); f.read(reinterpret_cast<char*>(source.data()),count*sizeof(float));
 if(!f||std::any_of(source.begin(),source.end(),[](float v){return !std::isfinite(v)||std::abs(v)>1.f;}))return 2;
 bool ok=true;
 for(unsigned start:{24000u,48000u,72000u,96000u})for(bool up:{true,false}){
  unsigned a=up?0:1024,b=up?1024:0;
  GraphOutputDelay old,next;old.prepare(a,1);next.prepare(b,1);
  auto output=source;float* p[]={output.data()};old.process(p,1,start);
  ElasticGraphCrossfade t(a,b,1,48000,960,48000);
  unsigned finished=0;float peak=0;double settle=0;unsigned nonfinite=0;
  for(unsigned pos=start;pos<count;){
   unsigned n=std::min<unsigned>(1+(pos*13+17)%511,count-pos);
   p[0]=output.data()+pos;
   t.process(p,1,n,[&](float*const* d,unsigned c,unsigned z){old.process(d,c,z);},[&](float*const* d,unsigned c,unsigned z){next.process(d,c,z);});
   if(t.complete()&&!finished)finished=pos+n;
   for(unsigned i=pos;i<pos+n;++i){
    peak=std::max(peak,std::abs(output[i]));
    nonfinite+=!std::isfinite(output[i]);
    if(finished&&i>=finished)settle=std::max(settle,double(std::abs(output[i]-source[i-b])));
   }
   pos+=n;
  }
  bool pass=finished&&finished-start<=2*1024+34+48000+960+511&&nonfinite==0&&settle==0&&peak<=1.f;
  ok&=pass;std::printf("SPEECH %u->%u t=%.2f duration_ms=%.2f forced=%d peak=%g nonfinite=%u settle_err=%g pass=%d\n",a,b,start/48000.,(finished-start)/48.,t.forced_splice(),peak,nonfinite,settle,pass);
 }
 return ok?0:1;
}
