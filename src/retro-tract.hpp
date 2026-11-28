#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>
namespace hyperdsp {
// Ten single-sample tube sections at 20 kHz: 17.15 cm at 343 m/s.
constexpr unsigned tract_rate=20000;
class VocalTract {
    std::array<double,10> forward_{},backward_{};
    std::array<double,9> reflection_{},transmission_{};
public:
    VocalTract();
    void set_areas(const std::array<double,10>& areas);
    // Power-normalized pressure waves. Noise can excite a constriction.
    double step(double glottal,unsigned noise_section=0,double noise=0);
};
bool render_tract_score(std::string_view score,std::vector<int16_t>& out);
}
