#include "framework/dsp/pad_loop.hpp"
#include <cmath>
#include <cstdio>
#include <numbers>
#include <limits>
#include <stdexcept>
using namespace hyperdsp;
int main(){
    bool ok=true;
    auto check=[&](bool pass,const char* name){
        std::printf("PAD_LOOP_CORE %s=%d\n",name,pass);ok=ok&&pass;
    };
    for(unsigned rate:{44100u,48000u,96000u,192000u}){
        const size_t n=rate+rate/1000*3;
        std::vector<std::vector<float>> pcm(2,std::vector<float>(n));
        for(size_t i=0;i<n;++i){
            pcm[0][i]=.3f*std::sin(2*std::numbers::pi*440*i/rate+.7);
            pcm[1][i]=-.7f*pcm[0][i];
        }
        const auto original=pcm;
        const auto p=pad_find_loop(pcm,rate);
        bool valid=p.valid()&&p.rate==rate&&p.sourceFrames==int64_t(n)&&p.end>=int64_t(n-rate/100)&&
            p.fade==std::min(512u,rate/200)&&p.frames()==p.end-p.fade;
        check(valid,"bounded_plan");
        if(!valid)continue;
        auto out=pad_render_loop(pcm,p,64*1024*1024);
        double seam=std::abs(out[0].front()-out[0].back());
        double dry=std::abs(pcm[0].front()-pcm[0].back());
        double channelError=0;
        for(size_t i=0;i<out[0].size();++i)channelError=std::max(channelError,double(std::abs(out[1][i]+.7f*out[0][i])));
        std::printf("PAD_LOOP_METRIC rate=%u frames=%lld fade=%lld cost=%.6f seam=%.6f dry=%.6f stereo_error=%.8f\n",rate,(long long)p.frames(),(long long)p.fade,p.cost,seam,dry,channelError);
        check(out[0].size()==size_t(p.frames())&&out[1].size()==out[0].size()&&seam<dry&&channelError<1e-6,"render_and_stereo_seam");
        check(pcm==original&&pad_find_loop(pcm,rate)==p,"immutable_deterministic");
        bool rejected=false;try{pad_render_loop(pcm,p,1);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"budget_rejected");
    }
    std::vector<std::vector<float>> fixture(1,std::vector<float>(48144));
    for(size_t i=0;i<fixture[0].size();++i)fixture[0][i]=.3f*std::sin(2*std::numbers::pi*440*i/48000+.7);
    auto trimmedRegion=pad_loop_region_pcm(fixture,48000,250,750,100,64*1024*1024);
    check(trimmedRegion[0]==std::vector<float>(fixture[0].begin()+12036,fixture[0].begin()+36108),"exact_region_trim");
    auto warpedRegion=pad_loop_region_pcm(fixture,48000,250,750,150,64*1024*1024);
    auto regionPlan=pad_find_loop(warpedRegion,48000);
    check(warpedRegion[0].size()==36108&&regionPlan.valid()&&regionPlan.sourceFrames==36108&&regionPlan.frames()>35300&&regionPlan.frames()<36108,"warped_region_plan");
    auto result=pad_render_loop(warpedRegion,regionPlan,64*1024*1024);
    check(result[0].size()==size_t(regionPlan.frames()),"warped_region_render");
    bool invalid=false;
    try{pad_loop_region_pcm(fixture,48000,750,250,100,64*1024*1024);}catch(const std::invalid_argument&){invalid=true;}
    check(invalid,"reversed_region_rejected");
    check(pad_beat_period(48000,2,12000)==48000&&pad_beat_period(44100,4,12345)==std::llround(44100.*240./123.45),"beat_period_exact");
    check(!pad_beat_period(48000,0,12000)&&!pad_beat_period(48000,32,2000)&&!pad_beat_period(48000,1,0),"invalid_beat_period");
    auto beatPcm=pad_beat_region_pcm(fixture,48000,0,1000,2,12000,64*1024*1024);
    auto beatPlan=pad_find_loop(beatPcm,48000,48000);
    check(beatPlan.valid()&&beatPlan.frames()==48000,"exact_beat_seam");
    check(!pad_find_loop(beatPcm,48000,47999).valid(),"reject_wrong_period");
    invalid=false;
    try{pad_beat_region_pcm(fixture,48000,0,1000,16,12000,64*1024*1024);}catch(const std::invalid_argument&){invalid=true;}
    check(invalid,"beat_ratio_rejected");
    std::vector<std::vector<float>> silence(1,std::vector<float>(48000));
    check(!pad_find_loop(silence,48000).valid(),"silence_rejected");
    silence[0][0]=std::numeric_limits<float>::quiet_NaN();
    check(!pad_find_loop(silence,48000).valid(),"nonfinite_rejected");
    silence[0].resize(10);
    check(!pad_find_loop(silence,48000).valid(),"short_rejected");
    check(!pad_find_loop({},48000).valid(),"empty_rejected");
    return ok?0:1;
}
