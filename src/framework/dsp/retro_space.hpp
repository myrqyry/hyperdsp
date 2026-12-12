#pragma once
#include "reverb.h"
#include "chorus.h"
#include "modulation.hpp"
#include "sinc_history.hpp"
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
    MixModulator mix_;
    LinearRamp chorus_send_,reverb_send_;
    unsigned rate_=32000,channels_=0,return_delay_=0;
    int64_t host_=0,native_=0;
    static constexpr unsigned character_fade_samples=256;
    unsigned applied_character_=4;
    unsigned reverb_fade_=character_fade_samples;
    void apply(){
        auto& s=settings_;
        params_.set(P::ReverbCharacter,applied_character_);
        params_.set(P::ReverbTime,s.reverb_time);params_.set(P::ReverbDelayFeedback,s.reverb_feedback);
        params_.set(P::ReverbLevel,s.reverb_level);params_.set(P::ReverbPreLPF,std::min(s.reverb_lpf,4u));
        params_.set(P::ChorusRate,s.chorus_rate);params_.set(P::ChorusDepth,s.chorus_depth);
        params_.set(P::ChorusDelay,s.chorus_delay);params_.set(P::ChorusFeedback,s.chorus_feedback);
        params_.set(P::ChorusLevel,s.chorus_level);params_.set(P::ChorusPreLPF,std::min(s.chorus_lpf,4u));
        params_.set(P::ChorusSendToReverb,s.chorus_to_reverb);
        chorus_->update();reverb_->update();
    }
    void tick(float x)noexcept{
        const auto desired=std::min(settings_.character,7u);
        // Keep processing the old character until its return reaches zero.
        // A request that returns to the applied character reverses the fade
        // without resetting its tail; further requests are latest-wins.
        const bool change=desired!=applied_character_&&reverb_fade_==0;
        if(change)applied_character_=desired;
        if(change||native_%256==0)apply();
        float c[2]{},r[2]{},send=0;
        chorus_->process_sample(x*chorus_send_.next(),c,&send);
        reverb_->process_sample(x*reverb_send_.next()+send,r);
        const float reverb_gain=float(reverb_fade_)/character_fade_samples;
        for(unsigned j=0;j<2;++j){const float v=c[j]+r[j]*reverb_gain;wet_[j][uint64_t(native_)&511]=std::isfinite(v)?std::clamp(v,-128.f,128.f):0.f;}
        if(desired!=applied_character_){if(reverb_fade_)--reverb_fade_;}
        else if(reverb_fade_<character_fade_samples)++reverb_fade_;
        ++native_;
    }
public:
    void reset(unsigned rate,unsigned channels,RetroSpaceSettings s){
        if(rate<8000||rate>192000||channels<1||channels>2)throw std::invalid_argument("Retro Space supports mono/stereo at 8–192 kHz");
        rate_=rate;channels_=channels;host_=native_=0;mono_={};wet_={};dry_={};
        return_delay_=rate==32000?0:(32*rate+31999)/32000;
        if(rate!=32000){input_.prepare(.94*std::min(1.,32000./rate));output_.prepare(.94*std::min(1.,rate/32000.));}
        reverb_=std::make_unique<EmuSCEffectsProbe::Reverb>(&params_);chorus_=std::make_unique<EmuSCEffectsProbe::Chorus>(&params_);
        set(s);mix_.reset(rate_,MixSettings::from(settings_.mix,settings_.input_db,settings_.output_db));
        chorus_send_.reset(settings_.chorus_send);reverb_send_.reset(settings_.reverb_send);
        applied_character_=std::min(s.character,7u);reverb_fade_=character_fade_samples;apply();
    }
    unsigned latency()const noexcept{return rate_==32000?0:64+return_delay_;}
    void set(RetroSpaceSettings s)noexcept{
        s.chorus_send=MixSettings::bounded(s.chorus_send,0,1,0);s.reverb_send=MixSettings::bounded(s.reverb_send,0,1,1);
        settings_=s;mix_.set(MixSettings::from(s.mix,s.input_db,s.output_db),{});
        chorus_send_.set(s.chorus_send,320);reverb_send_.set(s.reverb_send,320);
    }
    void process(float*const* p,unsigned channels,unsigned frames)noexcept{
        if(!p||channels!=channels_||!reverb_)return;
        for(unsigned i=0;i<frames;++i,++host_){
            const unsigned slot=uint64_t(host_)&511;
            const auto mix=mix_.next();
            for(unsigned c=0;c<channels;++c){
                float x=p[c]?p[c][i]:0;
                dry_[c][slot]=std::isfinite(x)?std::clamp(x*mix.input_gain,-16.f,16.f):0;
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
                p[c][i]=mix.output(d,d,w);
            }
        }
    }
};
}
