#pragma once
#include <array>
#include <numbers>

namespace hyperdsp {
namespace oscillator_detail {
inline constexpr unsigned size=1024;
// Compile-time Taylor polynomial on [0, pi/2], using symmetry for
// the remaining quadrants. No runtime initialization or first-use lock.
constexpr double quarter_sine(double x){
    const double x2=x*x;
    return x*(1+x2*(-1./6+x2*(1./120+x2*(-1./5040+x2*(1./362880+
           x2*(-1./39916800+x2*(1./6227020800-x2/1307674368000.)))))));
}
inline constexpr auto table=[]{
    std::array<float,size+1> t{};
    for(unsigned i=0;i<size;++i){
        const unsigned quadrant=i/(size/4),position=i%(size/4);
        const unsigned step=(quadrant&1)?size/4-position:position;
        const double v=quarter_sine(double(step)*std::numbers::pi/(size/2));
        t[i]=float(quadrant>=2?-v:v);
    }
    t[size]=0;
    return t;
}();
inline float sample(double phase,unsigned offset){
    // Internal oscillator callers maintain finite phases in [0, 1.5].
    // Periodic indexing also covers a phase exactly at the cycle end.
    const double scaled=phase*size;
    const unsigned bin=static_cast<unsigned>(scaled);
    const float frac=float(scaled-bin);
    const unsigned i=(bin+offset)&(size-1);
    return table[i]+(table[i+1]-table[i])*frac;
}
}
// These functions require finite phase in [0, 1.5]; no per-sample
// normalization beyond the existing phase accumulator is needed.
inline float sine_cycle(double phase){return oscillator_detail::sample(phase,0);}
inline float cosine_cycle(double phase){return oscillator_detail::sample(phase,oscillator_detail::size/4);}
}
