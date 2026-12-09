#include "framework/dsp/graph_preview.hpp"
#include "framework/dsp/graph_audition.hpp"
#include <cstdio>
using namespace hyperdsp;
int main(int argc,char** argv){
    if(argc!=2)return 2;
    const std::string id=std::string("lv2:")+argv[1]+"\turn:hyperdsp:lv2:gain";
    std::string error;std::vector<std::string> allowed{id};
    GraphSpec s{{{id,{{"gain",.5}},{{-1,1}}}},0};
    GraphRuntime g;
    if(g.replace(s,48000,2,error)||!g.replace(s,48000,2,error,allowed)){
        std::fprintf(stderr,"LV2 prepare: %s\n",error.c_str());return 3;
    }
    auto measure=[&](double expected){
        std::array<float,317> l{},r{};l.fill(.4f);r.fill(-.16f);float* p[]={l.data(),r.data()};
        g.process(p,2,l.size());
        for(unsigned i=0;i<l.size();++i)if(std::abs(l[i]-.4*expected)>1e-6||std::abs(r[i]+.16*expected)>1e-6)return false;
        return true;
    };
    bool ok=measure(.5);
    auto bad=s;bad.nodes[0].params["gain"]=9;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    bad=s;bad.nodes[0].params["mode"]=0;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    bad=s;bad.nodes[0].params["scaled"]=12000;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    bad=s;bad.nodes[0].params["meter"]=1;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    bad=s;bad.nodes[0].params["fault"]=.5;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    bad=s;bad.bypass_racks={{0}};
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    bad=s;bad.nodes[0].clap_state="not an LV2 state";
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(.5);
    s.controls={{"level","Level",.25,{{0,"gain",0,2}}}};
    auto graph=PreparedGraph::prepare(s,48000,2,error,allowed);
    if(!graph)return 4;
    float l=.4f,r=-.16f;float* p[]={&l,&r};
    graph->process(p,2,1);
    ok=ok&&!graph->latency_known()&&std::abs(l-.2)<1e-6;
    ok=ok&&graph->set_controls({{"level",.75}},error);
    l=.4f;r=-.16f;graph->process(p,2,1);
    ok=ok&&std::abs(l-.6)<1e-6&&measure(.5);
    auto cvSpec=s;cvSpec.controls={{"voltage","CV",.25,{{0,"cv",-1,1}}}};
    auto cvGraph=PreparedGraph::prepare(cvSpec,48000,2,error,allowed);
    if(!cvGraph)return 5;
    l=.4f;r=-.16f;cvGraph->process(p,2,1);
    ok=ok&&std::abs(l-.1)<1e-6&&std::abs(r+.04)<1e-6;
    ok=ok&&cvGraph->set_controls({{"voltage",.75}},error);
    l=.4f;r=-.16f;cvGraph->process(p,2,1);
    ok=ok&&std::abs(l-.3)<1e-6&&std::abs(r+.12)<1e-6;
    auto raw=[&](const char* key,double value){
        auto* j=json_pack("{s:i,s:i,s:[{s:s,s:{s:f},s:[{s:i,s:i}]}]}","schema",1,"output",0,"nodes",
           "effect",id.c_str(),"params",key,value,"inputs","source",-1,"weight",1);
        char* bytes=json_dumps(j,JSON_COMPACT);std::string out=bytes;std::free(bytes);json_decref(j);return out;
    };
    auto json=raw("gain",.5);
    auto preview=preview_graph(json,48000,2,1000,-12,allowed);
    auto audition=audition_graph(json,48000,2,AuditionSignal::Sine,1000,-12,{},allowed);
    ok=ok&&preview.ok&&!preview.linear&&!preview.latency_known&&std::abs(preview.output_rms_db-preview.input_rms_db+6.0206)<.001;
    ok=ok&&audition.ok&&!audition.latency_known&&audition.wet.size()==audition.dry.size()&&!audition.wet.empty();
    for(size_t i=0;i<audition.wet.size();++i)if(std::abs(audition.wet[i]-.5f*audition.dry[i])>1e-7)ok=false;
    ok=ok&&!preview_graph(json,48000,2,1000,-12).ok&&!audition_graph(json,48000,2,AuditionSignal::Sine,1000,-12,{}).ok;
    auto fault=raw("fault",1);
    ok=ok&&!preview_graph(fault,48000,2,1000,-12,allowed).ok&&!audition_graph(fault,48000,2,AuditionSignal::Sine,1000,-12,{},allowed).ok;
    std::printf("LV2_GRAPH_PASS=%d preview=%d audition=%d\n",ok,preview.ok,audition.ok);return ok?0:1;
}
