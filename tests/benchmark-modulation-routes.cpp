#include "framework/dsp/modulation_matrix.hpp"
#include <chrono>
#include <cstdio>
using namespace hyperdsp;
int main(){
 constexpr unsigned frames=480,blocks=5000;
 std::array<std::array<float,8>,frames> audio{};
 for(unsigned i=0;i<frames;++i)for(unsigned c=0;c<8;++c)audio[i][c]=.8f*std::sin(.13*i+.27*c);
 for(unsigned channels:{2u,8u})for(unsigned routes:{1u,2u,4u}){
  ModulationMatrix m;
  for(unsigned i=0;i<routes;++i)m.configure(i,48000,{2,int(i),0,1,.7,10.+i*7,100.+i*13,0},true);
  double checksum=0;auto start=std::chrono::steady_clock::now();
  for(unsigned k=0;k<blocks;++k)for(unsigned j=0;j<frames;++j)checksum+=m.next(audio[j].data(),channels).sum(j%routes);
  printf("peak_%u_%u mean_us=%.4f checksum=%.10f\n",channels,routes,std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/blocks,checksum);
 }
 for(unsigned routes:{1u,4u}){
  ModulationMatrix m;
  for(unsigned i=0;i<routes;++i)m.configure(i,48000,{1,int(i),0,.73+i*.31,.7,10,100,0},true);
  double checksum=0;auto start=std::chrono::steady_clock::now();
  for(unsigned k=0;k<blocks;++k)for(unsigned j=0;j<frames;++j)checksum+=m.next(nullptr,0).sum(j%routes);
  printf("lfo_%u mean_us=%.4f checksum=%.10f\n",routes,std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/blocks,checksum);
 }
}
