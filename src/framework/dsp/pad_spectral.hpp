#pragma once
#include <array>
#include <string>
#include <vector>
namespace hyperdsp {
using SpectralCuts=std::array<std::string,3>;
// Worker-only. Three sensitivity presets, highest sensitivity first.
// Empty means invalid, unavailable or no qualifying attacks.
SpectralCuts pad_spectral_cuts(const std::vector<std::vector<float>>& pcm,unsigned rate);
}
