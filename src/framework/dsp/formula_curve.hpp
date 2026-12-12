#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace hyperdsp {
inline constexpr int formula_wave_shape=4;
struct FormulaCurve {
    static constexpr unsigned size=256;
    std::array<float,size> points{};
    bool valid=false;
    bool operator==(const FormulaCurve&) const=default;
    // Audio-owned phase is in [0,1). Interpolate across the periodic seam.
    float sample(double phase)const noexcept{
        const double index=phase*size;
        const auto i=static_cast<unsigned>(index)%size;
        return std::lerp(points[i],points[(i+1)%size],float(index-std::floor(index)));
    }
};
// Control thread only. The compiled expression and all its allocations are
// destroyed before this fixed-capacity value is published to the audio engine.
FormulaCurve compile_formula_curve(std::string_view text);
}
