#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <string>
#include <vector>
namespace hyperdsp {
// Ten single-sample tube sections at 20 kHz: 17.15 cm at 343 m/s.
constexpr unsigned tract_rate=20000;
class VocalTract {
    std::array<double,10> forward_{},backward_{};
    std::array<double,9> reflection_{},transmission_{};
    std::array<double,7> nasal_forward_{},nasal_backward_{};
    std::array<double,6> nasal_reflection_{},nasal_transmission_{};
    double junction_left_=1,junction_right_=1,velum_=0,nasal_output_=0;
public:
    VocalTract();
    void set_areas(const std::array<double,10>& areas);
    void set_velum(double area);
    double nasal_output()const{return nasal_output_;}
    // Power-normalized pressure waves. Noise can excite a constriction.
    double step(double glottal,unsigned noise_section=0,double noise=0);
};
bool tract_score_from_espeak(std::string_view phones,unsigned pitch,unsigned speed,std::string& score);
enum class TractGeometry { Illustrative, MeasuredAnchors };
bool tract_phone_areas(std::string_view phone,TractGeometry geometry,std::array<double,10>& out);
bool render_tract_score(std::string_view score,std::vector<int16_t>& out,TractGeometry geometry=TractGeometry::Illustrative);
}
