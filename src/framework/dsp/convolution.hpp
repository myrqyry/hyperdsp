#pragma once
#include "TwoStageFFTConvolver.h"
#include "modulation.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>
#include <array>
#include <cstdint>
namespace hyperdsp {
class Convolution {
    static constexpr unsigned chunk=256;
    std::vector<std::unique_ptr<fftconvolver::TwoStageFFTConvolver>> engines_;
    std::array<std::array<float,chunk>,8> dry_{},wet_{};
    std::array<float,chunk> cross_{};
    unsigned channels_=0;
    bool matrix_=false;
    // Audio-owned numeric targets. Structural prepare resets the first
    // value; subsequent edits preserve IR history and share one sample
    // clock across all channels.
    LinearRamp mix_,gain_;
    unsigned ramp_samples_=480;
    bool mix_initialized_=false;
public:
    static constexpr unsigned max_seconds=4;
    void prepare(unsigned rate,unsigned channels,const std::vector<std::vector<float>>& ir,bool matrix=false,unsigned predelay_ms=0){
        if(rate<8000||rate>192000||channels<1||channels>8||predelay_ms>200||(matrix?(channels!=2||ir.size()!=4):(ir.size()!=1&&ir.size()!=channels)))
            throw std::invalid_argument("Unsupported impulse response layout");
        std::vector<std::unique_ptr<fftconvolver::TwoStageFFTConvolver>> next;
        const unsigned routes=matrix?4u:channels;
        for(unsigned c=0;c<routes;++c){
            const auto& h=ir[ir.size()==1?0:c];
            if(h.empty()||h.size()>size_t(rate)*max_seconds||
                !std::all_of(h.begin(),h.end(),[](float v){return std::isfinite(v)&&std::abs(v)<=16;}))
                throw std::invalid_argument("Invalid or oversized impulse response");
            auto engine=std::make_unique<fftconvolver::TwoStageFFTConvolver>();
            const auto delay=size_t((uint64_t(rate)*predelay_ms+500)/1000);
            std::vector<float> delayed;
            if(delay){delayed.resize(delay,0);delayed.insert(delayed.end(),h.begin(),h.end());}
            const auto& response=delay?delayed:h;
            if(!engine->init(128,1024,response.data(),response.size()))throw std::runtime_error("Convolver initialization failed");
            // Shift partition boundaries across independent paths by
            // consuming silent prehistory. This changes the FFT schedule,
            // not the causal IR, and spreads synchronous tail bursts.
            std::array<float,1024> silence{},discard{};
            const unsigned phase=1024*c/routes;
            if(phase)engine->process(silence.data(),discard.data(),phase);
            next.push_back(std::move(engine));
        }
        engines_.swap(next);channels_=channels;matrix_=matrix;
        ramp_samples_=rate/100;mix_initialized_=false;
    }
    void process(float* const* planes,unsigned channels,unsigned frames,float mix,float gain) noexcept {
        mix=std::isfinite(mix)?std::clamp(mix,0.f,1.f):0.f;
        gain=std::isfinite(gain)?std::clamp(gain,0.f,4.f):1.f;
        if(!planes||!frames||!channels_||channels!=channels_)return;
        if(!mix_initialized_){
            mix_.reset(mix);gain_.reset(gain);mix_initialized_=true;
        }else{
            mix_.set(mix,ramp_samples_);gain_.set(gain,ramp_samples_);
        }
        for(unsigned i=0;i<frames;){
            const unsigned count=std::min(chunk,frames-i);
            for(unsigned c=0;c<channels;++c)
                for(unsigned j=0;j<count;++j){
                    const float x=planes[c]?planes[c][i+j]:0;
                    dry_[c][j]=std::isfinite(x)?std::clamp(x,-16.f,16.f):0.f;
                }
            if(matrix_){
                engines_[0]->process(dry_[0].data(),wet_[0].data(),count);
                engines_[1]->process(dry_[0].data(),wet_[1].data(),count);
                engines_[2]->process(dry_[1].data(),cross_.data(),count);
                for(unsigned j=0;j<count;++j)wet_[0][j]+=cross_[j];
                engines_[3]->process(dry_[1].data(),cross_.data(),count);
                for(unsigned j=0;j<count;++j)wet_[1][j]+=cross_[j];
            }else{
                for(unsigned c=0;c<channels;++c)
                    engines_[c]->process(dry_[c].data(),wet_[c].data(),count);
            }
            if(mix_.current()==mix&&gain_.current()==gain){
                // Preserve the settled channel-outer processing path.
                for(unsigned c=0;c<channels;++c)if(auto* p=planes[c])
                    for(unsigned j=0;j<count;++j){
                        if(mix==0&&gain==1&&std::isfinite(p[i+j]))continue;
                        const float v=gain*((1-mix)*dry_[c][j]+mix*wet_[c][j]);
                        p[i+j]=std::isfinite(v)?v:0.f;
                    }
            }else{
                for(unsigned j=0;j<count;++j){
                    const float m=mix_.next(),g=gain_.next();
                    for(unsigned c=0;c<channels;++c)if(auto* p=planes[c]){
                        if(m==0&&g==1&&std::isfinite(p[i+j]))continue;
                        const float v=g*((1-m)*dry_[c][j]+m*wet_[c][j]);
                        p[i+j]=std::isfinite(v)?v:0.f;
                    }
                }
            }
            i+=count;
        }
    }
};
}
