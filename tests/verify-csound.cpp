#include "framework/dsp/csound_effect.hpp"
#include <array>
#include <cmath>
#include <cstdio>
using namespace hyperdsp;
static const char* script=R"csd(<Cabbage>
{"widgets":[{"type":"horizontalSlider","label":{"text":"Gain"},"channels":[{"id":"gain","range":{"min":0,"max":2,"defaultValue":0.5,"increment":0.01}}]}]}
</Cabbage>
<CsoundSynthesizer>
<CsOptions>
-n -d
</CsOptions>
<CsInstruments>
sr=48000
ksmps=32
nchnls=2
nchnls_i=2
0dbfs=1
instr 1
 kGain chnget "gain"
 aL,aR ins
 outs aL*kGain,aR*kGain
endin
</CsInstruments>
<CsScore>
i1 0 3600
</CsScore>
</CsoundSynthesizer>)csd";
int main(){
 auto e=CsoundEffect::compile(script,48000,2);
 if(e->controls().size()!=1||e->controls()[0].label!="Gain"||e->controls()[0].initial!=.5f||e->latency()!=32)return 1;
 std::array<float,777> l{},r{};l.fill(.4f);r.fill(-.2f);float* p[]={l.data(),r.data()};
 std::array<float,64> values{};values[0]=1.5f;
 e->process(p,2,17,values);float* q[]={l.data()+17,r.data()+17};e->process(q,2,760,values);
 for(unsigned i=0;i<777;++i)if(std::abs(l[i]-(i<32?0:.6f))>1e-6||std::abs(r[i]-(i<32?0:-.3f))>1e-6)return 2;
 // Native quantum stays fixed; the held ramp follows the host sample
 // clock and is heard one ksmps later. Test different rates/quanta.
 auto render=[](unsigned rate,unsigned quantum,unsigned partition){
    std::string code=script;
    code.replace(code.find("sr=48000"),8,"sr="+std::to_string(rate));
    code.replace(code.find("ksmps=32"),8,"ksmps="+std::to_string(quantum));
    auto f=CsoundEffect::compile(code,rate,2);
    if(f->latency()!=quantum)return std::vector<float>{};
    std::array<float,64> v{};v[0]=.5f;
    std::vector<float> l(2*quantum,.4f),r(2*quantum,-.2f);float* p[]={l.data(),r.data()};
    f->process(p,2,l.size(),v);
    if(std::abs(l.back()-.2f)>1e-6)return std::vector<float>{};
    const unsigned n=rate/100; l.assign(2*n+quantum,.4f);r.assign(l.size(),-.2f);v[0]=1.5f;
    for(unsigned i=0;i<l.size();){unsigned count=std::min(partition,unsigned(l.size())-i);float* q[]={l.data()+i,r.data()+i};f->process(q,2,count,v);i+=count;}
    double error=0;
    for(unsigned i=0;i<l.size();++i){
        const unsigned elapsed=i<quantum?0:(i-quantum)/quantum*quantum;
        const float expected=.4f*(.5f+std::min(1.f,float(elapsed)/n));
        error=std::max({error,double(std::abs(l[i]-expected)),double(std::abs(r[i]+.5f*expected))});
    }
    std::printf("CSOUND_RAMP rate=%u quantum=%u partition=%u error=%g\n",rate,quantum,partition,error);
    return error<1e-6?l:std::vector<float>{};
 };
 for(unsigned rate:{44100u,48000u,96000u})for(unsigned q:{1u,32u,256u}){
    auto a=render(rate,q,1),b=render(rate,q,73),c=render(rate,q,1024);
    if(a.empty()||a!=b||a!=c)return 5;
 }
 // A retarget midway through a buffered quantum must not rewrite
 // the control already latched for its first sample.
 auto mid=CsoundEffect::compile(script,48000,2);
 std::array<float,64> mv{};mv[0]=.5f;
 auto sample=[&]{float a=.4f,b=-.2f;float* q[]={&a,&b};mid->process(q,2,1,mv);return a;};
 for(unsigned i=0;i<64+13;++i)sample();
 mv[0]=1.5f;
 for(unsigned i=0;i<19+32;++i)if(std::abs(sample()-.2f)>1e-6)return 7;
 const float next=.4f*(.5f+19.f/480);
 if(std::abs(sample()-next)>1e-6)return 8;
 // Integral-grid controls must stay discrete at the native quantum.
 std::string discrete=script;
 discrete.replace(discrete.find("0.01"),4,"1");
 discrete.replace(discrete.find("0.5"),3,"0");
 auto d=CsoundEffect::compile(discrete,48000,2);
 std::array<float,64> v{};std::array<float,64> a{},b{};float* pp[]={a.data(),b.data()};
 a.fill(.4f);b.fill(-.2f);d->process(pp,2,64,v);
 a.fill(.4f);b.fill(-.2f);v[0]=1;d->process(pp,2,64,v);
 if(a[31]!=0||std::abs(a[32]-.4f)>1e-6||std::abs(b[32]+.2f)>1e-6)return 6;
 try{auto x=CsoundEffect::compile(script,44100,2);return 3;}catch(const std::exception&){}
 try{auto x=CsoundEffect::compile("invalid",48000,2);return 4;}catch(const std::exception&){}
 std::puts("CSOUND real processing, Cabbage metadata, partitioned host callbacks, latency, rejection passed");
}
