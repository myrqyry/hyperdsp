#include "framework/dsp/faust_effect.hpp"
#include <array>
#include <cmath>
#include <cstdio>
using namespace hyperdsp;
int main(){
    auto effect=FaustEffect::compile("process = _ * hslider(\"Gain\",0.5,0,2,0.01);","",48000,2);
    if(effect->controls().size()!=1||effect->controls()[0].label!="Gain"||effect->controls()[0].initial!=.5f)return 1;
    std::array<float,777> l{},r{};l.fill(.4f);r.fill(-.2f);
    float* p[]={l.data(),r.data()};std::array<float,64> controls{};controls[0]=1.5f;
    effect->process(p,2,l.size(),controls);
    for(unsigned i=0;i<l.size();++i)if(std::abs(l[i]-.6f)>1e-6||std::abs(r[i]+.3f)>1e-6)return 2;
    auto render=[](unsigned rate,unsigned block){
        auto f=FaustEffect::compile("process = _ * hslider(\"Gain\",0.5,0,2,0.01);","",rate,2);
        std::array<float,64> values{};values[0]=.5f;
        float a=.4f,b=-.2f;float* p[]={&a,&b};f->process(p,2,1,values);
        if(std::abs(a-.2f)>1e-6)return std::vector<float>{};
        const unsigned n=rate/100;std::vector<float> l(2*n,.4f),r(2*n,-.2f);
        values[0]=1.5f;
        for(unsigned i=0;i<l.size();){unsigned count=std::min(block,unsigned(l.size())-i);float* q[]={l.data()+i,r.data()+i};f->process(q,2,count,values);i+=count;}
        double error=0;
        for(unsigned i=0;i<l.size();++i){
            const unsigned qs=i/16*16,qq=std::min(16u,n-qs);
            float expected=.4f*(.5f+std::min(1.f,float(qs+qq/2)/n));
            if(i>=n)expected=.6f;
            error=std::max({error,double(std::abs(l[i]-expected)),double(std::abs(r[i]+.5f*expected))});
        }
        std::printf("FAUST_RAMP rate=%u block=%u error=%g\n",rate,block,error);
        return error<1e-6?l:std::vector<float>{};
    };
    for(unsigned rate:{44100u,48000u,96000u}){
        const auto a=render(rate,1),b=render(rate,73),c=render(rate,1024);
        if(a.empty()||a!=b||a!=c)return 5;
    }
    for(const char* code:{"process = _ * checkbox(\"Gate\");","process = _ * hslider(\"Mode\",0,0,2,1);"}){
        auto f=FaustEffect::compile(code,"",48000,2);
        std::array<float,64> v{};float a=.4f,b=-.2f;float* q[]={&a,&b};f->process(q,2,1,v);
        if(a!=0||b!=0)return 6;
        a=.4f;b=-.2f;v[0]=1;f->process(q,2,1,v);
        if(a!=.4f||b!=-.2f)return 7;
    }
    auto stereo=FaustEffect::compile("process = _,_ : _,_;","",48000,2);
    stereo->process(p,2,l.size(),controls);
    if(std::abs(l[0]-.6f)>1e-6||std::abs(r[0]+.3f)>1e-6)return 3;
    auto rejected=[](const char* source){try{FaustEffect::compile(source,"",48000,2);return false;}catch(const std::exception&){return true;}};
    if(!rejected("this is not Faust")||!rejected("process=0;")||!rejected("process=_,_,_;"))return 4;
    std::puts("FAUST_EFFECT live compile, parameters, channel replication and rejection passed");
}
