#include "framework/dsp/time_effect.hpp"
#include "framework/dsp/space.hpp"
#include <chrono>
#include <cstdio>
using namespace hyperdsp;
int main(){
 constexpr unsigned N=480,blocks=2500;
 std::array<float,N> l{},r{},a{},b{};float* p[]={l.data(),r.data()};
 for(unsigned i=0;i<N;++i){a[i]=.2f*std::sin(.13*i);b[i]=-.3f*a[i];}
 auto bench=[&](const char* name,auto& e){
  double total=0,sum=0;
  for(unsigned k=0;k<blocks;++k){l=a;r=b;auto t=std::chrono::steady_clock::now();e.process(p,2,N);total+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count();sum+=l[k%N];}
  printf("%s mean_us=%.4f checksum=%.7f\n",name,total/blocks,sum);
 };
 for(auto mode:{TimeMode::Chorus,TimeMode::Flanger,TimeMode::Pitch}){
  TimeSettings s;s.mode=mode;s.pitch=7;s.delay_ms=5;s.depth_ms=2;s.stereo=.7f;s.rate_hz=2.3f;s.wet=1;
  TimeEffect e;e.reset(48000,2,s);bench(mode==TimeMode::Chorus?"chorus":mode==TimeMode::Flanger?"flanger":"pitch",e);
 }
 SpaceSettings s;s.mode=SpaceMode::Phaser;s.width=.7f;Space e;e.reset(48000,2,s);bench("phaser",e);
 ModulationMatrix m;for(unsigned i=0;i<4;++i)m.configure(i,48000,{1,int(i),0,.73+i*.31,.7,10,100,0},true);
 auto t=std::chrono::steady_clock::now();double sum=0;
 for(unsigned i=0;i<N*blocks;++i){auto v=m.next(nullptr,0);sum+=v.sum(i%4);}
 printf("matrix4 mean_us=%.4f checksum=%.7f\n",std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/blocks,sum);
}
