#include "framework/dsp/effect_graph.hpp"
#include <cstdio>
#include <cmath>
using namespace hyperdsp;
int main(int argc,char** argv){
    if(argc!=2)return 2;
    const std::string mono=std::string("ladspa:")+argv[1]+"\tamp_mono",stereo=std::string("ladspa:")+argv[1]+"\tamp_stereo";
    GraphSpec s{{{mono,{{"port_0",.5}},{{-1,1}}},{"gain",{{"gain_db",-6}},{{0,1}}}},1};
    GraphRuntime g;std::string error;bool ok=!g.replace(s,48000,2,error);
    std::vector<std::string> allowed{mono,stereo};
    ok=ok&&g.replace(s,48000,2,error,allowed)&&g.latency()==0;
    float l=.4f,r=-.16f;float* p[]={&l,&r};g.process(p,2,1);
    ok=ok&&std::abs(l-.1002374)<1e-5&&std::abs(r+.04009497)<1e-5;
    auto bad=s;bad.nodes[0].params["port_999"]=1;ok=ok&&!g.replace(bad,48000,2,error,allowed);
    bad=s;bad.nodes[0].params["port_0"]=-1;ok=ok&&!g.replace(bad,48000,2,error,allowed);
    bad=s;bad.nodes[0].effect=stereo;ok=ok&&!g.replace(bad,48000,1,error,allowed);
    l=.4;r=-.16;g.process(p,2,1);ok=ok&&std::abs(l-.1002374)<1e-5;
    s.nodes[0].effect=stereo;s.nodes[0].params={{"port_0",.5},{"mix",.5}};
    s.nodes[1]={"native:hyperdsp_spectral_filter:1",{{"range",0}},{{0,1}}};
    s.nodes.push_back({"gain",{},{{1,1},{-1,-.75}}});s.output=2;
    ok=ok&&g.replace(s,48000,2,error,allowed)&&g.latency()==1024;
    double peak=0;
    for(unsigned i=0;i<6000;++i){l=.4f*std::sin(.071*i);r=-.4f*l;g.process(p,2,1);peak=std::max(peak,double(std::max(std::abs(l),std::abs(r))));}
    ok=ok&&peak<1e-6;
    // Continuous port ramp uses a shared 16-sample control clock,
    // independent of callback partitioning; new instances start at target.
    auto ramp=[&](unsigned block){
        LadspaEngine engine;
        if(!engine.open(argv[1],"amp_mono",48000,2,[&](auto& e){
            e.modulation.reset(48000,MixSettings::from(1,0,0));
            e.set_control(e.controls.front(),.5f);return true;
        }))return std::vector<float>{};
        float l=.4f,r=-.2f;float* p[]={&l,&r};engine.process(p,2,1);
        if(std::abs(l-.2f)>1e-6)return std::vector<float>{};
        std::vector<float> left(960,.4f),right(960,-.2f);
        for(unsigned i=0;i<left.size();){
            engine.set_control(engine.controls.front(),1.f);
            unsigned n=std::min(block,unsigned(left.size())-i);float* q[]={left.data()+i,right.data()+i};engine.process(q,2,n);i+=n;
        }
        double error=0;for(unsigned i=0;i<left.size();++i){
            const float expected=.4f*(.5f+.5f*std::min(1.f,float(i/16*16)/480));
            error=std::max({error,double(std::abs(left[i]-expected)),double(std::abs(right[i]+.5f*expected))});
        }
        std::printf("LADSPA_PORT_RAMP block=%u error=%g\n",block,error);
        if(error>1e-6)return std::vector<float>{};
        return left;
    };
    const auto rampOne=ramp(1),rampOdd=ramp(73),rampLarge=ramp(1024);
    ok=ok&&!rampOne.empty()&&rampOne==rampOdd&&rampOne==rampLarge;
    LadspaEngine retarget;
    if(!retarget.open(argv[1],"amp_mono",44100,2,[&](auto& e){
        e.modulation.reset(44100,MixSettings::from(1,0,0));e.set_control(e.controls.front(),.5f);return true;
    }))return 4;
    auto sample=[&]{float a=.4f,b=-.2f;float* q[]={&a,&b};retarget.process(q,2,1);return a;};
    sample();retarget.set_control(retarget.controls.front(),1);
    for(unsigned i=0;i<123;++i)sample();
    retarget.set_control(retarget.controls.front(),.25f);
    const float from=.5f+.5f*123/441;
    for(unsigned i=0;i<500;++i){
        const float expected=.4f*(from+(.25f-from)*std::min(1.f,float(i/16*16)/441));
        // Last segment is shortened to end exactly at sample 441.
        if(std::abs(sample()-(i>=441?.1f:expected))>1e-6)return 5;
    }
    GraphSpec macro{{{mono,{},{{-1,1}}},{"gain",{},{{0,1}}}},1};
    macro.controls={{"level","Level",.5,{{0,"port_0",0,1},{1,"gain_db",-12,0}}}};
    auto prepared=PreparedGraph::prepare(macro,48000,2,error,allowed);
    if(!prepared)return 3;
    l=.4;r=-.16;prepared->process(p,2,1);
    ok=ok&&std::abs(l-.1002374)<1e-5;
    ok=ok&&prepared->set_controls({{"level",1}},error);
    for(unsigned i=0;i<1024;++i){l=.4;r=-.16;prepared->process(p,2,1);}
    ok=ok&&std::abs(l-.4)<1e-5&&std::abs(r+.16)<1e-5;
    macro.controls[0].bindings[0].low=-1;
    ok=ok&&!PreparedGraph::prepare(macro,48000,2,error,allowed);
    std::printf("LADSPA_MACRO final=%g pass=%d\n",l,ok);
    std::printf("LADSPA_GRAPH cancellation=%g pass=%d error=%s\n",peak,ok,error.c_str());return ok?0:1;
}
