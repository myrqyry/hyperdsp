#pragma once
#include <algorithm>
#include <cmath>
namespace hyperdsp {
// Audio-owned bounded interpolation. Evaluate from the start and elapsed
// sample count rather than accumulating rounding per callback.
class PortRamp {
    float start_=0,target_=0;
    unsigned total_=0,left_=0;
public:
    void reset(float value) noexcept {start_=target_=value;total_=left_=0;}
    bool set(float value,unsigned samples) noexcept {
        if(value==target_)return false;
        if(!samples){reset(value);return true;}
        start_=current();target_=value;total_=left_=samples;return true;
    }
    unsigned remaining()const noexcept{return left_;}
    float current()const noexcept{
        return left_?float(double(start_)+(double(target_)-start_)*double(total_-left_)/total_):target_;
    }
    // Value `samples` ahead without advancing. Scalar ports are held
    // for a control quantum; writing the quantum midpoint instead of
    // its start removes the average half-quantum lag (staircase
    // amplitude is unchanged, its phase error is halved).
    float current_after(unsigned samples)const noexcept{
        if(!left_)return target_;
        const unsigned ahead=std::min(samples,left_);
        return float(double(start_)+(double(target_)-start_)*double(total_-left_+ahead)/total_);
    }
    void advance(unsigned samples)noexcept{left_-=std::min(left_,samples);}
    float next()noexcept{advance(1);return current();}
};
inline constexpr unsigned port_control_quantum=16;
// Conservative classification for UI controls without an explicit type.
// Keep integral grids immediate; finer slider steps are display precision.
inline bool integral_control_grid(float lo,float hi,float step)noexcept{
    return step>=1&&std::floor(step)==step&&std::floor(lo)==lo&&std::floor(hi)==hi;
}
}
