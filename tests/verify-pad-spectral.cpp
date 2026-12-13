#include "framework/dsp/pad_slices.hpp"
#include "framework/dsp/pad_spectral.hpp"
#include <cmath>
#include <cstdio>
#include <numbers>
using namespace hyperdsp;
int main(){
    constexpr unsigned rate=48000;
    bool ok=true;
    auto check=[&](bool pass,const char* label){
        std::printf("PAD_SPECTRAL_CORE %s=%d\n",label,pass);ok=ok&&pass;
    };
    std::vector<std::vector<float>> pcm(2,std::vector<float>(rate*3));
    auto make=[&](bool bed,bool inverse,bool hits){
        for(size_t i=0;i<pcm[0].size();++i){
            const double t=double(i)/rate;
            float v=bed?.25f*std::sin(2*std::numbers::pi*110*t):0;
            if(hits)for(double onset:{.25,.75,1.25,1.75,2.25}){
                const double dt=t-onset;
                if(dt>=0&&dt<.055)
                    v+=.14f*std::exp(-dt*45)*(.5*std::cos(2*std::numbers::pi*1700*dt)+.5*std::cos(2*std::numbers::pi*3300*dt));
            }
            pcm[0][i]=v;pcm[1][i]=inverse?-v:v;
        }
    };
    make(false,false,true);
    auto clean=pad_spectral_cuts(pcm,rate);
    check(clean[1]=="83,250,416,583,750,1000","isolated_attacks");
    check(clean[0]==clean[1]&&clean[2].empty(),"sensitivity_filter");
    make(false,true,true);
    check(pad_spectral_cuts(pcm,rate)==clean,"opposite_polarity");
    make(true,true,true);
    auto masked=pad_spectral_cuts(pcm,rate);
    check(pad_slice_cuts(pcm,rate)=="0,1000"&&masked[1]=="0,83,250,416,583,750,1000","masked_attacks");
    check(masked[2]=="83,250,416,583,750,1000","strong_attacks");
    make(true,false,false);
    auto sustained=pad_spectral_cuts(pcm,rate);
    check(sustained[1]=="0,1000","sustained_no_extra_attacks");
    make(false,false,false);
    check(pad_spectral_cuts(pcm,rate)==SpectralCuts{},"silence");
    pcm[1].pop_back();
    check(pad_spectral_cuts(pcm,rate)==SpectralCuts{},"invalid_geometry");
    check(pad_spectral_cuts({},rate)==SpectralCuts{},"empty_source");
    return ok?0:1;
}
