#include "framework/dsp/pedal.hpp"
#include <cstdio>
#include <array>
#include <memory>
#include <cmath>
using namespace hyperdsp;
int main(){
 for(unsigned rate:{8000u,44100u,48000u,96000u,192000u}){
  for(unsigned mode=1;mode<=8;++mode){
   auto p=std::make_unique<Pedal>();PedalSettings s;s.mode=mode;p->reset(rate,2,s);
   double energy=0,leak=0;
   std::array<float,257> l{},r{};
   float* data[]={l.data(),r.data()};
   for(unsigned b=0;b<128;++b){
    for(unsigned i=0;i<l.size();++i)l[i]=.3f*std::sin(6.28318530718*440*(b*l.size()+i)/rate);
    r.fill(0);p->process(data,2,l.size());
    for(unsigned i=0;i<l.size();++i){if(!std::isfinite(l[i])||!std::isfinite(r[i]))return 1;energy+=l[i]*l[i];leak+=r[i]*r[i];}
   }
   if(energy<.01||leak>1e-10){std::printf("FAIL rate=%u mode=%u energy=%g leak=%g\n",rate,mode,energy,leak);return 2;}
   s.wet=0;p->set(s);l.fill(.125f);r.fill(0);p->process(data,2,l.size());for(float v:l)if(v!=.125f)return 3;
  }
 }
 auto a=std::make_unique<Pedal>(),b=std::make_unique<Pedal>();PedalSettings s;s.mode=7;a->reset(48000,1,s);s.mode=8;b->reset(48000,1,s);
 double delta=0;
 for(unsigned i=0;i<48000;++i){float x=.3f*std::sin(.09*i)*(i%9600<4800),y=x;float* l=&x,*r=&y;a->process(&l,1,1);b->process(&r,1,1);delta+=std::abs(x-y);}
 std::printf("PEDAL_CORE 40 rate/mode combinations, auto/manual delta=%g\n",delta);
 return delta>1?0:4;
}
