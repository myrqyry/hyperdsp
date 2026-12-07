#include "framework/dsp/bass_instrument.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace hyperdsp;
static std::vector<float> render(Instrument& s,unsigned n,unsigned block){
    std::vector<float> l(n),r(n);
    for(unsigned i=0;i<n;){unsigned k=std::min(n-i,block);if(!s.render(l.data()+i,r.data()+i,k))throw 1;i+=k;}
    for(unsigned i=0;i<n;++i)if(!std::isfinite(l[i])||std::abs(l[i])>1||l[i]!=r[i])throw 2;
    return l;
}
static double rms(const std::vector<float>& x,unsigned start=0){double e=0;for(unsigned i=start;i<x.size();++i)e+=double(x[i])*x[i];return std::sqrt(e/(x.size()-start));}
static double amplitude(const std::vector<float>& x,unsigned rate,double f){
    double a=0,b=0;unsigned start=x.size()/2;
    for(unsigned i=start;i<x.size();++i){double phase=6.283185307179586*f*i/rate;a+=x[i]*std::cos(phase);b+=x[i]*std::sin(phase);}
    return std::hypot(a,b)/(x.size()-start);
}
int main(){
    for(unsigned rate:{8000u,44100u,48000u,96000u})for(unsigned p=0;p<bass_presets.size();++p){
        BassInstrument a(rate,.6f,p),b(rate,.6f,0);
        if(!b.midi({0xc0,p,0}))return 3;
        a.midi({0x90,45,110});b.midi({0x90,45,110});
        auto x=render(a,rate/2,317),y=render(b,rate/2,1);
        if(x!=y||rms(x)<.001)return 4;
        a.midi({0xb0,64,127});a.midi({0x80,45,0});
        if(rms(render(a,rate/4,317))<.001)return 5;
        a.midi({0xb0,64,0});
        if(rms(render(a,rate,317),rate*3/4)>.0001)return 6;
        a.midi({0x90,45,100});render(a,rate/10,317);a.panic();
        if(rms(render(a,rate/10,317))!=0)return 7;
    }
    // Distinct program recipes; equal overall loudness is not equivalence.
    std::array<std::vector<float>,bass_presets.size()> bank;
    for(unsigned p=0;p<bank.size();++p){
        BassInstrument voice(48000,.6f,p);
        voice.midi({0x90,45,110});bank[p]=render(voice,24000,317);
        for(unsigned q=0;q<p;++q){
            double d=0;for(unsigned j=0;j<bank[p].size();++j){double v=bank[p][j]-bank[q][j];d+=v*v;}
            if(std::sqrt(d/bank[p].size())<.001)return 15;
        }
    }
    BassSettings edit;edit.tone=0;edit.drive=.9;
    BassInstrument modified(48000,.6f,0,edit);
    modified.midi({0x90,45,110});auto changed=render(modified,24000,317);
    double delta=0;for(unsigned j=0;j<changed.size();++j)delta+=std::abs(changed[j]-bank[0][j]);
    if(delta/changed.size()<.001)return 16;
    BassInstrument cross(48000,.6f);
    cross.midi({0x90,45,100});cross.midi({0x91,57,100});
    cross.midi({0xb0,120,0}); // unrelated channel must not kill the current note
    if(rms(render(cross,24000,317))<.001)return 17;
    cross.midi({0xb1,120,0});if(rms(render(cross,4800,317))!=0)return 18;
    BassInstrument a(48000,.6f,0);
    a.midi({0x90,45,100});
    auto x=render(a,48000,317);
    if(amplitude(x,48000,55)<.002||amplitude(x,48000,110)<.002)return 8;
    a.midi({0x90,57,100});auto y=render(a,48000,317);
    if(amplitude(y,48000,55)>amplitude(y,48000,220)*.1)return 9;
    a.midi({0x80,57,0});auto z=render(a,48000,317);
    if(amplitude(z,48000,55)<.002)return 10;
    a.midi({0xe0,127,127});auto bend=render(a,48000,317);
    if(amplitude(bend,48000,55*std::exp2(2./12))<.002)return 11;
    a.midi({0xb0,7,0});if(rms(render(a,48000,317),24000)!=0)return 12;
    a.midi({0xb0,7,127});if(rms(render(a,48000,317))<.001)return 13;
    a.midi({0xb0,120,0});if(rms(render(a,48000,317))!=0)return 14;
    std::printf("BASS_CORE %zu presets x 4 rates, last-note priority, sustain, bend, panic\n",bass_presets.size());
}
