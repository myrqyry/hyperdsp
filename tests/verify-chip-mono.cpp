#include "framework/dsp/chip_instrument.hpp"
#include <vector>
#include <cstdio>
#include <cmath>
using namespace hyperdsp;
static std::vector<float> render(ChipInstrument& s,unsigned n=12000,unsigned block=317){
    std::vector<float> l(n),r(n);
    for(unsigned i=0;i<n;){unsigned k=std::min(n-i,block);if(!s.render(l.data()+i,r.data()+i,k))throw 1;i+=k;}
    for(float v:l)if(!std::isfinite(v)||std::abs(v)>1)throw 2;
    return l;
}
static double rms(const std::vector<float>& x,unsigned from=0){double e=0;for(unsigned i=from;i<x.size();++i)e+=x[i]*x[i];return std::sqrt(e/(x.size()-from));}
int main(){
    for(unsigned i=0;i<chip_count;++i){
        auto k=ChipKind(i);
        ChipInstrument a(k,48000,.6f,0,{},true),b(k,48000,.6f,0,{},true);
        ChipInstrument poly(k,48000,.6f);
        if(a.polyphony()!=1||poly.polyphony()<2)return 3;
        auto pair=[&](MidiMessage ma,MidiMessage mb){a.midi(ma);b.midi(mb);};
        auto eq=[&](){auto x=render(a),y=render(b,12000,1);return x==y&&rms(x)>.001;};
        pair({0x90,60,100},{0x90,60,100});if(!eq())return 4;
        // The new note replaces the old one, not a second sounding voice.
        a.midi({0x90,72,110});b.midi({0x80,60,0});b.midi({0x90,72,110});
        if(!eq()){std::printf("MONO replace chip=%u\n",i);return 5;}
        // Releasing the newest note restores the previous held note.
        a.midi({0x80,72,0});b.midi({0x80,72,0});b.midi({0x90,60,100});
        if(!eq()){std::printf("MONO restore chip=%u\n",i);return 6;}
        // Sustain defers release; pedal-up restores older held note.
        pair({0x90,67,100},{0x90,67,100});if(!eq())return 7;
        pair({0xb0,64,127},{0xb0,64,127});a.midi({0x80,67,0});
        if(!eq())return 8;
        a.midi({0xb0,64,0});b.midi({0xb0,64,0});b.midi({0x80,67,0});
        if(!eq())return 9;
        // A new channel's note also preempts the current one. Clearing
        // only the older channel must not kill the current note.
        pair({0x91,69,110},{0x91,69,110});if(!eq())return 10;
        a.midi({0xb0,120,0});b.midi({0xb0,120,0});if(!eq())return 11;
        pair({0xb1,120,0},{0xb1,120,0});if(rms(render(a,24000),12000)>.001||rms(render(b,24000,1),12000)>.001)return 12;
        // Channel 10 retains native percussion behavior, but replaces
        // the single pitched voice. Restore the pitched note afterwards.
        a.panic();b.panic();
        pair({0x90,60,100},{0x90,60,100});if(!eq())return 13;
        a.midi({0x99,45,110});b.midi({0x80,60,0});b.midi({0x99,45,110});
        if(!eq()){std::printf("MONO percussion chip=%u\n",i);return 14;}
        a.midi({0x89,45,0});b.midi({0x89,45,0});b.midi({0x90,60,100});
        if(!eq())return 15;
        a.panic();if(rms(render(a,24000),12000)>.001)return 16;
        std::printf("CHIP_MONO %u pass\n",i);
    }
}
