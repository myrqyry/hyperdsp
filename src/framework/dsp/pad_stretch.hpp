#pragma once
#include <cstddef>
#include <vector>
namespace hyperdsp {
std::vector<std::vector<float>> pad_stretch_exact(const std::vector<std::vector<float>>&,unsigned rate,std::size_t start,std::size_t end,std::size_t frames,std::size_t budget);
// Keep native DSPark SIMD headers separate from OBS/SIMDe headers.
std::vector<std::vector<float>> pad_stretch_pcm(
    const std::vector<std::vector<float>>& pcm,unsigned rate,
    std::size_t start,std::size_t end,unsigned percent,std::size_t budget);
}
