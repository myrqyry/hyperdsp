#pragma once
#include "TwoStageFFTConvolver.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>
#include <array>
namespace hyperdsp {
class Convolution {
    static constexpr unsigned chunk=256;
    std::vector<std::unique_ptr<fftconvolver::TwoStageFFTConvolver>> engines_;
    std::array<float,chunk> dry_{},wet_{};
public:
    static constexpr unsigned max_seconds=4;
    void prepare(unsigned rate,unsigned channels,const std::vector<std::vector<float>>& ir){
        if(rate<8000||rate>192000||channels<1||channels>8||(ir.size()!=1&&ir.size()!=channels))
            throw std::invalid_argument("Unsupported impulse response layout");
        std::vector<std::unique_ptr<fftconvolver::TwoStageFFTConvolver>> next;
        for(unsigned c=0;c<channels;++c){
            const auto& h=ir[ir.size()==1?0:c];
            if(h.empty()||h.size()>size_t(rate)*max_seconds||
                !std::all_of(h.begin(),h.end(),[](float v){return std::isfinite(v)&&std::abs(v)<=16;}))
                throw std::invalid_argument("Invalid or oversized impulse response");
            auto engine=std::make_unique<fftconvolver::TwoStageFFTConvolver>();
            if(!engine->init(128,1024,h.data(),h.size()))throw std::runtime_error("Convolver initialization failed");
            next.push_back(std::move(engine));
        }
        engines_.swap(next);
    }
    void process(float* const* planes,unsigned channels,unsigned frames,float mix,float gain) noexcept {
        mix=std::isfinite(mix)?std::clamp(mix,0.f,1.f):0.f;
        gain=std::isfinite(gain)?std::clamp(gain,0.f,4.f):1.f;
        for(unsigned c=0;c<std::min(size_t(channels),engines_.size());++c){
            auto* p=planes[c];
            if(!p)continue;
            for(unsigned i=0;i<frames;){
                unsigned count=std::min(chunk,frames-i);
                for(unsigned j=0;j<count;++j)dry_[j]=std::isfinite(p[i+j])?std::clamp(p[i+j],-16.f,16.f):0.f;
                engines_[c]->process(dry_.data(),wet_.data(),count);
                for(unsigned j=0;j<count;++j){
                    if(mix==0&&gain==1&&std::isfinite(p[i+j]))continue;
                    float v=gain*((1-mix)*dry_[j]+mix*wet_[j]);
                    p[i+j]=std::isfinite(v)?v:0.f;
                }
                i+=count;
            }
        }
    }
};
}
