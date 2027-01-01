#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace hyperdsp {
// Soft clamp: identity below the knee, tanh asymptote to +-1 above
// it. Stacked pads saturate instead of hard-clipping.
inline float pad_soft_clamp(float x) noexcept {
    if(!std::isfinite(x))return 0.f;
    constexpr float knee=.9f;
    const float a=std::abs(x);
    if(a<=knee)return x;
    return std::copysign(knee+(1.f-knee)*std::tanh((a-knee)/(1.f-knee)),x);
}
// Linear anti-click envelope. Attack/release share one ramp length
// (a few ms); retriggering ramps from the current level, never a step.
struct PadEnvelope {
    float level=0,target=0;
    unsigned ramp=96; // samples for a full 0->1 swing
    void set_ramp(unsigned samples) noexcept {ramp=std::max(1u,samples);}
    void start(float gain) noexcept {target=gain;}
    void stop() noexcept {target=0;}
    void silence() noexcept {level=target=0;}
    bool active()const noexcept {return level>0||target>0;}
    float next() noexcept {
        const float step=1.f/float(ramp);
        if(level<target)level=std::min(target,level+step*std::max(target,1.f));
        else if(level>target)level=std::max(target,level-step*std::max(level,1.f));
        return level;
    }
};
// Bounded per-pad hit queue. A short gate tap (press+release inside
// one worker block) queues both events instead of the release
// overwriting the pending press and vanishing. The worker consumes
// one event per pad per block, so a tap sounds for at least a block.
template<class Hit,unsigned Capacity=4>
struct PadHitQueue {
    std::array<Hit,Capacity> items{};
    unsigned count=0;
    bool empty()const noexcept {return !count;}
    const Hit& front()const noexcept {return items[0];}
    const Hit& back()const noexcept {return items[count-1];}
    void clear() noexcept {count=0;}
    void pop_front() noexcept {
        for(unsigned i=1;i<count;++i)items[i-1]=items[i];
        if(count)--count;
    }
    void pop_back() noexcept {if(count)--count;}
    // Full queue drops the oldest non-press event if any, else the
    // oldest event; the newest press/release is never dropped.
    void push(const Hit& hit) noexcept {
        if(count==Capacity){
            unsigned drop=0;
            for(unsigned i=0;i<count;++i)if(items[i].velocity<0){drop=i;break;}
            for(unsigned i=drop+1;i<count;++i)items[i-1]=items[i];
            --count;
        }
        items[count++]=hit;
    }
};
}
