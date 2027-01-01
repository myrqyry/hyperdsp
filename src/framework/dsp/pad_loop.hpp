#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace hyperdsp {
struct PadLoopPlan {
    unsigned rate=0;
    std::int64_t sourceFrames=0,end=0,fade=0;
    // Loop period. Beat plans set it to the exact beat period
    // (end-fade); free-seam plans set it to `end`, and rendering
    // stretches the crossfaded loop back to that period so the fade
    // does not shorten every repeat (tempo drift).
    std::int64_t period=0;
    float cost=1;
    bool valid()const noexcept{return rate&&fade>=2&&end>2*fade&&end<=sourceFrames&&period>0&&cost>=0&&cost<=.2f;}
    std::int64_t frames()const noexcept{return valid()?period:0;}
    bool operator==(const PadLoopPlan&)const=default;
};
// Fixed start, near-end search in a prepared region (up to 20 s). Worker path.
// Trim in original-file per-mille coordinates, then stretch to the chosen
// duration. Used by preview and playback preparation, never audio callback.
std::vector<std::vector<float>> pad_loop_region_pcm(std::vector<std::vector<float>>,unsigned rate,unsigned start,unsigned end,unsigned percent,std::size_t budget);
std::int64_t pad_beat_period(unsigned rate,unsigned beats,unsigned bpm100) noexcept;
std::vector<std::vector<float>> pad_beat_region_pcm(const std::vector<std::vector<float>>&,unsigned rate,unsigned start,unsigned end,unsigned beats,unsigned bpm100,std::size_t budget);
PadLoopPlan pad_find_loop(const std::vector<std::vector<float>>&,unsigned rate,std::int64_t exactPeriod=0);
std::vector<std::vector<float>> pad_render_loop(const std::vector<std::vector<float>>&,const PadLoopPlan&,std::size_t budget);
}
