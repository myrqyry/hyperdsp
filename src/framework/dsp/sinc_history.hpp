#pragma once
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>
namespace hyperdsp {
// Fixed look-behind, bandlimited fractional sampling with precomputed phases.
// The index is the time of the desired center, not the newest input sample.
template<unsigned Radius> class RetroSinc {
    static constexpr unsigned phases=1024,taps=2*Radius;
    std::vector<float> coefficients_;
public:
    void prepare(double cutoff){
        coefficients_.resize((phases+1)*taps);
        for(unsigned p=0;p<=phases;++p){
            double sum=0;
            for(unsigned j=0;j<taps;++j){
                double x=double(int(j)-int(Radius)+1)-double(p)/phases;
                double a=std::numbers::pi*x*cutoff;
                double v=std::abs(x)<Radius?(std::abs(a)<1e-12?cutoff:cutoff*std::sin(a)/a)*(.5+.5*std::cos(std::numbers::pi*x/Radius)):0;
                coefficients_[p*taps+j]=float(v);sum+=v;
            }
            for(unsigned j=0;j<taps;++j)coefficients_[p*taps+j]/=float(sum);
        }
    }
    template<class History> float sample(const History& h,int64_t numerator,unsigned denominator)const noexcept{
        int64_t center=numerator/int64_t(denominator);
        int64_t rem=numerator%int64_t(denominator);
        if(rem<0){--center;rem+=denominator;}
        const unsigned phase=unsigned((uint64_t(rem)*phases+denominator/2)/denominator);
        const float* coeff=coefficients_.data()+phase*taps;
        float out=0;
        for(unsigned j=0;j<taps;++j){
            const int64_t i=center+int(j)-int(Radius)+1;
            if(i>=0)out+=h[uint64_t(i)&(h.size()-1)]*coeff[j];
        }
        return out;
    }
};
}
