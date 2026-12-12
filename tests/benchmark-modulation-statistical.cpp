#define ANKERL_NANOBENCH_IMPLEMENT
#include <nanobench.h>
#include "framework/dsp/modulation_matrix.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <string_view>

using namespace hyperdsp;
namespace nb=ankerl::nanobench;
int main(int argc,char** argv){
    if(argc>2||(argc==2&&std::string_view(argv[1])!="--json")){
        std::cerr<<"usage: hyperdsp-benchmark-modulation-statistical [--json]\n";return 2;
    }
    const bool json=argc==2;
    constexpr unsigned frames=480;
    std::array<std::array<float,8>,frames> audio{};
    for(unsigned i=0;i<frames;++i)for(unsigned c=0;c<8;++c)
        audio[i][c]=.8f*std::sin(.13*i+.27*c);
    nb::Bench bench;
    bench.title("HyperDSP modulation matrix / 480-frame blocks")
        .unit("block").timeUnit(std::chrono::microseconds(1),"us")
        .warmup(32).epochs(31).minEpochIterations(64)
        .performanceCounters(false);
    if(json)bench.output(nullptr);
    auto measure=[&](bool lfo,unsigned channels,unsigned routes){
        ModulationMatrix matrix;
        for(unsigned i=0;i<routes;++i){
            if(lfo)matrix.configure(i,48000,{1,int(i),0,.73+i*.31,.7,10,100,0},true);
            else matrix.configure(i,48000,{2,int(i),0,1,.7,10.+i*7,100.+i*13,0},true);
        }
        auto block=[&]{
            double checksum=0;
            for(unsigned j=0;j<frames;++j)
                checksum+=matrix.next(lfo?nullptr:audio[j].data(),channels).sum(j%routes);
            return checksum;
        };
        // Warm-up also checks that the production path is active and finite.
        double check=0;
        for(unsigned i=0;i<32;++i)check+=std::abs(block());
        if(!std::isfinite(check)||check<=0)return false;
        const auto name=lfo?"lfo_"+std::to_string(routes):
            "peak_"+std::to_string(channels)+"_"+std::to_string(routes);
        bench.run(name,[&]{auto sum=block();nb::doNotOptimizeAway(sum);});
        return std::isfinite(block());
    };
    for(unsigned channels:{2u,8u})for(unsigned routes:{1u,2u,4u})
        if(!measure(false,channels,routes))return 1;
    for(unsigned routes:{1u,4u})if(!measure(true,0,routes))return 1;
    if(json)bench.render(nb::templates::json(),std::cout);
}
