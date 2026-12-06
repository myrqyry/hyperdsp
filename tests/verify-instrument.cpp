#include "framework/dsp/fluidsynth_instrument.hpp"
#include <array>
#include <cmath>
#include <cstdio>
using namespace hyperdsp;
static double energy(Instrument& synth,unsigned blocks){
    std::array<float,480> l{},r{};double sum=0;
    for(unsigned b=0;b<blocks;++b){
        if(!synth.render(l.data(),r.data(),l.size()))throw 1;
        for(unsigned i=0;i<l.size();++i){if(!std::isfinite(l[i])||!std::isfinite(r[i]))throw 2;sum+=l[i]*l[i]+r[i]*r[i];}
    }
    return sum;
}
int main(int argc,char**argv){
    if(argc!=2)return 1;
    try {
        FluidInstrument synth(argv[1],48000,.3f);
        if(synth.midi({0x90,128,90})||synth.midi({0xf0,0,0}))return 2;
        if(!synth.midi({0xc0,0,0})||!synth.midi({0x90,60,100}))return 3;
        const auto piano=energy(synth,50);
        if(!synth.midi({0x80,60,0}))return 4;
        synth.panic();const auto tail=energy(synth,100);
        const auto silence=energy(synth,10);
        if(!synth.midi({0xc0,80,0})||!synth.midi({0x90,60,100}))return 5;
        const auto lead=energy(synth,50);
        if(!synth.midi({0x90,60,0}))return 6;
        synth.panic();energy(synth,100);
        if(!synth.midi({0x99,36,100}))return 7;
        const auto drum=energy(synth,30);
        MidiQueue q;
        for(unsigned i=0;i<MidiQueue::capacity;++i)if(!q.push({0x90,60,90}))return 8;
        if(q.push({0x80,60,0})||!q.take_panic()||q.size()!=0)return 9;
        if(!q.push({0x90,64,90}))return 10;
        MidiMessage message{};if(!q.pop(message)||message.data1!=64||q.pop(message))return 11;
        std::printf("INSTRUMENT piano=%g lead=%g drum=%g tail=%g silence=%g\n",piano,lead,drum,tail,silence);
        if(piano<1||lead<1||drum<.1||silence>1e-6||std::abs(piano-lead)<.1)return 12;
        bool missing=false;try{FluidInstrument invalid("/does-not-exist.sf2",48000,.3f);}catch(const std::exception&){missing=true;}
        if(!missing)return 13;
    }catch(...){return 14;}
}
