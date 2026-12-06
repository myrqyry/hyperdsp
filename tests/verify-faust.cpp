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
    auto stereo=FaustEffect::compile("process = _,_ : _,_;","",48000,2);
    stereo->process(p,2,l.size(),controls);
    if(std::abs(l[0]-.6f)>1e-6||std::abs(r[0]+.3f)>1e-6)return 3;
    auto rejected=[](const char* source){try{FaustEffect::compile(source,"",48000,2);return false;}catch(const std::exception&){return true;}};
    if(!rejected("this is not Faust")||!rejected("process=0;")||!rejected("process=_,_,_;"))return 4;
    std::puts("FAUST_EFFECT live compile, parameters, channel replication and rejection passed");
}
