#include "framework/dsp/pedal.hpp"
#include <cstdio>
#include <array>
#include <memory>
#include <cmath>
#include <vector>
#include <algorithm>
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
   s.wet=0;p->set(s);for(unsigned i=0;i<rate/100;i+=l.size()){l.fill(.125f);r.fill(0);p->process(data,2,l.size());}l.fill(.125f);r.fill(0);p->process(data,2,l.size());for(float v:l)if(v!=.125f)return 3;
  }
 }
 // Gain ramp in dry mix, with one sample clock for both channels.
 auto ramp=[](unsigned rate,unsigned block){
  auto p=std::make_unique<Pedal>();PedalSettings s;s.wet=0;p->reset(rate,2,s);
  float a=.4f,b=.2f;float* warm[]={&a,&b};p->process(warm,2,1);
  s.output_db=-12.041199826559248f;p->set(s);
  const unsigned n=rate/100;std::vector<float> l(2*n,.4f),r(2*n,.2f);
  for(unsigned i=0;i<l.size();){unsigned count=std::min(block,unsigned(l.size())-i);float* planes[]={l.data()+i,r.data()+i};p->set(s);p->process(planes,2,count);i+=count;}
  double error=0;for(unsigned i=0;i<l.size();++i){float expected=.4f*(1-.75f*std::min(1.f,float(i+1)/n));error=std::max({error,double(std::abs(l[i]-expected)),double(std::abs(r[i]-.5f*expected))});}
  return std::pair{std::move(l),error};
 };
 for(unsigned rate:{8000u,48000u,192000u}){
  const auto a=ramp(rate,1),b=ramp(rate,257);
  std::printf("PEDAL_RAMP rate=%u error=%g/%g\n",rate,a.second,b.second);
  // Existing float LinearRamp accumulates rounding at 192 kHz (1920 steps).
  if(a.second>2e-5||b.second>2e-5||a.first!=b.first)return 5;
 }
 // Compare a continuous drive/tone edit with an unchanged and a
 // fully-settled processor; the first samples must not jump to the target.
 auto changed=std::make_unique<Pedal>(),old=std::make_unique<Pedal>(),partitioned=std::make_unique<Pedal>();
 PedalSettings initial;initial.mode=1;initial.amount=.1f;initial.tone=.2f;
 changed->reset(48000,2,initial);old->reset(48000,2,initial);partitioned->reset(48000,2,initial);
 auto feed=[](Pedal& p,unsigned block,unsigned count,unsigned offset){
  std::vector<float> l(count),r(count);
  for(unsigned i=0;i<count;++i)l[i]=r[i]=.2f*std::sin(.11f*(i+offset));
  for(unsigned i=0;i<count;){unsigned n=std::min(block,count-i);float* planes[]={l.data()+i,r.data()+i};p.process(planes,2,n);i+=n;}
  if(l!=r)throw 7;return l;
 };
 feed(*changed,256,4800,0);feed(*old,256,4800,0);feed(*partitioned,1,4800,0);
 auto target=initial;target.amount=.9f;target.tone=.8f;changed->set(target);partitioned->set(target);
 const auto x=feed(*changed,257,960,4800),y=feed(*old,257,960,4800),z=feed(*partitioned,1,960,4800);
 double early=0,late=0;
 for(unsigned i=0;i<x.size();++i){if(x[i]!=z[i]||!std::isfinite(x[i]))return 6;if(i<16)early+=std::abs(x[i]-y[i]);if(i>=480&&i<496)late+=std::abs(x[i]-y[i]);}
 std::printf("PEDAL_CONTROL_RAMP early=%g late=%g\n",early,late);
 if(late<.001||early>late*.25)return 8;
 auto a=std::make_unique<Pedal>(),b=std::make_unique<Pedal>();PedalSettings s;s.mode=7;a->reset(48000,1,s);s.mode=8;b->reset(48000,1,s);
 double delta=0;
 for(unsigned i=0;i<48000;++i){float x=.3f*std::sin(.09*i)*(i%9600<4800),y=x;float* l=&x,*r=&y;a->process(&l,1,1);b->process(&r,1,1);delta+=std::abs(x-y);}
 std::printf("PEDAL_CORE 40 rate/mode combinations, auto/manual delta=%g\n",delta);
 return delta>1?0:4;
}
