#pragma once
#include "reverb.h"
#include "chorus.h"
#include "effect_mix.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <vector>
namespace hyperdsp {
struct RetroSpaceSettings {
    unsigned character=4,reverb_time=64,reverb_feedback=0,reverb_level=64,reverb_lpf=0;
    unsigned chorus_rate=3,chorus_depth=19,chorus_delay=80,chorus_feedback=8,chorus_level=64,chorus_lpf=0,chorus_to_reverb=0;
    float chorus_send=0,reverb_send=1,mix=.35f,input_db=0,output_db=0;
};
// Fixed look-behind, bandlimited fractional sampling with precomputed phases.
// The index is the time of the desired center, not the newest input sample.
template<unsigned Radius> class RetroSinc {
    static constexpr unsigned phases=1024,taps=2*Radius;
    std::vector<float> coefficients_;
public:
    void prepare(double cutoff){
        coefficients_.resize((phases+1)*taps);
        for(unsigned p=0;p<=phases;++p){
            double sum=0;
            for(unsigned j=0;j<taps;++j){
                double x=double(int(j)-int(Radius)+1)-double(p)/phases;
                double a=std::numbers::pi*x*cutoff;
                double v=std::abs(x)<Radius?(std::abs(a)<1e-12?cutoff:cutoff*std::sin(a)/a)*(.5+.5*std::cos(std::numbers::pi*x/Radius)):0;
                coefficients_[p*taps+j]=float(v);sum+=v;
            }
            for(unsigned j=0;j<taps;++j)coefficients_[p*taps+j]/=float(sum);
        }
    }
    template<class History> float sample(const History& h,int64_t numerator,unsigned denominator)const noexcept{
        int64_t center=numerator/int64_t(denominator);
        int64_t rem=numerator%int64_t(denominator);
        if(rem<0){--center;rem+=denominator;}
        const unsigned phase=unsigned((uint64_t(rem)*phases+denominator/2)/denominator);
        const float* coeff=coefficients_.data()+phase*taps;
        float out=0;
        for(unsigned j=0;j<taps;++j){
            const int64_t i=center+int(j)-int(Radius)+1;
            if(i>=0)out+=h[uint64_t(i)&(h.size()-1)]*coeff[j];
        }
        return out;
    }
};
class RetroSpace {
    using History=std::array<float,512>;
    using P=EmuSCEffectsProbe::PatchParam;
    EmuSCEffectsProbe::EffectSettings params_;
    std::unique_ptr<EmuSCEffectsProbe::Reverb> reverb_;
    std::unique_ptr<EmuSCEffectsProbe::Chorus> chorus_;
    RetroSinc<64> input_;
    RetroSinc<32> output_;
    History mono_{};
    std::array<History,2> wet_{},dry_{};
    RetroSpaceSettings settings_{};
    MixSettings mix_{};
    unsigned rate_=32000,channels_=0,return_delay_=0;
    int64_t host_=0,native_=0;
    void apply(){
        auto& s=settings_;
        params_.set(P::ReverbCharacter,std::min(s.character,7u));
        params_.set(P::ReverbTime,s.reverb_time);params_.set(P::ReverbDelayFeedback,s.reverb_feedback);
        params_.set(P::ReverbLevel,s.reverb_level);params_.set(P::ReverbPreLPF,std::min(s.reverb_lpf,4u));
        params_.set(P::ChorusRate,s.chorus_rate);params_.set(P::ChorusDepth,s.chorus_depth);
        params_.set(P::ChorusDelay,s.chorus_delay);params_.set(P::ChorusFeedback,s.chorus_feedback);
        params_.set(P::ChorusLevel,s.chorus_level);params_.set(P::ChorusPreLPF,std::min(s.chorus_lpf,4u));
        params_.set(P::ChorusSendToReverb,s.chorus_to_reverb);
        chorus_->update();reverb_->update();
    }
    void tick(float x)noexcept{
        if(native_%256==0)apply();
        float c[2]{},r[2]{},send=0;
        chorus_->process_sample(x*settings_.chorus_send,c,&send);
        reverb_->process_sample(x*settings_.reverb_send+send,r);
        for(unsigned j=0;j<2;++j){const float v=c[j]+r[j];wet_[j][uint64_t(native_)&511]=std::isfinite(v)?std::clamp(v,-128.f,128.f):0.f;}
        ++native_;
    }
public:
    void reset(unsigned rate,unsigned channels,RetroSpaceSettings s){
        if(rate<8000||rate>192000||channels<1||channels>2)throw std::invalid_argument("Retro Space supports mono/stereo at 8–192 kHz");
        rate_=rate;channels_=channels;host_=native_=0;mono_={};wet_={};dry_={};
        return_delay_=rate==32000?0:(32*rate+31999)/32000;
        if(rate!=32000){input_.prepare(.94*std::min(1.,32000./rate));output_.prepare(.94*std::min(1.,rate/32000.));}
        reverb_=std::make_unique<EmuSCEffectsProbe::Reverb>(&params_);chorus_=std::make_unique<EmuSCEffectsProbe::Chorus>(&params_);
        set(s);apply();
    }
    unsigned latency()const noexcept{return rate_==32000?0:64+return_delay_;}
    void set(RetroSpaceSettings s)noexcept{
        s.chorus_send=MixSettings::bounded(s.chorus_send,0,1,0);s.reverb_send=MixSettings::bounded(s.reverb_send,0,1,1);
        settings_=s;mix_=MixSettings::from(s.mix,s.input_db,s.output_db);
    }
    void process(float*const* p,unsigned channels,unsigned frames)noexcept{
        if(!p||channels!=channels_||!reverb_)return;
        for(unsigned i=0;i<frames;++i,++host_){
            const unsigned slot=uint64_t(host_)&511;
            for(unsigned c=0;c<channels;++c){
                float x=p[c]?p[c][i]:0;
                dry_[c][slot]=std::isfinite(x)?std::clamp(x*mix_.input_gain,-16.f,16.f):0;
            }
            const float x=channels==1?dry_[0][slot]:.5f*(dry_[0][slot]+dry_[1][slot]);
            mono_[slot]=x;
            std::array<float,2> wet{};
            if(rate_==32000){
                tick(x);for(unsigned c=0;c<2;++c)wet[c]=wet_[c][uint64_t(native_-1)&511];
            }else{
                while(native_*int64_t(rate_)/32000<=host_)
                    tick(input_.sample(mono_,native_*int64_t(rate_)-64*32000,32000));
                for(unsigned c=0;c<2;++c)wet[c]=output_.sample(wet_[c],(host_-return_delay_)*32000,rate_);
            }
            for(unsigned c=0;c<channels;++c)if(p[c]){
                float d=host_<latency()?0:dry_[c][uint64_t(host_-latency())&511];
                float w=channels==1?.5f*(wet[0]+wet[1]):wet[c];
                p[c][i]=mix_.output(d,d,w);
            }
        }
    }
};
}
