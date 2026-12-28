#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace hyperdsp {
struct GapBridgeConfig {
    unsigned sample_rate=48000;
    float gap_ms=250,velocity_ms=50,attack_ms=5,max_velocity=4,resting_target=0;
};
class GapBridge {
    float last_=0,output_=0,velocity_=0,confidence_=1,resting_=0;
    float gap_decay_=0,velocity_decay_=0,attack_=0,max_velocity_=4;
    unsigned rate_=48000,gap_samples_=0;
    std::uint64_t timestamp_=0;
    bool gap_=false,onset_=false,have_update_=false;
    static float bounded(float v){return std::isfinite(v)?std::clamp(v,0.f,1.f):0.f;}
public:
    GapBridge(){configure({});}
    void configure(const GapBridgeConfig& c){
        rate_=std::max(1u,c.sample_rate);
        const float gap=std::max(.1f,c.gap_ms)/1000.f;
        const float velocity=std::max(.1f,c.velocity_ms)/1000.f;
        const float attack=std::max(.1f,c.attack_ms)/1000.f;
        gap_decay_=std::exp(-1.f/(rate_*gap));
        velocity_decay_=std::exp(-1.f/(rate_*velocity));
        attack_=1.f-std::exp(-1.f/(rate_*attack));
        max_velocity_=std::max(0.f,c.max_velocity);
        resting_=bounded(c.resting_target);
    }
    void reset(float value){
        last_=output_=bounded(value);
        velocity_=0;confidence_=1;gap_samples_=0;timestamp_=0;
        gap_=false;onset_=false;have_update_=false;
    }
    void set_resting_target(float value){resting_=bounded(value);}
    void update(float value,std::uint64_t timestamp_ns){
        if(!std::isfinite(value)){invalidate();return;}
        if(have_update_&&timestamp_ns<=timestamp_)return;
        const float v=bounded(value);
        if(!gap_&&have_update_){
            const double dt=double(timestamp_ns-timestamp_)*1e-9;
            const float measured=float((v-last_)/dt);
            velocity_=std::clamp(.5f*velocity_+.5f*measured,-max_velocity_,max_velocity_);
        }else velocity_=0;
        last_=v;timestamp_=timestamp_ns;have_update_=true;
        gap_=false;gap_samples_=0;onset_=false;
    }
    void invalidate(){
        if(!gap_){gap_=true;gap_samples_=0;onset_=false;}
    }
    float next(){
        onset_=gap_&&gap_samples_==0;
        if(gap_){
            if(gap_samples_<~0u)++gap_samples_;
            velocity_*=velocity_decay_;
            const float predicted=std::clamp(output_+velocity_/float(rate_),0.f,1.f);
            output_=predicted+(resting_-predicted)*(1.f-gap_decay_);
            confidence_*=gap_decay_;
            if(confidence_<1e-4f){confidence_=0;output_=resting_;velocity_=0;}
        }else{
            output_+=(last_-output_)*attack_;
            confidence_+=(1.f-confidence_)*attack_;
            if(confidence_>1.f-1e-4f)confidence_=1;
        }
        return output_;
    }
    float value()const{return output_;}
    float confidence()const{return confidence_;}
    float gap_depth()const{return 1.f-confidence_;}
    float velocity()const{return velocity_;}
    unsigned gap_samples()const{return gap_samples_;}
    bool gap_onset()const{return onset_;}
};
}
