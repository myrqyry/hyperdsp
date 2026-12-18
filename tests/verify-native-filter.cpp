#include "framework/dsp/native_filter.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
using namespace hyperdsp;
constexpr unsigned sr=48000;
constexpr double pi=3.141592653589793;
static double response(FilterSettings s,double hz){
    auto engine=std::make_unique<NativeFilter>();engine->reset(sr,s);
    double sum=0,ref=0;
    for(unsigned i=0;i<sr;i++){
        float x=float(.2*std::sin(2*pi*hz*i/sr));
        float y=x;
        float* channels[]={&y};
        engine->process(channels,1,1);
        if(i>=sr/2){sum+=double(y)*y;ref+=double(x)*x;}
    }
    return std::sqrt(sum/ref);
}
int main(){
    FilterSettings s;
    s.frequency=1000;
    s.mode=FilterMode::LowPass;
    auto low=response(s,100), high=response(s,8000);
    s.stages=4;auto steep=response(s,8000);
    s.stages=1;s.mode=FilterMode::HighPass;
    auto hp_low=response(s,100),hp_high=response(s,8000);
    s.mode=FilterMode::BandPass;auto bp_center=response(s,1000),bp_low=response(s,100);
    s.mode=FilterMode::Notch;auto notch=response(s,1000);
    s.mode=FilterMode::Peak;s.gain_db=6;auto peak=response(s,1000);
    s.mode=FilterMode::LowShelf;auto ls_low=response(s,100),ls_high=response(s,8000);
    s.mode=FilterMode::HighShelf;auto hs_low=response(s,100),hs_high=response(s,8000);
    s.mode=FilterMode::Comb;s.comb_depth=1;auto comb_notch=response(s,1000),comb_pass=response(s,500);
    s.mode=FilterMode::AllPass;auto allpass=response(s,1000);
    bool ok=low>.98&&high<.025&&steep<high*.01&&hp_low<.02&&hp_high>.98&&
        bp_center>.98&&bp_center<1.02&&bp_low<.16&&notch<.002&&
        peak>1.97&&peak<2.02&&ls_low>1.95&&ls_high>.98&&ls_high<1.03&&
        hs_high>1.95&&hs_low>.98&&hs_low<1.03&&comb_notch<.002&&comb_pass>.98&&allpass>.98&&allpass<1.02;
    // Independent Wolfram reference: prewarped Butterworth responses at 48 kHz.
    const double stop_db[]={-37.7971208948659,-75.5927993349442,-113.389198822716,-151.185598430262};
    for(unsigned n=1;n<=4;++n){
        FilterSettings b;b.stages=n;b.frequency=1000;b.alignment=FilterAlignment::Butterworth;
        auto lp=response(b,1000),stop=response(b,8000);
        b.mode=FilterMode::HighPass;
        auto hp=response(b,1000),passband=response(b,8000);
        ok=ok&&std::abs(lp-std::sqrt(.5))<.0001&&std::abs(hp-std::sqrt(.5))<.0001&&
            std::abs(20*std::log10(stop)-stop_db[n-1])<.05&&passband>.999;
        // Fixed-Q alignment must not silently become a resonant cascade.
        b.q=12;b.target=ModTarget::Resonance;b.source=ModSource::Lfo;b.depth=1;
        ok=ok&&std::abs(response(b,1000)-std::sqrt(.5))<.0001;
        std::printf("BUTTERWORTH order=%u cutoff_lp=%g cutoff_hp=%g stop_db=%g\n",2*n,lp,hp,20*std::log10(stop));
    }
    FilterSettings old;old.stages=4;
    ok=ok&&std::abs(response(old,1000)-.25)<.0001;
    // Channel independence, finite bounded settings, live modulation.
    auto storage=std::make_unique<NativeFilter>();auto& f=*storage;s=FilterSettings{};s.mode=FilterMode::LowPass;s.frequency=1000;
    f.reset(sr,s);
    std::array<float,480> l{},r{};l[0]=1;
    float* ch[]={l.data(),r.data()};f.process(ch,2,l.size());
    for(float v:r)ok=ok&&v==0;
    for(float v:l)ok=ok&&std::isfinite(v);
    s.frequency=std::numeric_limits<float>::quiet_NaN();s.q=100000;s.gain_db=1000;
    s.source=ModSource::Lfo;s.target=ModTarget::Cutoff;s.depth=1;s.hz=20;
    f.set(s);
    for(unsigned block=0;block<100;++block){
        for(unsigned i=0;i<l.size();++i)l[i]=.2f*std::sin(float(i+block*l.size())*.21f);
        f.process(ch,2,l.size());
        for(float v:l)ok=ok&&std::isfinite(v)&&std::abs(v)<100.f;
    }
    s=FilterSettings{};s.mode=FilterMode::LowPass;s.frequency=200;s.source=ModSource::Envelope;s.target=ModTarget::Cutoff;s.depth=1;
    f.reset(sr,s);
    for(unsigned block=0;block<50;++block){l.fill(.8f);f.process(ch,2,l.size());}
    auto opened=f.current_frequency();
    for(unsigned block=0;block<100;++block){l.fill(0);f.process(ch,2,l.size());}
    auto closed=f.current_frequency();
    ok=ok&&opened>1000&&closed<250;
    // Every external source ID must reach the standalone DSP, not just the graph.
    bool parity=true;
    for(int id=11;id<=20;++id){
        FilterSettings external;external.mode=FilterMode::AllPass;external.source=ModSource(id);
        external.target=ModTarget::Output;external.depth=1;external.attack_ms=1;external.release_ms=10;
        f.reset(sr,external);f.external_values({.5f,0,0,0});
        auto rms=[&]{
            double sum=0;
            for(unsigned block=0;block<20;++block){
                for(unsigned j=0;j<l.size();++j)l[j]=.2f*std::sin(2*pi*j/48);
                f.process(ch,2,l.size());
                if(block==19)for(float v:l)sum+=double(v)*v;
            }
            return std::sqrt(sum/l.size());
        };
        auto active=rms();f.external_values({});auto expired=rms();
        parity=parity&&std::abs(active-.3/std::sqrt(2.))<.001&&std::abs(expired-.2/std::sqrt(2.))<.001;
    }
    std::printf("NATIVE_EXTERNAL_PARITY=%d\n",parity);ok=ok&&parity;
    // A topology reset must not expose stale comb taps before the new
    // ring history reaches them, including fractional interpolation.
    s=FilterSettings{};s.mode=FilterMode::Comb;s.frequency=1000;s.comb_depth=1;f.reset(sr,s);
    for(unsigned j=0;j<17000;++j){float x=.8f;float* p[]={&x};f.process(p,1,1);}
    s.mode=FilterMode::Bypass;f.set(s);s.mode=FilterMode::Comb;f.set(s);
    bool comb_reset=true;
    for(unsigned j=0;j<100;++j){float x=j==0?1:0;float* p[]={&x};f.process(p,1,1);
        float expected=j==0?.5f:j==48?-.5f:0;comb_reset=comb_reset&&std::abs(x-expected)<.00001f;}
    ok=ok&&comb_reset;std::printf("COMB_RESET_PASS=%d\n",comb_reset);
    // Control-rate decimation: during an active SVF cutoff ramp, cutoff updates
    // on the 16-sample quantum while settling cleanly at the target, and mode
    // changes take effect immediately on sample 0.
    s=FilterSettings{};s.mode=FilterMode::LowPass;s.frequency=200;f.reset(sr,s);
    s.frequency=4000;f.set(s);
    bool decimated=true;
    float first_q=0;
    for(unsigned j=0;j<16;++j){
        float x=j==0?.5f:0.f;float* p[]={&x};f.process(p,1,1);
        decimated=decimated&&std::isfinite(x);
        if(j==0)first_q=f.current_frequency();
        else decimated=decimated&&f.current_frequency()==first_q;
    }
    float next_q=0;
    for(unsigned j=0;j<16;++j){
        float x=0.f;float* p[]={&x};f.process(p,1,1);
        if(j==0)next_q=f.current_frequency();
        else decimated=decimated&&f.current_frequency()==next_q;
    }
    decimated=decimated&&next_q>first_q;
    for(unsigned j=0;j<600;++j){float x=0.f;float* p[]={&x};f.process(p,1,1);}
    decimated=decimated&&std::abs(f.current_frequency()-4000.f)<1.f;
    // Discrete mode switch updates immediately even mid-quantum.
    s.mode=FilterMode::HighPass;s.frequency=100;f.set(s);
    {float x=1.f;float* p[]={&x};f.process(p,1,1);decimated=decimated&&std::isfinite(x)&&f.current_frequency()<4000.f&&f.current_frequency()>3800.f;}
    ok=ok&&decimated;std::printf("SVF_DECIMATION_PASS=%d\n",decimated);
    std::printf("NATIVE_FILTER low=%g high=%g steep=%g hp=%g,%g bp=%g,%g notch=%g peak=%g shelves=%g,%g,%g,%g comb=%g,%g allpass=%g envelope=%g,%g pass=%d\n",low,high,steep,hp_low,hp_high,bp_center,bp_low,notch,peak,ls_low,ls_high,hs_low,hs_high,comb_notch,comb_pass,allpass,opened,closed,ok);
    return ok?0:1;
}
