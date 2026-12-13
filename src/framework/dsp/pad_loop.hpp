#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace hyperdsp {
struct PadLoopPlan {
    unsigned rate=0;
    std::int64_t sourceFrames=0,end=0,fade=0;
    float cost=1;
    bool valid()const noexcept{return rate&&fade>=2&&end>2*fade&&end<=sourceFrames&&cost>=0&&cost<=.2f;}
    std::int64_t frames()const noexcept{return valid()?end-fade:0;}
    bool operator==(const PadLoopPlan&)const=default;
};
// Fixed start, near-end search. Original decoded WAV only; worker path.
PadLoopPlan pad_find_loop(const std::vector<std::vector<float>>&,unsigned rate);
std::vector<std::vector<float>> pad_render_loop(const std::vector<std::vector<float>>&,const PadLoopPlan&,std::size_t budget);
}
