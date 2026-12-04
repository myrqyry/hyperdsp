#include "framework/dsp/time_effect.hpp"
#include "framework/dsp/color.hpp"
#include <chrono>
#include <cstdio>
using namespace hyperdsp;
int main(){
 constexpr unsigned N=480,blocks=5000;
 std::array<float,N> l{},r{},a{},b{};float* p[]={l.data(),r.data()};
 for(unsigned i=0;i<N;++i){a[i]=.2f*std::sin(.13*i);b[i]=-.3f*a[i];}
 auto bench=[&](const char* name,auto& e,auto update,bool changing){
  double total=0,sum=0;
  for(unsigned k=0;k<blocks;++k){l=a;r=b;if(changing)update(k);auto t=std::chrono::steady_clock::now();e.process(p,2,N);total+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count();sum+=l[k%N];}
  printf("%s mean_us=%.4f checksum=%.10f\n",name,total/blocks,sum);
 };
 for(bool changing:{false,true}){
 TimeSettings s;s.mode=TimeMode::Pitch;s.pitch=7;s.wet=1;
 TimeEffect e;e.reset(48000,2,s);bench(changing?"pitch_ramp":"pitch_steady",e,[&](unsigned k){s.pitch=k%2?7:-7;e.set(s);},changing);
 for(auto mode:{ColorMode::Saturation,ColorMode::DampedFold}){
 ColorSettings f;f.mode=mode;f.drive=18;Color c;c.reset(48000,f);
 bench(mode==ColorMode::Saturation?(changing?"saturation_ramp":"saturation_steady"):(changing?"fold_ramp":"fold_steady"),c,[&](unsigned k){f.drive=k%2?18:6;c.set(f);},changing);
 }
 }
}
