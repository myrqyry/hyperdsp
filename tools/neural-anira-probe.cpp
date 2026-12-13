// Optional external qualification tool for anira 3.x, not linked into OBS.
#include <anira/anira.hpp>
#include "framework/dsp/neural.hpp"
#include <cstdio>
#include <chrono>
#include <thread>
#include <vector>
#include <limits>
using namespace hyperdsp;
int main(int argc,char** argv){
    if(argc!=4){std::fprintf(stderr,"usage: probe model.json contract.json reference.hnn\n");return 2;}
    try{
        auto model=anira::ModelConfig::from_file(argv[1]);
        auto contract=anira::ContractHandle::from_file(argv[2]);
        anira::Context context{anira::ContextConfig{}};
        anira::Pipeline pipeline;pipeline.add_inference(model);
        anira::InferenceHandler handler(context,pipeline);
        constexpr unsigned frames=256,channels=2,rate=48000,blocks=128;
        contract.hard_host_blocks(frames,frames,rate);
        const auto report=handler.prepare(contract);
        const auto plans=report.plans();
        if(plans.empty())throw std::runtime_error("No prepared plan");
        const auto row=plans[handler.get_plan()];
        const unsigned latency=handler.get_latency();
        std::printf("ANIRA_PLAN verdict=%d latency=%u plans=%zu\n",int(row.rt_verdict),latency,plans.size());
        if(static_cast<anira_rt_verdict>(row.rt_verdict)==ANIRA_RT_NOT_REALTIME||latency>rate/2)return 3;
        Neural reference;NeuralSettings settings;
        reference.reset_model(rate,channels,settings,load_neural_model(std::filesystem::absolute(argv[3])));
        std::array<std::vector<float>,2> expected;
        for(auto& e:expected)e.reserve(frames*blocks);
        std::array<std::array<float,frames>,2> buffer{},ref{};
        std::array<float*,2> ptr{buffer[0].data(),buffer[1].data()},rptr{ref[0].data(),ref[1].data()};
        auto tensor=anira::Tensor::from_host_planar<float>(std::span<float*const>(ptr),std::array<int64_t,2>{channels,frames});
        unsigned misses=0,errors=0,compared=0;double maxerr=0;
        const auto start=std::chrono::steady_clock::now();
        double worst_ms=0;
        for(unsigned block=0;block<blocks;++block){
            for(unsigned i=0;i<frames;++i){
                const auto pos=block*frames+i;
                buffer[0][i]=ref[0][i]=.4f*std::sin(pos*.037f);
                buffer[1][i]=ref[1][i]=.23f*std::cos(pos*.051f);
            }
            reference.process(rptr.data(),channels,frames);
            for(unsigned c=0;c<channels;c++)expected[c].insert(expected[c].end(),ref[c].begin(),ref[c].end());
            size_t delivered=0;const auto t=std::chrono::steady_clock::now();
            const auto status=handler.process(tensor,0,tensor,0,&delivered);
            worst_ms=std::max(worst_ms,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());
            if(status==ANIRA_MISSED)++misses;
            else if(status!=ANIRA_OK)++errors;
            else if(delivered==frames){
                for(unsigned i=0;i<frames;i++){
                    unsigned pos=block*frames+i;
                    if(pos<latency)continue;
                    for(unsigned c=0;c<channels;c++)maxerr=std::max(maxerr,double(std::abs(buffer[c][i]-expected[c][pos-latency])));
                    ++compared;
                }
            }
            std::this_thread::sleep_until(start+std::chrono::microseconds((uint64_t(block)+1)*frames*1000000/rate));
        }
        std::printf("ANIRA_STREAM compared=%u errors=%u misses=%u max_error=%g max_callback_ms=%g\n",compared,errors,misses,maxerr,worst_ms);
        return errors==0&&misses<=2&&compared>frames*100&&maxerr<5e-5?0:4;
    }catch(const std::exception& e){std::fprintf(stderr,"ANIRA_ERROR %s\n",e.what());return 1;}
}
