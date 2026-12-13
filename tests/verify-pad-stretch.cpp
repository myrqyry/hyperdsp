#include "framework/dsp/pad_stretch.hpp"
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>
using namespace hyperdsp;
namespace {
bool check(bool ok,const char* label){std::printf("PAD_STRETCH_CORE %s=%d\n",label,ok);return ok;}
template<class F> bool rejected(F f){try{f();return false;}catch(const std::exception&){return true;}}
double pitch(const std::vector<float>& pcm){
    unsigned crossings=0;
    const auto start=pcm.size()/8,end=pcm.size()*7/8;
    for(size_t i=start+1;i<end;++i)if(pcm[i-1]<0&&pcm[i]>=0)++crossings;
    return double(crossings)*48000/(end-start-1);
}
}
int main(){
    constexpr size_t n=48000, budget=64*1024*1024;
    std::vector<std::vector<float>> audio(2,std::vector<float>(n));
    for(size_t i=0;i<n;++i){
        audio[0][i]=.3f*std::sin(2*std::numbers::pi*440*i/48000);
        audio[1][i]=.3f*std::sin(2*std::numbers::pi*660*i/48000);
    }
    auto original=audio;
    auto dry=pad_stretch_pcm(audio,48000,12000,36000,100,budget);
    bool ok=check(dry[0]==std::vector<float>(audio[0].begin()+12000,audio[0].begin()+36000)&&
                  dry[1]==std::vector<float>(audio[1].begin()+12000,audio[1].begin()+36000),"unity_exact");
    for(unsigned percent:{50,150,200}){
        auto warped=pad_stretch_pcm(audio,48000,12000,36000,percent,budget);
        const size_t expected=24000*percent/100;
        bool valid=warped.size()==2&&warped[0].size()==expected&&warped[1].size()==expected;
        if(valid){
            const auto l=pitch(warped[0]),r=pitch(warped[1]);
            std::printf("PAD_STRETCH_METRIC ratio=%u frames=%zu pitch_l=%.3f pitch_r=%.3f\n",percent,expected,l,r);
            valid=std::abs(l-440)<8&&std::abs(r-660)<8;
        }
        ok=check(valid,percent==50?"half_duration":percent==150?"one_and_half_duration":"double_duration")&&ok;
    }
    ok=check(audio==original,"source_unchanged")&&ok;
    ok=check(rejected([&]{pad_stretch_pcm(audio,48000,0,n,200,1024);}),"budget_reject")&&ok;
    ok=check(rejected([&]{pad_stretch_pcm(audio,48000,0,n,201,budget);}),"ratio_reject")&&ok;
    ok=check(rejected([&]{pad_stretch_pcm(audio,48000,n,n,100,budget);}),"empty_region_reject")&&ok;
    audio[1].pop_back();
    ok=check(rejected([&]{pad_stretch_pcm(audio,48000,0,n,100,budget);}),"channel_length_reject")&&ok;
    return ok?0:1;
}
