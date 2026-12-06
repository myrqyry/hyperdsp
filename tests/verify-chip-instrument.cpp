#include "framework/dsp/chip_instrument.hpp"
#include <vector>
#include <cstdio>
#include <cmath>
using namespace hyperdsp;
static std::vector<float> render(ChipInstrument& s,unsigned n,unsigned block){
    std::vector<float> l(n),r(n);
    for(unsigned i=0;i<n;){auto k=std::min(block,n-i);if(!s.render(l.data()+i,r.data()+i,k))throw 1;i+=k;}
    for(float v:l)if(!std::isfinite(v)||std::abs(v)>1.1)throw 2;
    return l;
}
static double rms(const std::vector<float>& a,unsigned start=0){double e=0;for(unsigned i=start;i<a.size();++i)e+=a[i]*a[i];return std::sqrt(e/(a.size()-start));}
static double pitch(const std::vector<float>& a,unsigned rate){unsigned start=rate/4,cross=0;for(unsigned i=start+1;i<a.size();++i)if(a[i-1]<=0&&a[i]>0)++cross;return double(cross)*rate/(a.size()-start-1);}
int main(){
    for(auto chip:{ChipKind::YM2612,ChipKind::YM2151,ChipKind::OPL3}){
        ChipInstrument a(chip,48000,.6f,0),b(chip,48000,.6f,0);
        if(!a.midi({0x90,69,110})||!b.midi({0x90,69,110}))return 1;
        auto x=render(a,48000,317),y=render(b,48000,1);
        auto f=pitch(x,48000);
        std::printf("CHIP %u native=%u voices=%u sine_rms=%g pitch=%g exact=%d\n",unsigned(chip),a.native_rate(),a.polyphony(),rms(x,12000),f,x==y);
        if(x!=y||rms(x,12000)<.005||std::abs(f-440)>4)return 2;
        a.midi({0xe0,127,127});auto bent=render(a,48000,480);if(std::abs(pitch(bent,48000)-493.88)>5)return 3;
        a.midi({0xe0,0,64});a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,480),12000)<.005)return 4;
        a.midi({0xb0,64,0});a.panic();
        if(rms(render(a,48000,480),24000)>.0001)return 5;
        a.midi({0xc0,2,0});a.midi({0x90,69,110});auto bell=render(a,48000,317);
        if(rms(bell)<.003||bell==x)return 6;
        // Repeated note-on must re-trigger the hardware phase/envelope,
        // not just leave key-on asserted across both register writes.
        ChipInstrument repeated(chip,48000,.6f,0), fresh(chip,48000,.6f,0);
        repeated.midi({0x90,69,110});render(repeated,12233,317);
        repeated.midi({0x90,69,110});fresh.midi({0x90,69,110});
        auto retrigger=render(repeated,4800,317),initial=render(fresh,4800,317);
        double xy=0,xx=0,yy=0;
        for(unsigned i=2400;i<4800;++i){xy+=retrigger[i]*initial[i];xx+=retrigger[i]*retrigger[i];yy+=initial[i]*initial[i];}
        double correlation=xy/std::sqrt(xx*yy);
        std::printf("CHIP_RETRIGGER %u correlation=%g\n",unsigned(chip),correlation);
        if(correlation<.97)return 10;
        a.panic();a.midi({0xc0,0,0});
        for(unsigned i=0;i<a.polyphony()+2;++i)a.midi({0x90,48+i,100});
        if(rms(render(a,24000,480),6000)<.005)return 7;
        a.panic();if(rms(render(a,48000,480),24000)>.0001)return 8;
        for(unsigned rate:{44100u,96000u}){ChipInstrument c(chip,rate,.6f,0);c.midi({0x90,69,110});auto z=render(c,rate,257);if(std::abs(pitch(z,rate)-440)>4)return 9;}
    }
}
