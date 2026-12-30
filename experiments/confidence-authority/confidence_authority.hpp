#pragma once
// Experimental only: not included by any production HyperDSP target.
// The audio-owned route receives one already-published packed observation
// per callback, with time in that producer's own normalized millisecond clock.
// Scope: continuous Sound/Sight sources 6–10, which have a 500 ms freshness
// window and 10 ms fresh-value ramps. Do not apply to beat events or sidechain.
#include "framework/dsp/modulation.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace hyperdsp::experiment {
class ConfidenceAuthority {
    static constexpr std::uint64_t freshness_ms=500;
    static constexpr double release_tau_ms=120.;
    LinearRamp effective_ramp_,confidence_ramp_;
    float effective_=0,confidence_=0,held_value_=0;
    float decay_=0,terminal_step_=0;
    unsigned ramp_=480;
    std::uint64_t last_stamp_=0,last_clock_=0;
    bool fresh_=false,have_clock_=false;

    void lose() noexcept {
        if(!fresh_)return;
        // Freeze the effective estimate when freshness is lost, even when
        // the previous valid-value ramp is unfinished. No velocity prediction.
        held_value_=confidence_>0?std::clamp(effective_/confidence_,0.f,1.f):0.f;
        fresh_=false;
    }
public:
    ConfidenceAuthority() noexcept:ConfidenceAuthority(48000){}
    explicit ConfidenceAuthority(unsigned rate) noexcept {
        rate=std::clamp(rate,8000u,192000u);
        ramp_=std::max(1u,rate/100);
        decay_=float(std::exp(-1000./(rate*release_tau_ms)));
        // A tiny constant drain gives an exact finite endpoint without a
        // threshold snap. At zero this is strictly clamped.
        terminal_step_=(1.f-decay_)*1e-4f;
    }
    void reset() noexcept {
        effective_ramp_.reset(0);confidence_ramp_.reset(0);
        effective_=confidence_=held_value_=0;
        last_stamp_=last_clock_=0;fresh_=have_clock_=false;
    }
    void observe(std::uint64_t packed,std::uint64_t now_ms,bool available) noexcept {
        if(have_clock_&&now_ms<last_clock_){lose();return;}
        last_clock_=now_ms;have_clock_=true;
        const auto stamp=packed>>16;
        if(!available||!stamp||stamp>now_ms){lose();return;}
        if(stamp>last_stamp_&&now_ms-stamp<=freshness_ms){
            // Reacquire through the actual weighted output. Independently
            // ramping both estimate and confidence could overshoot when a
            // partially held high value is replaced by a genuine zero.
            const float value=float(packed&65535)/65535.f;
            if(!fresh_){
                effective_ramp_.reset(effective_);
                confidence_ramp_.reset(confidence_);confidence_ramp_.set(1.f,ramp_);
            }
            effective_ramp_.set(value,ramp_);
            last_stamp_=stamp;fresh_=true;return;
        }
        // A duplicate/older worker frame may maintain an already-fresh
        // accepted observation, but never replace or resurrect it.
        if(fresh_&&stamp<=last_stamp_&&now_ms>=last_stamp_&&now_ms-last_stamp_<=freshness_ms)return;
        lose();
    }
    float next() noexcept {
        if(fresh_){
            confidence_=std::clamp(confidence_ramp_.next(),0.f,1.f);
            effective_=std::clamp(effective_ramp_.next(),0.f,confidence_);
        }else{
            confidence_=std::max(0.f,confidence_*decay_-terminal_step_);
            effective_=held_value_*confidence_;
        }
        return effective_;
    }
    float confidence() const noexcept{return confidence_;}
    bool fresh() const noexcept{return fresh_;}
};
}
