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
 try{auto x=CsoundEffect::compile(script,44100,2);return 3;}catch(const std::exception&){}
 try{auto x=CsoundEffect::compile("invalid",48000,2);return 4;}catch(const std::exception&){}
 std::puts("CSOUND real processing, Cabbage metadata, partitioned host callbacks, latency, rejection passed");
}
