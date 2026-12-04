#include "framework/dsp/modulation.hpp"
#include "framework/dsp/reactive_source.hpp"
#include <cmath>
#include <cstdio>
int main(){
    using namespace hyperdsp;
    auto near=[](float a,float b){return std::abs(a-b)<.0001f;};
    MixModulator mod;
    mod.reset(48000,MixSettings::from(0,0,0));
    mod.set(MixSettings::from(1,0,0),{});
    bool ok=mod.next().wet>0 && mod.next().wet<.01f;
    for(int i=2;i<480;i++)mod.next();
    ok=ok&&near(mod.next().wet,1.f);
    // A single phase feeds all channels; a 1 Hz sine reaches its peak at 1/4 s.
    mod.reset(48000,MixSettings::from(.5,0,0),{1,1.,.5});
    ok=ok&&near(mod.next().wet,.5f);
    for(int i=1;i<12000;i++)mod.next();
    ok=ok&&near(mod.next().wet,1.f);
    for(int i=12001;i<36000;i++)mod.next();
    ok=ok&&near(mod.next().wet,0.f);
    mod.reset(48000,MixSettings::from(1,0,0),{2,1.,.5});
    for(int i=0;i<12000;i++)mod.next();
    ok=ok&&near(mod.next().output_gain,1.5f);
    // Changing the target must fade out the previous destination.
    mod.set(MixSettings::from(1,0,0),{});
    ok=ok&&mod.next().output_gain>1.f;
    for(int i=0;i<480;i++)mod.next();
    ok=ok&&near(mod.next().output_gain,1.f);
    // Derived values use the exact same calculation as the uncached path,
    // including each ramp step, retarget, idle and explicit invalidation.
    DerivedScalar cache;
    LinearRamp ramp;ramp.reset(-12);
    unsigned calls=0;
    auto transform=[&](float db){++calls;return std::pow(10.f,db/20.f);};
    auto check=[&]{
        const float v=ramp.next();
        return cache.get(v,transform)==std::pow(10.f,v/20.f);
    };
    for(int i=0;i<64;++i)ok&=check();
    ok&=calls==1;
    ramp.set(12,16);
    for(int i=0;i<16;++i)ok&=check();
    ok&=calls==17;
    for(int i=0;i<64;++i)ok&=check();
    ok&=calls==17;
    ramp.set(-3,8);
    for(int i=0;i<3;++i)ok&=check();
    ramp.set(6,8);
    for(int i=0;i<8;++i)ok&=check();
    ok&=calls==28;
    cache.invalidate();ok&=check();ok&=calls==29;
    // Independent analytic reference on dense cycles, including quadrant,
    // wrap and stereo phase-offset boundaries.
    double peak=0,cos_peak=0;
    for(unsigned i=0;i<=200000;++i){
        const double phase=1.5*i/200000.;
        peak=std::max(peak,std::abs(double(sine_cycle(phase))-std::sin(2*std::numbers::pi*phase)));
        cos_peak=std::max(cos_peak,std::abs(double(cosine_cycle(phase))-std::cos(2*std::numbers::pi*phase)));
    }
    bool oscillator=peak<5e-6&&cos_peak<5e-6&&sine_cycle(0)==0&&sine_cycle(.25)==1&&
        sine_cycle(.5)==0&&sine_cycle(.75)==-1&&sine_cycle(1)==0&&cosine_cycle(0)==1;
    // Rate changes preserve the accumulated phase, not a rounded
    // fixed-point frequency or a restarted cycle.
    ReactiveSource source;
    for(unsigned rate:{8000u,44100u,48000u,96000u,192000u}){
        source=ReactiveSource{};
        double phase=0;
        for(unsigned i=0;i<rate/2;++i){
            const double hz=i<rate/4?.73:19.71;
            if(i==0||i==rate/4)source.configure(rate,1,0,hz,10,100,0);
            const float actual=source.next(nullptr,0);
            oscillator&=std::abs(actual-std::sin(2*std::numbers::pi*phase))<5e-6;
            phase+=double(float(hz))/rate;phase-=std::floor(phase);
        }
    }
    std::printf("OSCILLATOR_REFERENCE max_sin=%g max_cos=%g pass=%d\n",peak,cos_peak,oscillator);
    ok&=oscillator;
    // Preserve double precision in pitch increments; a float cache
    // would cause accumulated phase error over long renders.
    DerivedScalarOf<double> precise;
    unsigned evaluations=0;
    auto ratio=[&](float p){++evaluations;return std::exp2(double(p)/12.);};
    for(float p:{7.f,7.f,-7.f,-7.f,0.f,0.f,0.03125f,0.03125f}){
        ok&=precise.get(p,ratio)==std::exp2(double(p)/12.);
    }
    ok&=evaluations==4;
    precise.invalidate();ok&=precise.get(0.03125f,ratio)==std::exp2(double(0.03125f)/12.)&&evaluations==5;
    std::printf("MODULATION_CORE_PASS=%d\n",ok);
    return ok?0:1;
}
