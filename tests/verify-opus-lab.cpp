#include "framework/dsp/opus_lab.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
#include <numbers>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
using namespace hyperdsp;
static std::vector<float> signal(unsigned n,unsigned ch){
    std::vector<float> a(n*ch);
    for(unsigned i=0;i<n;++i){
        double t=double(i)/48000;
        float x=.19f*std::sin(2*std::numbers::pi*137*t)+.13f*std::sin(2*std::numbers::pi*390*t)+.07f*std::sin(2*std::numbers::pi*1270*t);
        for(unsigned c=0;c<ch;++c)a[i*ch+c]=c?-.5f*x:x;
    }
    return a;
}
static std::vector<float> run(OpusLab& lab,const std::vector<float>& in,unsigned ch,unsigned block){
    auto out=in;
    std::vector<float> l(block),r(block);
    for(unsigned i=0;i<in.size()/ch;){
        unsigned n=std::min(block,unsigned(in.size()/ch)-i);
        for(unsigned j=0;j<n;++j){l[j]=in[(i+j)*ch];if(ch==2)r[j]=in[(i+j)*ch+1];}
        float* p[]={l.data(),r.data()};
        lab.process(p,n);
        for(unsigned j=0;j<n;++j){out[(i+j)*ch]=l[j];if(ch==2)out[(i+j)*ch+1]=r[j];}i+=n;
    }
    return out;
}
int main(){
    OpusLabSettings cfg;cfg.voice=true;cfg.bandwidth=2;cfg.bitrate_kbps=24;
    cfg.drop_period=5;cfg.drop_burst=2;cfg.fec=true;cfg.mix=1;
    auto input=signal(48000*3,1);
    OpusLab one(1,cfg),many(1,cfg);
    CHECK(one.latency_samples()>1920&&one.latency_samples()<2400);
    auto a=run(one,input,1,1),b=run(many,input,1,317);
    CHECK(a==b);
    auto stats=one.stats();
    CHECK(stats.encoded==150&&stats.lost==59&&stats.errors==0);
    CHECK(stats.plc+stats.fec==59&&stats.plc>0&&stats.fec>0);
    CHECK(std::all_of(a.begin(),a.end(),[](float x){return std::isfinite(x)&&std::abs(x)<=1.f;}));
    CHECK(std::any_of(a.begin()+one.latency_samples()+960,a.end(),[](float x){return std::abs(x)>.01f;}));
    cfg.mix=0;
    OpusLab dry(2,cfg);
    auto stereo=signal(48000,2);
    auto d=run(dry,stereo,2,777);
    auto delay=dry.latency_samples()*2;
    CHECK(std::all_of(d.begin(),d.begin()+delay,[](float x){return x==0;}));
    CHECK(std::equal(stereo.begin(),stereo.end()-delay,d.begin()+delay));
    cfg.drop_period=0;cfg.drop_burst=0;cfg.fec=false;cfg.mix=1;cfg.neural=0;cfg.bwe=false;
    OpusLab vanilla(1,cfg);
    auto old=run(vanilla,input,1,480);
    // The independent BWE switch must work with the conventional
    // enhancement selection, without enabling LACE or NoLACE.
    cfg.bwe=true;
    OpusLab bwe_only(1,cfg);
    auto extended=run(bwe_only,input,1,480);
    CHECK(bwe_only.stats().errors==0);
    CHECK(extended!=old);
    bwe_only.reset();
    CHECK(run(bwe_only,input,1,317)==extended);
    cfg.neural=7;cfg.bwe=true;
    OpusLab enhanced(1,cfg);
    auto newer=run(enhanced,input,1,480);
    CHECK(enhanced.stats().errors==0&&newer!=old);
    double energy=0,delta=0;
    for(size_t i=48000;i<newer.size();++i){double diff=newer[i]-old[i];delta+=diff*diff;energy+=newer[i]*newer[i];}
    CHECK(energy>1&&delta>1e-4);
    cfg.mix=1;cfg.neural=0;cfg.bwe=false;
    OpusLab reset(1,cfg);run(reset,input,1,317);reset.reset();
    OpusLab fresh(1,cfg);CHECK(run(reset,input,1,317)==run(fresh,input,1,317));
    std::printf("OPUS_LAB_PASS latency=%u encoded=%llu lost=%llu plc=%llu fec=%llu neural_delta=%g\n",one.latency_samples(),
        (unsigned long long)stats.encoded,(unsigned long long)stats.lost,(unsigned long long)stats.plc,(unsigned long long)stats.fec,delta);
}
