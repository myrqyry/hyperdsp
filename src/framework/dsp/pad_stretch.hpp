#pragma once
#include <cstddef>
#include <vector>
namespace hyperdsp {
// Keep native DSPark SIMD headers separate from OBS/SIMDe headers.
std::vector<std::vector<float>> pad_stretch_pcm(
    const std::vector<std::vector<float>>& pcm,unsigned rate,
    std::size_t start,std::size_t end,unsigned percent,std::size_t budget);
}
