#include "framework/dsp/retro_space.hpp"
#include <array>
#include <vector>
#include <cstdio>
#include <cmath>
#include <memory>
using namespace hyperdsp;
static std::vector<float> render(unsigned rate,unsigned chunk,RetroSpaceSettings s,bool tone=false,float hz=1000){
    auto f=std::make_unique<RetroSpace>();f->reset(rate,2,s);
    const unsigned n=rate*2;
    std::vector<float> l(n),r(n);
    for(unsigned i=0;i<n;++i){l[i]=tone?.1f*std::sin(6.283185307179586*hz*i/rate):i==0?.25f:0;r[i]=l[i];}
    for(unsigned i=0;i<n;){unsigned k=std::min(chunk,n-i);float* p[]={l.data()+i,r.data()+i};f->process(p,2,k);i+=k;}
    for(unsigned i=0;i<n;++i)if(!std::isfinite(l[i])||!std::isfinite(r[i]))throw 1;
    l.insert(l.end(),r.begin(),r.end());return l;
}
int main(){
    RetroSpaceSettings s;s.mix=1;s.chorus_send=0;s.reverb_send=1;s.character=7;s.reverb_time=64;s.reverb_feedback=0;
    auto reference=render(32000,127,s);
    EmuSCEffectsProbe::EffectSettings native;
    native.set(EmuSCEffectsProbe::PatchParam::ReverbCharacter,7);
    native.set(EmuSCEffectsProbe::PatchParam::ReverbTime,64);
    native.set(EmuSCEffectsProbe::PatchParam::ReverbDelayFeedback,0);
    auto reverb=std::make_unique<EmuSCEffectsProbe::Reverb>(&native);reverb->update();
    for(unsigned i=0;i<64000;++i){float out[2]{};reverb->process_sample(i==0?.25f:0,out);if(reference[i]!=out[0]||reference[i+64000]!=out[1])return 1;}
    for(unsigned rate:{8000u,32000u,44100u,48000u,96000u,192000u}){
        auto a=render(rate,1,s),b=render(rate,317,s);
        if(a!=b)return 2;
        auto f=std::make_unique<RetroSpace>();auto dry=s;dry.mix=0;f->reset(rate,2,dry);
        std::vector<float> l(512),r(512);l[0]=.25;r[0]=-.125;
        float* p[]={l.data(),r.data()};f->process(p,2,512);
        const auto latency=f->latency();
        for(unsigned i=0;i<512;++i)if(l[i]!=(i==latency?.25f:0)||r[i]!=(i==latency?-.125f:0))return 3;
        auto peak=std::max_element(a.begin(),a.begin()+2*rate,[](float x,float y){return std::abs(x)<std::abs(y);});
        const double ms=1000.*(peak-a.begin())/rate-1000.*latency/rate;
        if(std::abs(ms-112.4375)>2)return 4;
        std::printf("RETRO_SPACE rate=%u dry_latency=%u wet_peak_ms=%g partition_exact=1\n",rate,latency,ms);
    }
    // Dry output trim and input trim are sample-clocked at the host rate;
    // the latter follows the existing latency-aligned dry signal.
    for(unsigned rate:{32000u,48000u,96000u}){
        auto render_ramp=[&](unsigned block,bool input){
            auto f=std::make_unique<RetroSpace>();auto setting=s;setting.mix=0;f->reset(rate,2,setting);
            const unsigned n=rate/100,latency=f->latency();
            std::vector<float> l(2*n+latency,.4f),r(l.size(),.2f);
            float* p[]={l.data(),r.data()};f->process(p,2,l.size());
            std::fill(l.begin(),l.end(),.4f);std::fill(r.begin(),r.end(),.2f);
            if(input)setting.input_db=-12.041199826559248f;else setting.output_db=-12.041199826559248f;
            f->set(setting);
            for(unsigned i=0;i<l.size();){unsigned count=std::min(block,unsigned(l.size())-i);float* q[]={l.data()+i,r.data()+i};f->set(setting);f->process(q,2,count);i+=count;}
            double error=0;
            for(unsigned i=0;i<l.size();++i){
                const float progress=std::clamp(float(int(i)+1-int(input?latency:0))/n,0.f,1.f);
                const float expected=.4f*(1-.75f*progress);
                error=std::max({error,double(std::abs(l[i]-expected)),double(std::abs(r[i]-.5f*expected))});
            }
            return std::pair{std::move(l),error};
        };
        for(bool input:{false,true}){
            const auto a=render_ramp(1,input),b=render_ramp(317,input);
            std::printf("RETRO_SPACE_RAMP rate=%u input=%d error=%g/%g\n",rate,input,a.second,b.second);
            if(a.second>1e-5||b.second>1e-5||a.first!=b.first)return 12;
        }
    }
    // Native send ramps are equivalent to feeding the original hardware
    // the same sample-clocked input envelope (test chorus and reverb independently).
    for(bool chorus:{false,true}){
        auto a=std::make_unique<RetroSpace>(),b=std::make_unique<RetroSpace>();
        auto setting=s;setting.mix=1;setting.chorus_send=setting.reverb_send=0;
        a->reset(32000,2,setting);
        if(chorus)setting.chorus_send=1;else setting.reverb_send=1;
        b->reset(32000,2,setting);a->set(setting);
        double error=0,energy=0;
        for(unsigned i=0;i<16000;++i){
            float l=.25f*std::sin(.07f*i),r=l;
            float x=l*std::min(1.f,float(i+1)/320),y=x;
            float* p[]={&l,&r},*q[]={&x,&y};a->process(p,2,1);b->process(q,2,1);
            error=std::max({error,double(std::abs(l-x)),double(std::abs(r-y))});energy+=x*x+y*y;
        }
        std::printf("RETRO_SPACE_SEND chorus=%d error=%g energy=%g\n",chorus,error,energy);
        if(energy<.001||error>1e-5)return 13;
    }
    // Native mono input produces the average of the stereo wet returns.
    auto mono=std::make_unique<RetroSpace>();mono->reset(32000,1,s);
    std::vector<float> m(64000);m[0]=.25f;float* mp[]={m.data()};mono->process(mp,1,m.size());
    for(unsigned i=0;i<m.size();++i)if(m[i]!=.5f*(reference[i]+reference[i+64000]))return 6;
    // Opposed stereo input cancels the mono hardware sends.
    auto opposed=std::make_unique<RetroSpace>();opposed->reset(48000,2,s);
    std::array<float,512> l{},r{};l.fill(.25f);r.fill(-.25f);float* pp[]={l.data(),r.data()};
    opposed->process(pp,2,l.size());
    for(unsigned i=0;i<l.size();++i)if(l[i]!=0||r[i]!=0)return 7;
    // Exercise high feedback, time, modulation depth and rate across every
    // character, then verify finite silence/decay after discontinuous edits.
    auto stress=std::make_unique<RetroSpace>();RetroSpaceSettings extreme;
    extreme.mix=1;extreme.chorus_send=extreme.reverb_send=1;
    extreme.chorus_rate=extreme.chorus_depth=extreme.chorus_delay=extreme.chorus_feedback=extreme.chorus_to_reverb=127;
    extreme.reverb_time=extreme.reverb_feedback=127;
    extreme.chorus_level=extreme.reverb_level=127;
    stress->reset(32000,2,extreme);
    for(unsigned c=0;c<8;++c){
        extreme.character=c;stress->set(extreme);
        for(unsigned b=0;b<256;++b){
            for(unsigned i=0;i<512;++i)l[i]=r[i]=b<128?.25f*std::sin((b*512+i)*.071f):0;
            stress->process(pp,2,l.size());
            for(unsigned i=0;i<512;++i)if(!std::isfinite(l[i])||!std::isfinite(r[i])||std::abs(l[i])>128||std::abs(r[i])>128)return 8;
        }
    }
    // Ordinary control updates must not reset the ongoing tail.
    auto ongoing=std::make_unique<RetroSpace>(),unchanged=std::make_unique<RetroSpace>();
    ongoing->reset(48000,2,s);unchanged->reset(48000,2,s);
    for(unsigned b=0;b<100;++b){
        l.fill(0);r.fill(0);if(!b)l[0]=r[0]=.25f;
        auto l2=l,r2=r;float* p2[]={l2.data(),r2.data()};
        if(b==3){auto changed=s;changed.chorus_rate=90;ongoing->set(changed);}
        ongoing->process(pp,2,l.size());unchanged->process(p2,2,l2.size());
        if(l!=l2||r!=r2)return 9;
    }
    // Character transitions must fade the *old* return before the hardware
    // state is reset. Dry/chorus are not part of this fade.
    auto changing=std::make_unique<RetroSpace>(),old=std::make_unique<RetroSpace>();
    auto transition=s;transition.character=4;transition.mix=1;transition.chorus_send=0;transition.reverb_send=1;
    changing->reset(32000,2,transition);old->reset(32000,2,transition);
    for(unsigned j=0;j<32000;++j){
        float a=.25f*std::sin(j*.031f),b=a,x=a,y=b;float* p[]={&a,&b},*q[]={&x,&y};
        changing->process(p,2,1);old->process(q,2,1);if(a!=x||b!=y)return 10;
    }
    transition.character=7;changing->set(transition);
    double oldEnergy=0,error=0;
    for(unsigned j=0;j<256;++j){
        float a=.25f*std::sin((32000+j)*.031f),b=a,x=a,y=b;float* p[]={&a,&b},*q[]={&x,&y};
        changing->process(p,2,1);old->process(q,2,1);
        float fade=1.f-float(j)/256.f;
        oldEnergy+=x*x+y*y;error=std::max({error,double(std::abs(a-x*fade)),double(std::abs(b-y*fade))});
    }
    float a=0,b=0;float* p[]={&a,&b};changing->process(p,2,1);
    bool fadeOk=oldEnergy>1e-6&&error<1e-6&&a==0&&b==0;
    std::printf("RETRO_CHARACTER_FADE old_energy=%g max_error=%g switch=%g/%g pass=%d\n",oldEnergy,error,a,b,fadeOk);
    if(!fadeOk)return 11;
    s.reverb_send=0;s.chorus_send=1;
    auto low=render(48000,317,s,true,1000),high=render(48000,317,s,true,21000);
    double lo=0,hi=0;for(size_t i=0;i<low.size();++i){lo+=double(low[i])*low[i];hi+=double(high[i])*high[i];}
    if(lo<1||hi/lo>1e-4)return 5;
    std::printf("RETRO_SPACE anti_alias_ratio=%g\n",hi/lo);
}
