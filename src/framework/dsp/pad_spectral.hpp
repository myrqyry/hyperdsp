#pragma once
#include "pad_loop.hpp"
#include <array>
#include <cmath>
#include <string>
#include <vector>
namespace hyperdsp {
using SpectralCuts=std::array<std::string,3>;
struct PadTempo {
    double bpm=0,secondary=0,confidence=0;
    unsigned reliableIntervals=0;
};
struct PadAnalysis {
    SpectralCuts cuts;
    PadTempo tempo;
    PadLoopPlan loop;
};
// Zero means unavailable or outside the supported prepared-duration range.
inline unsigned pad_tempo_duration(double original,double target) noexcept {
    if(!std::isfinite(original)||!std::isfinite(target)||original<20||original>480||target<20||target>480)return 0;
    const double percent=100*original/target;
    if(percent<50||percent>200)return 0;
    return unsigned(std::lround(percent));
}
PadAnalysis pad_analyze(const std::vector<std::vector<float>>& pcm,unsigned rate);
// Worker-only. Three sensitivity presets, highest sensitivity first.
// Empty means invalid, unavailable or no qualifying attacks.
SpectralCuts pad_spectral_cuts(const std::vector<std::vector<float>>& pcm,unsigned rate);
}
