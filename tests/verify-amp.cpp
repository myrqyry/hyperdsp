#include "framework/dsp/amp.hpp"
#include <cstdio>
#include <array>
#include <memory>
#include <cmath>
using namespace hyperdsp;
int main(){
 for(unsigned rate:{8000u,44100u,48000u,96000u,192000u}){
  for(unsigned mode=1;mode<=13;++mode){
   auto p=std::make_unique<Amp>();AmpSettings s;s.mode=mode;p->reset(rate,2,s);
   double energy=0,leak=0;
   std::array<float,257> l{},r{};
   float* data[]={l.data(),r.data()};
   for(unsigned b=0;b<128;++b){
    for(unsigned i=0;i<l.size();++i)l[i]=.3f*std::sin(6.28318530718*440*(b*l.size()+i)/rate);
    r.fill(0);p->process(data,2,l.size());
    for(unsigned i=0;i<l.size();++i){if(!std::isfinite(l[i])||!std::isfinite(r[i]))return 1;energy+=l[i]*l[i];leak+=r[i]*r[i];}
   }
   if(energy<.01||leak>1e-10){std::printf("FAIL rate=%u mode=%u energy=%g leak=%g\n",rate,mode,energy,leak);return 2;}
   s.wet=0;s.output_db=0;p->set(s);
   for(unsigned b=0;b<10;++b){l.fill(.125f);r.fill(0);p->process(data,2,l.size());}for(float v:l)if(v!=.125f)return 3;
  }
 }
 // Compare all four complete voicings and four power stage models.
 for(unsigned start:{1u,10u}){
  std::array<std::array<float,4096>,4> waves{};
  for(unsigned i=0;i<4;++i){
   Amp p;AmpSettings s;s.mode=start+i;p.reset(48000,1,s);
   for(unsigned j=0;j<waves[i].size();++j)waves[i][j]=.3f*std::sin(.09*j);
   float* ptr=waves[i].data();p.process(&ptr,1,waves[i].size());
   for(unsigned prev=0;prev<i;++prev)if(waves[prev]==waves[i])return 4;
  }
 }
 // Nonzero preamp bias must not create sound without input.
 Amp p;AmpSettings s;s.mode=9;s.bias=.2f;p.reset(48000,1,s);
 std::array<float,1024> silence{};float* z=silence.data();p.process(&z,1,silence.size());
 for(float v:silence)if(v!=0)return 5;
 std::printf("AMP_CORE 65 rate/mode combinations, voicings distinct, biased silence\n");
 return 0;
}
