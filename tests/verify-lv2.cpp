#include "framework/dsp/lv2_engine.hpp"
#include <array>
#include <cstdio>
#include <cmath>
#include <vector>
using namespace hyperdsp;
int main(int argc,char** argv){
    if(argc<3)return 2;
    const std::string bundle=argv[1],uri=argv[2],key=argc>3?argv[3]:"gain";
    double value=argc>4?std::stod(argv[4]):.5,expected=argc>5?std::stod(argv[5]):.5;
    Lv2Engine e;
    std::string error;
    if(e.open(bundle,"urn:hyperdsp:nonexistent",48000,2,error))return 3;
    if(!e.open(bundle,uri,48000,2,error)){std::fprintf(stderr,"%s\n",error.c_str());return 4;}
    auto index=e.find(key);
    if(index<0||!e.valid(unsigned(index),value)||e.valid(unsigned(index),NAN)||e.valid(unsigned(index),1e20))return 5;
    e.set(unsigned(index),value);
    std::array<float,317> l{},r{};l.fill(.4f);r.fill(-.2f);float* p[]={l.data(),r.data()};
    e.process(p,2,l.size());
    for(unsigned j=0;j<l.size();++j)if(std::abs(l[j]-.4*expected)>1e-5||std::abs(r[j]+.2*expected)>1e-5)return 6;
    if(e.failed())return 7;
    Lv2Engine other;
    if(!other.open(bundle,uri,44100,1,error))return 8;
    l.fill(.4f);r.fill(-.2f);other.process(p,1,317);
    if(std::abs(l[0]-.4)>1e-5||r[0]!=-.2f)return 9;
    l.fill(.4f);r.fill(-.2f);e.process(p,2,317);
    if(std::abs(l[0]-.4*expected)>1e-5)return 10;
    std::printf("LV2_PCM_PASS=1 gain=%g left=%g right=%g\n",value,l[0],r[0]);
    if(uri=="urn:hyperdsp:lv2:gain"){
        for(bool voltage:{false,true}){
            auto ramp=[&](unsigned block){
                Lv2Engine f;
                if(!f.open(bundle,uri,48000,2,error))return std::vector<float>{};
                int gain=f.find("gain"),cv=f.find("cv");
                f.set(gain,.5);float a=.4f,b=-.2f;float* p[]={&a,&b};f.process(p,2,1);
                if(std::abs(a-.2f)>1e-6)return std::vector<float>{};
                std::vector<float> l(960,.4f),r(960,-.2f);
                for(unsigned i=0;i<l.size();){
                    f.set(voltage?cv:gain,1);
                    unsigned n=std::min(block,unsigned(l.size())-i);float* q[]={l.data()+i,r.data()+i};f.process(q,2,n);i+=n;
                }
                double error=0;
                for(unsigned i=0;i<l.size();++i){
                    const float progress=std::min(1.f,float(voltage?i+1:i/16*16+8)/480);
                    const float expected=.2f*(1+progress);
                    error=std::max({error,double(std::abs(l[i]-expected)),double(std::abs(r[i]+.5f*expected))});
                }
                std::printf("LV2_PORT_RAMP cv=%d block=%u error=%g\n",voltage,block,error);
                if(error>1e-6||f.failed())return std::vector<float>{};
                return l;
            };
            const auto a=ramp(1),b=ramp(73),c=ramp(1024);
            if(a.empty()||a!=b||a!=c)return 27;
        }
        Lv2Engine capture;
        if(!capture.open(bundle,uri,48000,2,error))return 22;
        capture.set(capture.find("latch"),.5);
        l.fill(.4f);r.fill(-.2f);capture.process(p,2,317);
        capture.set(capture.find("latch"),0);
        auto state=capture.snapshot(error);
        if(!state||state->empty())return 22;
        Lv2Engine restored;
        if(!restored.open(bundle,uri,48000,2,error)||!restored.restore_state(*state,error))return 23;
        l.fill(.4f);r.fill(-.2f);restored.process(p,2,317);
        if(std::abs(l[0]-.2f)>1e-6||std::abs(r[0]+.1f)>1e-6)return 24;
        auto truncated=*state;truncated.pop_back();
        Lv2Engine invalid;
        if(!invalid.open(bundle,uri,48000,2,error)||invalid.restore_state(truncated,error))return 25;
        capture.set(capture.find("latch"),2);
        for(int i=0;i<3;++i){l.fill(.4f);r.fill(-.2f);capture.process(p,2,317);}
        if(capture.snapshot(error))return 26;
        Lv2Engine rejected;
        if(rejected.open(bundle,"urn:hyperdsp:lv2:unsupported",48000,2,error)||error.find("required")==error.npos)return 11;
        int cv=e.find("cv");
        if(cv<0||e.find("cv_out")>=0||e.find("sidechain")>=0||!e.valid(cv,-.5,true)||e.valid(cv,2))return 20;
        e.set(cv,-.5);for(int k=0;k<3;++k){l.fill(.4f);r.fill(-.2f);e.process(p,2,317);}
        for(unsigned i=0;i<317;++i)if(std::abs(l[i]-.1f)>1e-6||std::abs(r[i]+.05f)>1e-6)return 21;
        e.set(cv,0);
        int scaled=e.find("scaled"),mode=e.find("mode");
        if(scaled<0||mode<0||!e.valid(scaled,.0001)||!e.valid(scaled,.125,true)||
           e.valid(scaled,12000)||!e.valid(mode,-1)||!e.valid(mode,.5)||e.valid(mode,0)||e.valid(mode,.5,true))return 17;
        e.set(scaled,.125);e.set(mode,-1);
        for(int k=0;k<3;++k){l.fill(.4f);r.fill(-.2f);e.process(p,2,317);}
        if(std::abs(l[0]-.05f)>1e-6||std::abs(r[0]+.025f)>1e-6)return 18;
        other.set(other.find("scaled"),.125);other.set(other.find("mode"),2);
        for(int k=0;k<3;++k){l.fill(.4f);other.process(p,1,317);}
        if(std::abs(l[0]-.4f)>1e-6)return 19;
        e.set(scaled,.25);e.set(mode,.5);
        int fault=e.find("fault");
        if(e.find("freewheel")>=0||fault<0||e.valid(fault,.5)||e.valid(fault,1,true))return 12;
        for(int k=0;k<3;++k){l.fill(NAN);r.fill(.2f);e.process(p,2,317);}
        if(l[0]!=0||std::abs(r[0]-.1f)>1e-6||e.failed())return 13;
        e.set(fault,1);l.fill(.4f);r.fill(.2f);e.process(p,2,317);
        if(e.failed())return 14;
        for(unsigned j=0;j<317;++j)if(l[j]!=0||r[j]!=0)return 15;
        // Non-finite output is sanitized per sample, not latched:
        // clearing the fault recovers on the same instance.
        e.set(fault,0);l.fill(.4f);r.fill(.2f);e.process(p,2,317);
        if(std::abs(l[0]-.2f)>1e-6||std::abs(r[0]-.1f)>1e-6||e.failed())return 16;
        std::printf("LV2_FAULT_PASS=1\n");
    }
    return 0;
}
