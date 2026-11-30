#pragma once
#include <array>
#include <functional>
#include <cstdint>
#include <string_view>
#include <string>
#include <vector>
namespace hyperdsp {
// Ten single-sample tube sections at 20 kHz: 17.15 cm at 343 m/s.
constexpr unsigned tract_rate=20000;
template<unsigned Oversampling> class VocalTractModel {
    static_assert(Oversampling==1||Oversampling==4);
    static constexpr unsigned oral_sections=10*Oversampling,nasal_sections=7*Oversampling;
    std::array<double,oral_sections> forward_{},backward_{};
    std::array<double,oral_sections-1> reflection_{},transmission_{};
    std::array<double,nasal_sections> nasal_forward_{},nasal_backward_{};
    std::array<double,nasal_sections-1> nasal_reflection_{},nasal_transmission_{};
    double junction_left_=1,junction_right_=1,velum_=0,nasal_output_=0;
public:
    static constexpr unsigned rate=tract_rate*Oversampling;
    VocalTractModel();
    void set_areas(const std::array<double,oral_sections>& areas);
    void set_velum(double area);
    double nasal_output()const{return nasal_output_;}
    // Power-normalized pressure waves. Noise can excite a constriction.
    double step(double glottal,unsigned noise_section=0,double noise=0);
};
using VocalTract=VocalTractModel<1>;
using HighResolutionVocalTract=VocalTractModel<4>;
bool tract_score_from_espeak(std::string_view phones,unsigned pitch,unsigned speed,std::string& score);
enum class TractGeometry { Illustrative, MeasuredAnchors, MeasuredHighResolution };
bool tract_phone_areas_high_resolution(std::string_view phone,std::array<double,40>& out);
bool tract_phone_areas(std::string_view phone,TractGeometry geometry,std::array<double,10>& out);
bool render_tract_score(std::string_view score,std::vector<int16_t>& out,TractGeometry geometry=TractGeometry::Illustrative,
                        const std::function<bool()>& keep_going={});
}
