#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace hyperdsp {
inline constexpr std::array<unsigned,5> scale_masks{0xfff,0xab5,0x5ad,0x295,0x4a9};
inline unsigned allowed_mask(unsigned& root,unsigned scale,unsigned custom){
    if(scale==5){root=0;custom&=0xfff;return custom?custom:0xfff;}
    return scale_masks[std::min(scale,4u)];
}
inline float nearest_note(float hz,unsigned root,unsigned scale,float tuning,unsigned custom=0xfff){
    if(!std::isfinite(hz)||hz<=0)return 0;
    if(!std::isfinite(tuning)||tuning<=0)tuning=440;
    const unsigned mask=allowed_mask(root,scale,custom);
    const double midi=69+12*std::log2(double(hz)/tuning);
    const int center=int(std::floor(std::clamp(midi,-200.,200.)));
    double distance=1e9;int note=center;
    for(int n=center-12;n<=center+12;++n){
        unsigned pc=unsigned(((n-int(root%12))%12+12)%12);
        if((mask&(1u<<pc))&&std::abs(midi-n)<distance){note=n;distance=std::abs(midi-n);}
    }
    return float(tuning*std::exp2((note-69)/12.));
}
// Count allowed scale notes from the closest scale anchor. Positive
// and negative offsets work across octave boundaries.
inline float scale_step_note(float hz,unsigned root,unsigned scale,float tuning,int steps,unsigned custom=0xfff){
    if(!std::isfinite(tuning)||tuning<=0)tuning=440;
    const float anchor=nearest_note(hz,root,scale,tuning,custom);
    if(anchor<=0||!std::isfinite(anchor))return 0;
    int note=int(std::round(69+12*std::log2(double(anchor)/tuning)));
    const unsigned mask=allowed_mask(root,scale,custom);
    steps=std::clamp(steps,-14,14);
    const int direction=steps<0?-1:1;
    for(int remaining=std::abs(steps);remaining>0;){
        note+=direction;
        const unsigned pc=unsigned(((note-int(root%12))%12+12)%12);
        if(mask&(1u<<pc))--remaining;
    }
    return float(tuning*std::exp2((note-69)/12.));
}
// Bounded YIN-style difference estimator at approximately 8 kHz.
// Fixed window, no allocation, no FFT or library calls with hidden state.
class PitchTracker {
    static constexpr unsigned window=256,capacity=512,max_lag=160;
    std::array<float,capacity> ring_{};
    std::array<float,max_lag+1> difference_{};
    unsigned pos_=0,count_=0,decimation_=6,partial_=0,hop_=0;
    float rate_=8000,sum_=0,hz_=0,lp1_=0,lp2_=0,alpha_=0;
    float sample(unsigned ago)const{return ring_[(pos_+capacity-1-ago)%capacity];}
    void estimate(){
        const unsigned lo=std::max(2u,unsigned(rate_/500)),hi=std::min(max_lag-1,unsigned(rate_/60));
        double power=0;for(unsigned i=0;i<window;++i){const float x=sample(i);power+=x*x;}
        if(power/window<1e-6){hz_=0;return;}
        double total=0;difference_[0]=1;
        for(unsigned lag=1;lag<=hi+1;++lag){
            double d=0;for(unsigned i=0;i<window;++i){float delta=sample(i)-sample(i+lag);d+=delta*delta;}
            total+=d;difference_[lag]=total>1e-12?float(d*lag/total):1.f;
        }
        unsigned lag=lo;
        while(lag<=hi){
            if(difference_[lag]<.15f){
                while(lag<hi&&difference_[lag+1]<difference_[lag])++lag;
                const float a=difference_[lag-1],b=difference_[lag],c=difference_[lag+1];
                const float curvature=a-2*b+c;
                const float offset=curvature>1e-8f?std::clamp(.5f*(a-c)/curvature,-.5f,.5f):0;
                hz_=rate_/(lag+offset);return;
            }
            ++lag;
        }
        hz_=0;
    }
public:
    void reset(unsigned rate){
        decimation_=std::max(1u,(rate+4000)/8000);
        rate_=float(rate)/decimation_;alpha_=float(-std::expm1(-2*3.141592653589793*1400/rate));
        pos_=count_=partial_=hop_=0;sum_=hz_=lp1_=lp2_=0;ring_.fill(0);
    }
    // True when a new estimate is available (including unvoiced).
    bool push(float x){
        x=std::isfinite(x)?std::clamp(x,-8.f,8.f):0;
        lp1_+=alpha_*(x-lp1_);lp2_+=alpha_*(lp1_-lp2_);sum_+=lp2_;
        if(++partial_<decimation_)return false;
        ring_[pos_]=sum_/decimation_;pos_=(pos_+1)%capacity;partial_=0;sum_=0;
        count_=std::min(capacity,count_+1);
        if(++hop_<unsigned(rate_/100))return false;
        hop_=0;if(count_<window+max_lag+1)return false;
        estimate();return true;
    }
    float hz()const{return hz_;}
};
}
