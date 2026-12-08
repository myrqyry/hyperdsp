#include "framework/dsp/surround.hpp"
#include <array>
#include <cstdio>
#include <limits>
#include <numbers>
using namespace hyperdsp;
using Frame=std::array<float,8>;
static Frame step(Surround& e,Frame a,unsigned n){float* p[8];for(unsigned i=0;i<8;i++)p[i]=&a[i];e.process(p,n,1);return a;}
static bool near(double a,double b,double t=2e-6){return std::abs(a-b)<t;}
int main(){
 bool ok=true;double error=0;unsigned delays=0;
 for(unsigned rate:{44100u,48000u,96000u,192000u})for(unsigned n:{6u,8u}){
  SurroundSettings s;s.output_db=0;s.lfe=0;s.center=.7;s.spread=.35;
  Surround e;e.reset(rate,n,s);
  auto a=step(e,{1,-1},n);ok&=near(a[2],0)&&near(a[3],0)&&near(a[4],0);
  unsigned delay=unsigned(std::lround(rate*.015));
  for(unsigned i=1;i<=delay;++i){a=step(e,{},n);if(i<delay)ok&=near(a[4],0);else{ok&=near(a[4],s.spread*(n==8?.65:1));++delays;}}
  for(unsigned i=0;i<rate/10;++i){
   float l=.8f*std::sin(i*.0123),r=.7f*std::cos(i*.041);
   auto v=step(e,{l,r},n);auto fold=surround_fold(v,n);
   error=std::max({error,std::abs(double(fold[0]-l)),std::abs(double(fold[1]-r))});
  }
  e.reset(rate,n,s);auto common=step(e,{.4,.4},n);ok&=near(common[2],.28)&&near(common[4],0);
  s.mode=SurroundMode::Direct;e.reset(rate,n,s);Frame input={.1,.2,.3,.4,.5,.6,.7,.8};
  auto direct=step(e,input,n);ok&=direct==input;
  s.gain_db[2]=-6;e.set(s);for(unsigned j=0;j<rate/100+1;++j)direct=step(e,input,n);
  ok&=near(direct[2],.3*std::pow(10.,-.3))&&near(direct[4],.5);
  s.mode=SurroundMode::Immersive;s.pan_y=-1;s.pan_x=-1;s.gain_db={};e.reset(rate,n,s);
  for(unsigned j=0;j<=delay;++j)direct=step(e,{.4,.4},n);
  ok&=near(direct[0],0)&&near(direct[1],0)&&near(direct[2],0)&&direct[4]>.1&&near(direct[5],0);
  s={};s.output_db=0;s.lfe=1;e.reset(rate,n,s);
  auto rms=[&](float hz){e.reset(rate,n,s);double sum=0;for(unsigned i=0;i<rate/2;++i){float x=.4f*std::sin(2*std::numbers::pi*hz*i/rate);auto y=step(e,{x,x},n);if(i>=rate/4)sum+=y[3]*y[3];}return std::sqrt(sum/(rate/4));};
  double low=rms(40),high=rms(2000);ok&=low>.25&&high<low*.01;
  s.mode=SurroundMode::StereoSafe;s.output_db=0;s.lfe=.5;e.reset(rate,n,s);
  auto bad=step(e,{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()},n);
  for(unsigned i=0;i<n;++i)ok&=std::isfinite(bad[i]);
 }
 Surround e;SurroundSettings s;s.output_db=0;e.reset(48000,2,s);auto dry=step(e,{.2,.4,.7},2);ok&=dry==Frame{.2,.4,.7};
 e.reset(48000,6,s);float l=.2,r=.4;float* missing[]={&l,&r,nullptr,nullptr,nullptr,nullptr};e.process(missing,6,1);ok&=l==.2f&&r==.4f;
 // Updates preserve delayed history and produce the same result independent of packet boundaries.
 Surround a,b;a.reset(48000,8,s);b.reset(48000,8,s);std::array<std::array<float,1500>,8> x{},y{};
 for(unsigned i=0;i<1500;++i){x[0][i]=.8f*std::sin(i*.07);x[1][i]=.5f*std::cos(i*.09);}y=x;
 s.center=.2;s.spread=.8;s.output_db=-3;a.set(s);b.set(s);
 float* p[8];for(unsigned c=0;c<8;++c)p[c]=x[c].data();a.process(p,8,1500);
 for(unsigned i=0;i<1500;++i){for(unsigned c=0;c<8;++c)p[c]=&y[c][i];b.process(p,8,1);}
 unsigned mismatches=0,first_channel=0,first_sample=0;
 double partition_error=0;
 for(unsigned c=0;c<8;++c)for(unsigned i=0;i<1500;++i){
  if(x[c][i]!=y[c][i]){
   if(!mismatches){first_channel=c;first_sample=i;}
   ++mismatches;
   partition_error=std::max(partition_error,std::abs(double(x[c][i])-double(y[c][i])));
  }
 }
 if(mismatches)std::fprintf(stderr,"SURROUND_PARTITION mismatches=%u max_error=%.12g first_channel=%u first_sample=%u block=%a single=%a\n",
     mismatches,partition_error,first_channel,first_sample,double(x[first_channel][first_sample]),double(y[first_channel][first_sample]));
 ok&=x==y&&error<4e-7&&delays==8;
 std::printf("SURROUND_CORE_PASS=%d fold_max_error=%g exact_delays=%u partition=%d\n",ok,error,delays,x==y);return ok?0:1;
}
