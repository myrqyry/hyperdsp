#include "pad_stretch.hpp"
#include <Effects/TimeStretch.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace hyperdsp {
// Offline duration change, on the sample preparation worker. Input is
// already decoded at the OBS stream rate. No DSPark instance is retained
// in the playback loop; the result is ordinary immutable planar PCM.
static std::vector<std::vector<float>> stretch_ratio(
    const std::vector<std::vector<float>>& pcm,unsigned rate,
    size_t start,size_t end,double ratio,size_t expected,size_t budget){
    if(pcm.empty()||pcm.size()>2||rate<8000||rate>192000||
       start>=end||end>pcm.front().size()||end-start>size_t(rate)*10||
       !std::isfinite(ratio)||ratio<.5||ratio>2.||!expected)throw std::invalid_argument("Invalid stretch request");
    if(expected>budget/(pcm.size()*sizeof(float)))throw std::runtime_error("Stretched sample exceeds PCM budget");
    const float* channels[2]{};
    for(size_t i=0;i<pcm.size();++i){
        if(pcm[i].size()!=pcm.front().size())throw std::invalid_argument("Invalid channel lengths");
        channels[i]=pcm[i].data()+start;
    }
    if(ratio==1.){
        std::vector<std::vector<float>> out;
        for(size_t i=0;i<pcm.size();++i)out.emplace_back(channels[i],channels[i]+end-start);
        return out;
    }
    // A zero-length rounded result is not playable. Refuse rather than
    // silently output an unstretched or fabricated sample.
    if(std::llround(double(end-start)*ratio)<1)throw std::runtime_error("Stretch region too short");
    dspark::TimeStretch<float> stretch;
    stretch.prepare({double(rate),512,int(pcm.size())});
    stretch.setTimeRatio(float(ratio));
    dspark::AudioBuffer<float> result;
    stretch.process(dspark::AudioBufferView<const float>(channels,int(pcm.size()),int(end-start)),result);
    const auto frames=result.getNumSamples();
    // DSPark stores the ratio as float; its length may round one frame
    // differently from the exact integer percentage. Bound that error.
    if(frames<=0||std::abs(int64_t(frames)-int64_t(expected))>1||
       size_t(frames)>budget/(pcm.size()*sizeof(float))||result.getNumChannels()!=int(pcm.size()))
        throw std::runtime_error("Unexpected stretch output length");
    std::vector<std::vector<float>> out;
    for(int c=0;c<result.getNumChannels();++c){
        auto* data=result.getChannel(c);
        for(int i=0;i<frames;++i)if(!std::isfinite(data[i])||std::abs(data[i])>16.f)
            throw std::runtime_error("Invalid stretch output");
        out.emplace_back(data,data+frames);
    }
    return out;
}
std::vector<std::vector<float>> pad_stretch_pcm(const std::vector<std::vector<float>>& pcm,unsigned rate,size_t start,size_t end,unsigned percent,size_t budget){
    if(start>=end||percent<50||percent>200)throw std::invalid_argument("Invalid stretch request");
    return stretch_ratio(pcm,rate,start,end,double(percent)/100.,std::max<size_t>(1,std::llround(double(end-start)*percent/100.)),budget);
}
std::vector<std::vector<float>> pad_stretch_exact(const std::vector<std::vector<float>>& pcm,unsigned rate,size_t start,size_t end,size_t frames,size_t budget){
    if(start>=end||!frames||frames>size_t(rate)*20)throw std::invalid_argument("Invalid exact duration");
    const auto n=end-start;
    const double ratio=double(frames)/n;
    if(ratio<.5||ratio>2.)throw std::invalid_argument("Beat duration exceeds 50–200% stretch range");
    // The bounded input makes a float ratio accurate to less than half a frame.
    auto out=stretch_ratio(pcm,rate,start,end,ratio,frames,budget);
    if(out.empty()||out.front().size()!=frames)throw std::runtime_error("Exact duration not available");
    return out;
}
}
