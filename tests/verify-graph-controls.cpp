#include "framework/dsp/effect_graph.hpp"
#include <cstdio>
#include <cmath>
#include <vector>
using namespace hyperdsp;
int main(){
    GraphSpec s{{{"gain",{},{{-1,1}}},{"native:hyperdsp_color_filter:3",{{"drive",0}},{{0,1}}}},1};
    s.controls={{"intensity","Intensity",.5,{{0,"gain_db",-12,0},{1,"drive",0,12}}}};
    std::string error;auto g=PreparedGraph::prepare(s,48000,2,error);
    if(!g){std::printf("%s\n",error.c_str());return 1;}
    float l=.2,r=-.08;float* p[]={&l,&r};
    g->process(p,2,1);
    bool ok=std::abs(l-.2)<1e-5&&std::abs(r+.08)<1e-5;
    ok=ok&&g->set_controls({{"intensity",1}},error);
    for(unsigned i=0;i<1024;++i){l=.2;r=-.08;g->process(p,2,1);}
    ok=ok&&std::abs(l-.796214)<1e-5&&std::abs(r+.318486)<1e-5;
    ok=ok&&!g->set_controls({{"intensity",1.1}},error);
    l=.2;r=-.08;g->process(p,2,1);ok=ok&&std::abs(l-.796214)<1e-5;
    auto bad=s;bad.controls[0].bindings[1].high=100;
    ok=ok&&!PreparedGraph::prepare(bad,48000,2,error);
    bad=s;bad.controls[0].bindings[1].parameter="oversample";
    ok=ok&&!PreparedGraph::prepare(bad,48000,2,error);
    bad=s;bad.controls.push_back({"other","Other",0,{{0,"gain_db",0,6}}});
    ok=ok&&!PreparedGraph::prepare(bad,48000,2,error);
    bad=s;bad.controls[0].bindings.push_back({0,"unknown",0,1});
    ok=ok&&!PreparedGraph::prepare(bad,48000,2,error);
    bad=s;bad.controls[0].id="bad id";
    ok=ok&&!PreparedGraph::prepare(bad,48000,2,error);
    bad=s;bad.controls[0].bindings[0].node=99;
    ok=ok&&!PreparedGraph::prepare(bad,48000,2,error);
    auto restored=PreparedGraph::prepare(s,48000,2,error,{},{{"intensity",1}});
    if(!restored)return 3;
    l=.2;r=-.08;restored->process(p,2,1);ok=ok&&std::abs(l-.796214)<1e-5;
    // Live macro edits must not reset the delay line or change fixed latency.
    GraphSpec delay{{{"native:hyperdsp_time_filter:1",{{"delay_ms",100},{"feedback",0},{"mix",1}},{{-1,1}}}},0};
    delay.controls={{"level","Level",0,{{0,"output_db",0,-6}}}};
    auto echo=PreparedGraph::prepare(delay,48000,1,error);
    if(!echo)return 2;
    double impulse=0;
    for(unsigned i=0;i<5000;++i){
        if(i==1000)ok=ok&&echo->set_controls({{"level",1}},error);
        l=i==0?1:0;echo->process(p,1,1);if(i==4800)impulse=l;
    }
    ok=ok&&std::abs(impulse-.501187)<1e-5;
    auto transitioning_echo=PreparedGraph::prepare(delay,48000,1,error);
    if(!transitioning_echo)return 4;
    double morphed_impulse=0;
    auto echo_target=transitioning_echo->control_snapshot();echo_target[0]=1;
    for(unsigned i=0;i<5000;++i){
        if(i==1000)transitioning_echo->apply_validated_controls(echo_target,2400);
        l=i==0?1:0;transitioning_echo->process(p,1,1);
        if(i==4800)morphed_impulse=l;
    }
    ok=ok&&std::abs(morphed_impulse-.501187)<1e-5;
    std::printf("GRAPH_MORPH_DELAY preserved=%g\n",morphed_impulse);
    // Same prepared graph, sample-clocked transition, no restart when
    // the same control packet is consumed again at a host block boundary.
    GraphSpec morph{{{"gain",{},{{-1,1}}}},0};
    morph.controls={{"level","Level",0,{{0,"gain_db",-12,0}}}};
    auto render=[&](unsigned block){
        auto graph=PreparedGraph::prepare(morph,48000,1,error);
        std::vector<float> data(6000,1.f);
        if(!graph){ok=false;return data;}
        auto target=graph->control_snapshot();target[0]=1;
        for(unsigned offset=0;offset<data.size();){
            graph->apply_validated_controls(target,4800);
            unsigned n=std::min<unsigned>(block,data.size()-offset);
            float* ptr[]={data.data()+offset};graph->process(ptr,1,n);offset+=n;
        }
        ok=ok&&graph->base_value(0)==1&&(morph.routes.size()||graph->effective_value(0)==1);
        return data;
    };
    auto fine=render(1),coarse=render(317);
    bool morph_ok=fine==coarse&&std::abs(fine.front()-std::pow(10.f,-12.f/20))<1e-5&&
        fine[2400]>.40f&&fine[2400]<.65f&&fine[4799]>.85f&&std::abs(fine.back()-1)<1e-5;
    auto retarget=PreparedGraph::prepare(morph,48000,1,error);
    auto target=retarget->control_snapshot();target[0]=1;
    retarget->apply_validated_controls(target,4800);
    for(unsigned i=0;i<2400;++i){l=1;retarget->process(p,1,1);}
    float previous=l;
    target[0]=0;retarget->apply_validated_controls(target,4800);
    l=1;retarget->process(p,1,1);
    morph_ok=morph_ok&&std::abs(l-previous)<.005;
    for(unsigned i=0;i<5400;++i){l=1;retarget->process(p,1,1);}
    morph_ok=morph_ok&&std::abs(l-std::pow(10.f,-12.f/20))<1e-5;
    std::printf("GRAPH_MORPH midpoint=%g at_duration=%g endpoint=%g partition_exact=%d retarget=%d\n",fine[2400],fine[4799],fine.back(),int(fine==coarse),int(morph_ok));
    ok=ok&&morph_ok;
    morph.routes={{"level",{1,-1,0,2,.15,10,100,0},"",""}};
    auto mod_fine=render(1),mod_coarse=render(317);
    // Modulated effective value can differ from the manual target; the
    // timeline itself must still be independent of host packet boundaries.
    bool mod_equal=mod_fine==mod_coarse;
    std::printf("GRAPH_MORPH_REACTIVE partition_exact=%d\n",int(mod_equal));
    ok=ok&&mod_equal;
    std::printf("GRAPH_CONTROLS level=%g preserved_delay=%g pass=%d\n",.796214,impulse,ok);return ok?0:1;
}
