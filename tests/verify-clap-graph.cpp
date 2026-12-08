#include "framework/dsp/effect_graph.hpp"
#include <cstdio>
#include <cmath>
#include <thread>
using namespace hyperdsp;
int main(int argc,char** argv){
    if(argc!=3)return 2;
    std::string id=std::string("clap:")+argv[1]+"\t"+argv[2],error;
    std::vector<std::string> allowed{id};
    GraphSpec s{{{id,{{"param_17",.5}},{{-1,1}}}},0};
    GraphRuntime g;
    if(g.replace(s,48000,2,error)||!g.replace(s,48000,2,error,allowed)){
        std::fprintf(stderr,"Admission/prepare failed: %s\n",error.c_str());return 3;
    }
    auto measure=[&](GraphRuntime& graph,double expected){
        float l=.4f,r=-.16f;float* p[]={&l,&r};
        std::thread audio([&]{graph.process(p,2,1);});audio.join();
        return std::abs(l-.4*expected)<1e-6&&std::abs(r+.16*expected)<1e-6;
    };
    bool ok=measure(g,.5);
    auto bad=s;bad.nodes[0].params["param_17"]=9;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(g,.5);
    bad=s;bad.nodes[0].params["param_99"]=1;
    ok=ok&&!g.replace(bad,48000,2,error,allowed)&&measure(g,.5);
    ok=ok&&!g.replace(s,48000,1,error,allowed)&&measure(g,.5);
    GraphRuntime other;ok=ok&&other.replace(s,48000,2,error,allowed)&&measure(other,.5);
    s.nodes[0].params["param_17"]=1.5;
    ok=ok&&g.replace(s,48000,2,error,allowed)&&measure(g,1.5)&&measure(other,.5);
    s.nodes[0].params.clear();
    s.controls={{"level","Level",.25,{{0,"param_17",0,2}}}};
    auto graph=PreparedGraph::prepare(s,48000,2,error,allowed);
    if(!graph){std::fprintf(stderr,"Macro prepare failed: %s\n",error.c_str());return 4;}
    float l=.4f,r=-.16f;float* p[]={&l,&r};
    graph->process(p,2,1);ok=ok&&std::abs(l-.2)<1e-6;
    ok=ok&&graph->set_controls({{"level",.75}},error);
    l=.4f;r=-.16f;graph->process(p,2,1);ok=ok&&std::abs(l-.6)<1e-6;
    GraphSpec restart{{{id,{{"param_18",1}},{{-1,1}}}},0};
    auto failed=PreparedGraph::prepare(restart,48000,2,error,allowed);
    if(!failed)return 5;
    l=.4f;r=-.16f;failed->process(p,2,1);
    ok=ok&&l==0&&r==0&&failed->external_failed();
    std::printf("CLAP_GRAPH_PASS=%d\n",ok);return ok?0:1;
}
