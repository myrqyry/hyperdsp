#pragma once
#include "native_filter.hpp"
#include <array>
#include <cmath>
namespace hyperdsp {
enum class SurroundMode {Bypass,StereoSafe,Immersive,Direct};
struct SurroundSettings {
    SurroundMode mode=SurroundMode::StereoSafe;
    float center=.7f,spread=.35f,lfe=.35f,lfe_hz=120,pan_x=0,pan_y=0,output_db=-3;
    std::array<float,8> gain_db{};
};
inline constexpr float surround_fold_gain=.7071067811865475f;
// Explicit channel order FL FR FC LFE RL RR [SL SR]. LFE intentionally excluded.
inline std::array<float,2> surround_fold(const std::array<float,8>& a,unsigned n){
    return {a[0]+surround_fold_gain*(a[2]+a[4]+(n==8?a[6]:0)),
            a[1]+surround_fold_gain*(a[2]+a[5]+(n==8?a[7]:0))};
}
struct SurroundMeter {std::array<float,8> peak{},rms{};};
class Surround {
    static constexpr unsigned capacity=2880;
    unsigned rate_=48000,channels_=0,delay_=720,pos_=0,ramp_=480;
    SurroundMode mode_=SurroundMode::Bypass;
    std::array<float,capacity> side_delay_{},mid_delay_{};
    LinearRamp center_,spread_,lfe_,output_,left_,right_,front_,rear_;
    std::array<LinearRamp,8> gain_{};
    SvfState bass_;
    SvfCoefficients bass_coeff_;
    float bass_hz_=0;
    SurroundMeter meter_{};
    static float bound(float v,float lo,float hi,float fallback){return MixSettings::bounded(v,lo,hi,fallback);}
    static float amp(float db){return std::pow(10.f,bound(db,-60,12,0)/20);}
    static float clean(float v){return std::isfinite(v)?std::clamp(v,-16.f,16.f):0.f;}
    void configure(SurroundSettings s,bool initial){
        if(unsigned(s.mode)>unsigned(SurroundMode::Direct))s.mode=SurroundMode::Bypass;
        if(mode_!=s.mode){mode_=s.mode;side_delay_.fill(0);mid_delay_.fill(0);pos_=0;bass_={};initial=true;}
        auto change=[&](LinearRamp& r,float v){if(initial)r.reset(v);else r.set(v,ramp_);};
        change(center_,bound(s.center,0,1,.7f));change(spread_,bound(s.spread,0,1,.35f));change(lfe_,bound(s.lfe,0,1,.35f));
        change(output_,amp(s.output_db));
        auto angle=[](float v){return (bound(v,-1,1,0)+1)*std::numbers::pi_v<float>*.25f;};
        const float x=angle(s.pan_x),y=angle(s.pan_y);
        change(left_,std::sqrt(2.f)*std::cos(x));change(right_,std::sqrt(2.f)*std::sin(x));
        change(front_,std::sqrt(2.f)*std::sin(y));change(rear_,std::sqrt(2.f)*std::cos(y));
        for(unsigned c=0;c<8;++c)change(gain_[c],amp(s.gain_db[c]));
        const float hz=bound(s.lfe_hz,40,250,120);
        if(initial||hz!=bass_hz_){bass_coeff_=SvfCoefficients::design(FilterMode::LowPass,rate_,hz,surround_fold_gain,0);bass_hz_=hz;}
    }
public:
    void reset(unsigned rate,unsigned n,SurroundSettings s){
        rate_=std::clamp(rate,8000u,192000u);channels_=n;delay_=std::clamp(unsigned(std::lround(rate_*.015)),1u,capacity);
        ramp_=std::max(1u,rate_/100);side_delay_.fill(0);mid_delay_.fill(0);pos_=0;bass_={};meter_={};configure(s,true);
    }
    void set(SurroundSettings s){configure(s,false);}
    bool active(unsigned n)const{return (n==6||n==8)&&n==channels_&&mode_!=SurroundMode::Bypass;}
    SurroundMeter meter()const{return meter_;}
    bool process(float*const* p,unsigned n,unsigned frames){
        meter_={};
        if(!active(n)||!p||!frames)return false;
        for(unsigned c=0;c<n;++c)if(!p[c])return false;
        std::array<double,8> squares{};
        for(unsigned i=0;i<frames;++i){
            std::array<float,8> a{};
            const float out=output_.next();
            if(mode_==SurroundMode::Direct){
                for(unsigned c=0;c<n;++c)a[c]=clean(p[c][i]);
            }else{
                const float l=clean(p[0][i]),r=clean(p[1][i]),m=(l+r)*.5f,s=(l-r)*.5f;
                const float delayed=side_delay_[pos_],delayed_mid=mid_delay_[pos_];
                side_delay_[pos_]=s;mid_delay_[pos_]=m;if(++pos_==delay_)pos_=0;
                const float center=center_.next(),spread=spread_.next();
                a[2]=center*m;
                a[3]=lfe_.next()*bass_.run(m,bass_coeff_);
                a[4]=spread*delayed*(n==8?.65f:1.f);a[5]=-a[4];
                if(n==8){a[6]=spread*s*.35f;a[7]=-a[6];}
                if(mode_==SurroundMode::StereoSafe){
                    a[0]=l-surround_fold_gain*(a[2]+a[4]+a[6]);
                    a[1]=r-surround_fold_gain*(a[2]+a[5]+a[7]);
                }else{
                    // Intentional immersive variant: retain common material in
                    // the rear, even for mono sources. Not a reconstruction mode.
                    a[0]=l-surround_fold_gain*a[2];a[1]=r-surround_fold_gain*a[2];
                    const float rear_mid=spread*delayed_mid;
                    a[4]+=rear_mid*(n==8?.65f:1.f);a[5]+=rear_mid*(n==8?.65f:1.f);
                    if(n==8){a[6]+=spread*m*.35f;a[7]+=spread*m*.35f;}
                }
            }
            const float left=left_.next(),right=right_.next(),front=front_.next(),rear=rear_.next();
            if(mode_==SurroundMode::Immersive){
                a[0]*=left*front;a[1]*=right*front;
                a[2]*=front*std::min(left,right);
                a[4]*=left*rear;a[5]*=right*rear;
                if(n==8){a[6]*=left*rear;a[7]*=right*rear;}
            }
            for(unsigned c=0;c<n;++c){
                float v=a[c]*gain_[c].next()*out;p[c][i]=v;
                meter_.peak[c]=std::max(meter_.peak[c],std::abs(v));squares[c]+=double(v)*v;
            }
        }
        for(unsigned c=0;c<n;++c)meter_.rms[c]=float(std::sqrt(squares[c]/frames));
        return true;
    }
};
}
