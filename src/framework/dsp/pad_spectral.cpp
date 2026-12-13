#include "pad_spectral.hpp"
#include <Analysis/OfflineTransientAnalyzer.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hyperdsp {
SpectralCuts pad_spectral_cuts(const std::vector<std::vector<float>>& pcm,unsigned rate){
    SpectralCuts result;
    if(pcm.empty()||pcm.size()>2||rate<8000||rate>192000||
       pcm.front().empty()||pcm.front().size()>size_t(rate)*10)return result;
    const auto frames=pcm.front().size();
    const float* ptr[2]{};
    for(size_t c=0;c<pcm.size();++c){
        if(pcm[c].size()!=frames)return result;
        ptr[c]=pcm[c].data();
    }
    dspark::OfflineBufferSource<float> source(
        dspark::AudioBufferView<const float>(ptr,int(pcm.size()),int(frames)),rate);
    dspark::OfflineJobOptions options;
    options.memoryBudgetBytes=32u*1024u*1024u;
    auto analysis=dspark::OfflineTransientAnalyzer<float>().analyze(source,{true,false,false},options);
    if(!analysis.succeeded())return result;
    // The upstream strength is normalized novelty, not confidence.
    // Filter the detected events without re-running the analysis.
    constexpr double thresholds[]={.05,.20,.50};
    for(size_t i=0;i<result.size();++i){
        unsigned count=0,lastCut=0;
        int64_t lastFrame=0;
        for(const auto& event:analysis.analysis.attacks()){
            if(event.strength<thresholds[i]||event.begin<0||event.begin>=int64_t(frames))continue;
            if(count&&event.begin-lastFrame<int64_t(rate/20))continue;
            const unsigned cut=unsigned(std::min<size_t>(999,size_t(event.begin)*1000/frames));
            if(count&&cut<=lastCut)continue;
            if(count)result[i]+=",";
            result[i]+=std::to_string(cut);lastCut=cut;lastFrame=event.begin;
            if(++count==16)break;
        }
        if(count)result[i]+=",1000";
    }
    return result;
}
}
