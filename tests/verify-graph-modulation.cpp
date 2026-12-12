#include "framework/dsp/graph_json.hpp"
#include <cstdio>
#include <cmath>
using namespace hyperdsp;
int main(){
    GraphSpec s{{{"gain",{},{{-1,1}}},{"gain",{},{{0,1}}}},1};
    s.controls={{"level","Level",.5,{{0,"gain_db",-12,0},{1,"gain_db",-12,0}}}};
    s.routes={{"level",{1,-1,0,2,.5,10,100,0},"",""}};
    std::string error;
    auto one=PreparedGraph::prepare(s,48000,2,error),block=PreparedGraph::prepare(s,48000,2,error);
    if(!one||!block){std::printf("%s\n",error.c_str());return 1;}
    double low=1,high=0,err=0;
    for(unsigned k=0;k<128;++k){
        std::array<float,777> x{},y{};x.fill(.4f);y.fill(-.16f);float* p[]={x.data(),y.data()};block->process(p,2,x.size());
        for(unsigned i=0;i<x.size();++i){
            float l=.4f,r=-.16f;float* q[]={&l,&r};one->process(q,2,1);
            err=std::max(err,double(std::abs(l-x[i])));err=std::max(err,double(std::abs(r-y[i])));
            if(k>20){low=std::min(low,double(l));high=std::max(high,double(l));}
        }
    }
    bool ok=err<1e-6&&low<.027&&high>.38&&high<=.40001;
    auto invalid=s;invalid.routes[0].control="missing";ok=ok&&!PreparedGraph::prepare(invalid,48000,2,error);
    invalid=s;invalid.routes[0].config.amount=2;ok=ok&&!PreparedGraph::prepare(invalid,48000,2,error);
    invalid=s;invalid.routes[0].config.source=21;ok=ok&&!PreparedGraph::prepare(invalid,48000,2,error);
    s.controls[0].initial=0;s.routes={{"level",{6,-1,0,1,1,10,100,0},"fixture","Speech"}};
    auto external=PreparedGraph::prepare(s,48000,2,error);
    if(!external)return 2;
    external->external_values({.5,0,0,0});
    float l=0,r=0;float* q[]={&l,&r};
    for(unsigned i=0;i<2400;++i){l=.4;r=-.16;external->process(q,2,1);}
    double active=l;
    external->external_values({0,0,0,0});
    for(unsigned i=0;i<2400;++i){l=.4;r=-.16;external->process(q,2,1);}
    ok=ok&&std::abs(active-.1004755)<1e-5&&std::abs(l-.0252383)<1e-5;
    s.routes={{"level",{11,-1,0,1,1,10,100,0},"",""}};
    ok=ok&&!PreparedGraph::prepare(s,48000,2,error);
    s.routes[0].channel="fixture-audio-uuid";
    auto side=PreparedGraph::prepare(s,48000,2,error);
    if(!side)return 4;
    side->external_values({.5,0,0,0});
    for(unsigned i=0;i<2400;++i){l=.4;r=-.16;side->process(q,2,1);}
    ok=ok&&std::abs(l-active)<1e-5;
    s.routes={{"level",{12,-1,0,1,1,10,100,0},"",""}};
    auto crowd=PreparedGraph::prepare(s,48000,2,error);
    bool crowd_ok=bool(crowd);
    if(crowd){
        crowd->external_values({.5,0,0,0});
        for(unsigned i=0;i<2400;++i){l=.4;r=-.16;crowd->process(q,2,1);}
        crowd_ok=std::abs(l-active)<1e-5;
    }
    std::printf("CROWD_GRAPH pass=%d\n",crowd_ok);ok=ok&&crowd_ok;
    // A channel-free chorus lane must drive the same bounded graph macro.
    s.routes={{"level",{17,-1,0,1,1,10,100,0},"",""}};
    auto chorus=PreparedGraph::prepare(s,48000,2,error);
    if(!chorus){std::printf("MUSIC_GRAPH rejected: %s\n",error.c_str());return 5;}
    chorus->external_values({.5,0,0,0});
    for(unsigned i=0;i<2400;++i){l=.4;r=-.16;chorus->process(q,2,1);}
    ok=ok&&std::abs(l-active)<1e-5;
    s.routes={{"level",{2,-1,0,1,1,1,10,0},"",""}};
    auto env=PreparedGraph::prepare(s,48000,2,error);
    if(!env)return 3;
    for(unsigned i=0;i<2400;++i){l=.5;r=0;env->process(q,2,1);}
    ok=ok&&std::abs(l-.1255943)<1e-4;
    // A base trim edit on a mapped node must not reset LFO phase, or be
    // overwritten by the next control quantum. Compare with an uninterrupted
    // identical modulated filter and account for only the output gain ramp.
    GraphSpec live_spec{{{"native:hyperdsp_native_filter:1",{},{{-1,1}}}},0};
    live_spec.controls={{"cutoff","Cutoff",.5,{{0,"frequency",300,4000}}}};
    live_spec.routes={{"cutoff",{1,-1,0,3,.4,10,100,0},"",""}};
    auto ref=PreparedGraph::prepare(live_spec,48000,1,error),live=PreparedGraph::prepare(live_spec,48000,1,error);
    bool retained=ref&&live;
    if(retained){
        auto edited=live_spec;edited.nodes[0].params["output_db"]=-6;
        PreparedGraph::ParameterSnapshot target{};
        retained&=PreparedGraph::prepare_parameter_patch(live_spec,edited,live->parameter_snapshot(),target,error);
        double energy=0,delta=0;
        for(unsigned i=0;i<20000;++i){
            if(i==2000)live->apply_validated_parameters(target);
            float a=.2f*std::sin(.19f*i),b=a;float* pa[]={&a},*pb[]={&b};
            ref->process(pa,1,1);live->process(pb,1,1);
            if(i>=2480){energy+=double(a)*a;delta=std::max(delta,double(std::abs(b-a*std::pow(10.f,-6.f/20))));}
        }
        retained&=energy>1&&delta<2e-6;
        std::printf("GRAPH_PATCH_MOD energy=%g error=%g pass=%d\n",energy,delta,retained);
    }
    ok&=retained;
    const std::string prefix=R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]}],"output":0,"controls":[{"id":"level","name":"Level","default":0.5,"bindings":[{"node":0,"parameter":"gain_db","low":-12,"high":0}]}],"routes":[{"control":"level","source":1,"shape":4,"amount":0.5)";
    auto raw=[&](const std::string& formula){return prefix+",\"formula\":\""+formula+"\"}]}";};
    GraphSpec formula;
    bool formula_ok=graph_json::parse(raw("0.5"),formula,error);
    auto prepared=formula_ok?PreparedGraph::prepare(formula,48000,2,error):nullptr;
    formula_ok=bool(prepared);
    if(prepared){
        for(unsigned i=0;i<2400;++i){l=.4;r=-.16;prepared->process(q,2,1);}
        formula_ok=std::abs(l-.4*std::pow(10.,-3./20))<1e-5;
    }
    for(auto f:{"sqrt(-1)","1/0","unknown",""}){GraphSpec bad;formula_ok=formula_ok&&!graph_json::parse(raw(f),bad,error);}
    GraphSpec missing;formula_ok=formula_ok&&!graph_json::parse(prefix+"}]}",missing,error);
    GraphSpec oversized;formula_ok=formula_ok&&!graph_json::parse(raw(std::string(257,'1')),oversized,error);
    std::printf("GRAPH_FORMULA pass=%d rms_sample=%g error=%s\n",formula_ok,l,error.c_str());ok&=formula_ok;

    std::printf("GRAPH_MOD low=%g high=%g partition=%g external=%g fallback=%g envelope=%g pass=%d\n",low,high,err,active,.0252383,l,ok);return ok?0:1;
}
