#include "framework/dsp/neural.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>
using namespace hyperdsp;
int main(){
 for(unsigned m=1;m<=3;m++){
  NeuralSettings s;s.mode=m;Neural a,b;a.reset(48000,2,s);b.reset(48000,2,s);
  std::array<float,1024> l{},r{},x{},y{};
  for(unsigned i=0;i<l.size();i++){l[i]=x[i]=.45f*std::sin(i*.041f);r[i]=y[i]=.13f*std::cos(i*.071f);}
  float* p[]={l.data(),r.data()};a.process(p,2,l.size());
  for(unsigned i=0;i<x.size();i++){float* q[]={x.data()+i,y.data()+i};b.process(q,2,1);}
  if(l!=x||r!=y||l==r)return 1;
  for(float z:l)if(!std::isfinite(z))return 2;
  s.wet=0;a.set(s);l.fill(.125f);r.fill(-.25f);a.process(p,2,l.size());
  if(l.back()!=.125f||r.back()!=-.25f)return 3;
  a.reset(44100,2,s);s.wet=1;a.set(s);l.fill(.125f);r.fill(-.25f);a.process(p,2,l.size());
  if(l.front()!=.125f||r.front()!=-.25f)return 4;
 }
 std::istringstream bad("HNN1 gru 48000 999 1");try{auto m=read_neural_model(bad);return 5;}catch(const std::exception&){}
 puts("NEURAL core PASS");
}
