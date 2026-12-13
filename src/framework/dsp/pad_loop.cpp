#include "pad_loop.hpp"
#include "pad_stretch.hpp"
#include <Analysis/LoopFinder.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
namespace hyperdsp {
namespace {
unsigned beatFade(unsigned rate){
    // At an exact end boundary the comparison must fit entirely inside
    // the overlap, otherwise LoopFinder reduces the comparison lag.
    return std::bit_floor(std::clamp(rate/200,64u,512u));
}
bool geometry(const std::vector<std::vector<float>>& pcm,unsigned rate){
    if(pcm.empty()||pcm.size()>2||rate<8000||rate>192000||
        pcm.front().size()<rate/4||pcm.front().size()>size_t(rate)*20)return false;
    return std::all_of(pcm.begin(),pcm.end(),[&](const auto& c){return c.size()==pcm.front().size();});
}
}
std::vector<std::vector<float>> pad_loop_region_pcm(std::vector<std::vector<float>> pcm,unsigned rate,unsigned start,unsigned end,unsigned percent,size_t budget){
    if(pcm.empty()||pcm.size()>2||rate<8000||rate>192000||pcm.front().empty()||
       pcm.front().size()>size_t(rate)*10||start>=end||end>1000||percent<50||percent>200)
        throw std::invalid_argument("Invalid loop region");
    const auto n=pcm.front().size();
    for(const auto& c:pcm)if(c.size()!=n)throw std::invalid_argument("Invalid channel geometry");
    const auto begin=n*start/1000;
    const auto finish=std::clamp(n*end/1000,begin+1,n);
    if(start==0&&end==1000&&percent==100)return pcm;
    return pad_stretch_pcm(pcm,rate,begin,finish,percent,budget);
}
std::int64_t pad_beat_period(unsigned rate,unsigned beats,unsigned bpm100) noexcept{
    if(rate<8000||rate>192000||beats<1||beats>32||bpm100<2000||bpm100>48000)return 0;
    // Round once at sample resolution.
    const auto exact=(std::int64_t(rate)*6000*beats+bpm100/2)/bpm100;
    return exact>=rate/4&&exact<=std::int64_t(rate)*20-beatFade(rate)?exact:0;
}
std::vector<std::vector<float>> pad_beat_region_pcm(const std::vector<std::vector<float>>& pcm,unsigned rate,unsigned start,unsigned end,unsigned beats,unsigned bpm100,size_t budget){
    const auto period=pad_beat_period(rate,beats,bpm100);
    if(!period||pcm.empty()||pcm.front().empty()||start>=end||end>1000)throw std::invalid_argument("Invalid beat loop region");
    const auto n=pcm.front().size(),begin=n*start/1000,finish=std::clamp(n*end/1000,begin+1,n);
    return pad_stretch_exact(pcm,rate,begin,finish,size_t(period)+beatFade(rate),budget);
}
PadLoopPlan pad_find_loop(const std::vector<std::vector<float>>& pcm,unsigned rate,std::int64_t exactPeriod){
    if(!geometry(pcm,rate))return {};
    const auto n=std::int64_t(pcm.front().size());
    const float* p[2]{};for(size_t c=0;c<pcm.size();++c)p[c]=pcm[c].data();
    dspark::AudioBufferView<const float> audio(p,int(pcm.size()),int(n));
    dspark::LoopFinder<float>::Settings s;
    s.comparisonLength=512;s.crossfadeLength=std::clamp(int(rate/200),2,512);
    s.coarseStride=16;s.refinementRadius=15;s.maxCoarsePairs=256;s.maxRefinementPairs=256;
    if(exactPeriod){s.comparisonLength=int(beatFade(rate));s.crossfadeLength=s.comparisonLength;}
    if(exactPeriod<0||(exactPeriod&&exactPeriod+s.crossfadeLength!=n))return {};
    const auto first=exactPeriod?n:n-rate/100;
    const auto result=dspark::LoopFinder<float>().find(audio,{0,0},{first,n},first,n,s);
    if(!result)return {};
    return {rate,n,result.end,result.crossfadeLength,result.seamCost};
}
std::vector<std::vector<float>> pad_render_loop(const std::vector<std::vector<float>>& pcm,const PadLoopPlan& p,size_t budget){
    if(!p.valid()||!geometry(pcm,p.rate)||p.sourceFrames!=std::int64_t(pcm.front().size())||
       p.fade>512||p.end<p.sourceFrames-p.rate/100||size_t(p.frames())>budget/(pcm.size()*sizeof(float)))
        throw std::invalid_argument("Invalid or over-budget loop preparation");
    const float* src[2]{};float* dst[2]{};
    std::vector<std::vector<float>> out(pcm.size(),std::vector<float>(size_t(p.frames())));
    for(size_t c=0;c<pcm.size();++c){src[c]=pcm[c].data();dst[c]=out[c].data();}
    using Finder=dspark::LoopFinder<float>;
    Finder::Result result{Finder::Status::Success,0,p.end,int(p.fade),p.cost};
    const auto status=Finder::renderLoop({src,int(pcm.size()),int(p.sourceFrames)},result,{dst,int(pcm.size()),int(p.frames())});
    if(status!=Finder::Status::Success)throw std::runtime_error("Loop render failed");
    return out;
}
}
