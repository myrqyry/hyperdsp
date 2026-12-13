#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace hyperdsp {
// Bounded peak-envelope onset detector for already decoded samples. Run on
// the preparation worker. Cuts use the existing nondestructive per-mille
// trim format (round down so an attack isn't clipped by quantization).
inline std::string pad_slice_cuts(const std::vector<std::vector<float>>& pcm,unsigned rate){
    if(pcm.empty()||pcm.front().empty()||rate<8000||rate>192000)return {};
    const size_t frames=pcm.front().size();
    float peak=0;
    for(const auto& channel:pcm){
        if(channel.size()!=frames)return {};
        for(float x:channel)peak=std::max(peak,std::abs(x));
    }
    if(peak<.005f)return {};
    const size_t hop=std::max(1u,rate/200),spacing=rate/20;
    const float floor=std::max(.005f,peak*.08f);
    std::array<unsigned,16> cuts{};unsigned used=0;
    float previous=0;size_t last=0;
    for(size_t start=0;start<frames&&used<cuts.size();start+=hop){
        const auto end=std::min(frames,start+hop);
        float local=0;
        for(const auto& channel:pcm)for(size_t i=start;i<end;++i)local=std::max(local,std::abs(channel[i]));
        if(local>=floor&&local>=previous*2&&local-previous>=floor&&(!used||start-last>=spacing)){
            size_t onset=start;
            for(;onset<end;++onset){
                float value=0;for(const auto& channel:pcm)value=std::max(value,std::abs(channel[onset]));
                if(value>=std::max(floor,previous*2))break;
            }
            auto cut=unsigned(std::min<size_t>(999,onset*1000/frames));
            if(!used||cut>cuts[used-1]){cuts[used++]=cut;last=start;}
        }
        // Previous short-window peak tracks sustained sound; avoid repeated
        // triggers from slow decay. Abrupt new energy after silence re-arms.
        previous=local;
    }
    if(!used)return {};
    std::string out;
    for(unsigned i=0;i<used;++i){if(i)out+=",";out+=std::to_string(cuts[i]);}
    return out+",1000";
}
}
