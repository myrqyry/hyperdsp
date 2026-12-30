#pragma once
#include "fractional_delay.hpp"
#include <array>
#include <algorithm>
#include <cmath>

namespace hyperdsp {
// Fixed output latency is a deliberate graph configuration. The old path
// never changes its delay at the moment of a crossfade.
class GraphOutputDelay {
    FractionalDelay line_;
    unsigned extra_=0;
public:
    void prepare(unsigned extra,unsigned channels){
        extra_=extra;if(extra_)line_.prepare_samples(extra_,channels);
    }
    void process(float*const* p,unsigned channels,unsigned frames){
        if(!extra_)return;
        for(unsigned j=0;j<frames;++j){
            for(unsigned c=0;c<channels;++c){
                const float x=p[c]?p[c][j]:0.f;
                const float y=line_.read(c,float(extra_));
                line_.write(c,x);if(p[c])p[c][j]=y;
            }
            line_.advance();
        }
    }
};
class GraphCrossfade {
    static constexpr unsigned chunk=256;
    std::array<std::array<float,chunk>,8> scratch_{};
    unsigned warm_,duration_,elapsed_=0;
public:
    GraphCrossfade(unsigned warm,unsigned duration):warm_(warm),duration_(duration){}
    bool complete()const{return !warm_&&elapsed_>=duration_;}
    template<class Old,class Next>
    void process(float*const* p,unsigned channels,unsigned frames,Old old,Next next){
        for(unsigned at=0;at<frames;){
            unsigned n=std::min(chunk,frames-at);
            std::array<float*,8> input{},previous{};
            for(unsigned c=0;c<channels;++c)input[c]=p[c]?p[c]+at:nullptr;
            if(complete()){next(input.data(),channels,n);at+=n;continue;}
            // Stop running the retired graph precisely at the end of fade.
            n=std::min(n,warm_?warm_:duration_-elapsed_);
            for(unsigned c=0;c<channels;++c){
                previous[c]=scratch_[c].data();
                if(input[c])std::copy_n(input[c],n,previous[c]);
                else std::fill_n(previous[c],n,0.f);
            }
            old(previous.data(),channels,n);next(input.data(),channels,n);
            for(unsigned j=0;j<n;++j){
                float t=0.f;
                if(warm_)--warm_;
                else t=float(++elapsed_)/float(duration_);
                for(unsigned c=0;c<channels;++c)if(input[c])
                    input[c][j]=std::lerp(previous[c][j],input[c][j],t);
            }
            at+=n;
        }
    }
};
}

#include "elastic_graph_transition.hpp"
