#include "framework/dsp/time_effect.hpp"
#include <dlfcn.h>
#include <cstdio>
#include <chrono>
#include <array>
#include <cstdint>
using namespace hyperdsp;
int main(){
 auto begin=(void(*)())dlsym(RTLD_DEFAULT,"hyperdsp_bench_alloc_begin");
 auto end=(void(*)(uint64_t*,uint64_t*))dlsym(RTLD_DEFAULT,"hyperdsp_bench_alloc_end");
 if(!begin||!end)return 2;
 bool ok=true;
 for(unsigned channels:{2u,8u})for(unsigned policy:{1u,2u}){
  TimeSettings s;s.mode=TimeMode::PingPong;s.retime_mode=policy;s.feedback=.85;s.wet=.5;s.delay_ms=5;
  TimeEffect e;e.reset(48000,channels,s);
  std::array<std::array<float,480>,8> audio{};std::array<float*,8> p{};
  for(unsigned c=0;c<channels;++c)p[c]=audio[c].data();
  uint64_t a=0,r=0;double us=0;
  for(unsigned block=0;block<2000;++block){
   for(unsigned c=0;c<channels;++c)for(unsigned j=0;j<480;++j)audio[c][j]=.1f*std::sin(.073*(block*480+j+c));
   s.delay_ms=block%2?17:5;
   begin();const auto t=std::chrono::steady_clock::now();
   e.set(s);e.process(p.data(),channels,480);
   us+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count();
   uint64_t x=0,y=0;end(&x,&y);a+=x;r+=y;
  }
  std::printf("RETIME_AUDIT channels=%u mode=%u mean_block_us=%.3f alloc=%llu free=%llu\n",channels,policy,us/2000,(unsigned long long)a,(unsigned long long)r);
  ok&=!a&&!r;
 }
 return ok?0:1;
}
