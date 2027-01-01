#include "framework/dsp/graph_preview.hpp"
#include "framework/dsp/graph_audition.hpp"
#include <cstdio>
#include <algorithm>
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
    Lv2State captured;
    ok=ok&&!capture_lv2_effect_state(id,{{"latch",.5}},48000,2,{},captured,error);
    ok=ok&&capture_lv2_effect_state(id,{{"latch",.5}},48000,2,allowed,captured,error)&&captured.has_value();
    if(!captured)return 9;
    auto snapshot=s;snapshot.nodes[0].lv2_state=captured;
    ok=ok&&g.replace(snapshot,48000,2,error,allowed)&&measure(.25);
    auto invalid=snapshot;invalid.nodes[0].lv2_state->pop_back();
    ok=ok&&!g.replace(invalid,48000,2,error,allowed)&&measure(.25);
    auto wrong=snapshot;wrong.nodes[0].effect="gain";
    ok=ok&&!g.replace(wrong,48000,2,error,allowed)&&measure(.25);
    Lv2State unsupported;
    ok=ok&&!capture_lv2_effect_state(id,{{"latch",2}},48000,2,allowed,unsupported,error);
    ok=ok&&g.replace(s,48000,2,error,allowed)&&measure(.5);
    s.controls={{"level","Level",.25,{{0,"gain",0,2}}}};
    auto graph=PreparedGraph::prepare(s,48000,2,error,allowed);
    if(!graph)return 4;
    float l=.4f,r=-.16f;float* p[]={&l,&r};
    graph->process(p,2,1);
    ok=ok&&!graph->latency_known()&&std::abs(l-.2)<1e-6;
    ok=ok&&graph->set_controls({{"level",.75}},error);
    l=.4f;r=-.16f;graph->process(p,2,1);
    ok=ok&&std::abs(l-.4*(.5+8./480))<1e-6; // quantum midpoint, no half-quantum lag
    for(unsigned i=0;i<480;++i){l=.4f;r=-.16f;graph->process(p,2,1);}
    ok=ok&&std::abs(l-.6)<1e-6&&measure(.5);
    auto cvSpec=s;cvSpec.controls={{"voltage","CV",.25,{{0,"cv",-1,1}}}};
    auto cvGraph=PreparedGraph::prepare(cvSpec,48000,2,error,allowed);
    if(!cvGraph)return 5;
    l=.4f;r=-.16f;cvGraph->process(p,2,1);
    ok=ok&&std::abs(l-.1)<1e-6&&std::abs(r+.04)<1e-6;
    ok=ok&&cvGraph->set_controls({{"voltage",.75}},error);
    l=.4f;r=-.16f;cvGraph->process(p,2,1);
    ok=ok&&std::abs(l-(.1+.2/480))<1e-6;
    for(unsigned i=0;i<480;++i){l=.4f;r=-.16f;cvGraph->process(p,2,1);}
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
    // Sanitized silence, not a latched failure: preview/audition
    // complete with silent wet output.
    auto faultAudition=audition_graph(fault,48000,2,AuditionSignal::Sine,1000,-12,{},allowed);
    ok=ok&&preview_graph(fault,48000,2,1000,-12,allowed).ok&&faultAudition.ok&&
        std::all_of(faultAudition.wet.begin(),faultAudition.wet.end(),[](float v){return v==0;});
    auto* doc=json_loads(json.c_str(),0,nullptr);
    auto* node=json_array_get(json_object_get(doc,"nodes"),0);
    json_object_set_new(node,"lv2_state",json_string(encode_clap_state(*captured).c_str()));
    char* stateBytes=json_dumps(doc,JSON_COMPACT);std::string stateJson=stateBytes;std::free(stateBytes);
    auto withState=audition_graph(stateJson,48000,2,AuditionSignal::Sine,1000,-12,{},allowed);
    ok=ok&&withState.ok&&withState.wet.size()==withState.dry.size();
    for(size_t i=0;i<withState.wet.size();++i)if(std::abs(withState.wet[i]-.25f*withState.dry[i])>1e-7)ok=false;
    json_object_set_new(node,"lv2_state",json_string("00"));
    stateBytes=json_dumps(doc,JSON_COMPACT);GraphSpec parsed;ok=ok&&!graph_json::parse(stateBytes,parsed,error);
    std::free(stateBytes);json_decref(doc);
    std::printf("LV2_STATE_GRAPH_PASS=%d bytes=%zu\n",ok,captured->size());
    const auto delayId=std::string("lv2:")+argv[1]+"\turn:hyperdsp:lv2:delay";
    allowed.push_back(delayId);
    GraphSpec aligned{{{delayId,{{"delay",23}},{{-1,1}}},{"gain",{},{{0,1},{-1,-1}}}},1};
    auto delayed=PreparedGraph::prepare(aligned,48000,2,error,allowed);
    if(!delayed){std::fprintf(stderr,"Delay prepare: %s\n",error.c_str());return 6;}
    ok=ok&&delayed->latency_known()&&delayed->latency()==23;
    std::array<float,317> dl{},dr{};float* dp[]={dl.data(),dr.data()};
    for(int k=0;k<3;++k){
        for(unsigned j=0;j<dl.size();++j){dl[j]=float(std::sin((j+k*317)*.23));dr[j]=-.3f*dl[j];}
        delayed->process(dp,2,dl.size());
        for(unsigned j=0;j<dl.size();++j)ok=ok&&std::abs(dl[j])<1e-6&&std::abs(dr[j])<1e-6;
    }
    auto* delayDoc=json_loads(json.c_str(),0,nullptr);
    auto* delayNode=json_array_get(json_object_get(delayDoc,"nodes"),0);
    json_object_set_new(delayNode,"effect",json_string(delayId.c_str()));
    json_object_set_new(delayNode,"params",json_pack("{s:i}","delay",23));
    char* delayBytes=json_dumps(delayDoc,JSON_COMPACT);std::string delayJson=delayBytes;
    std::free(delayBytes);json_decref(delayDoc);
    auto alignedAudition=audition_graph(delayJson,48000,2,AuditionSignal::Sine,1000,-12,{},allowed);
    ok=ok&&alignedAudition.ok&&alignedAudition.latency_known&&alignedAudition.latency==23&&alignedAudition.wet==alignedAudition.dry;
    GraphSpec changing{{{delayId,{},{{-1,1}}}},0};
    changing.controls={{"drift","Drift",0,{{0,"drift",0,1}}}};
    auto dynamic=PreparedGraph::prepare(changing,48000,2,error,allowed);
    if(!dynamic)return 7;
    ok=ok&&dynamic->latency_known()&&dynamic->latency()==17&&dynamic->set_controls({{"drift",1}},error);
    dl.fill(.4f);dr.fill(.2f);dynamic->process(dp,2,317);
    // Mid-stream latency change: block is not silenced, engine is
    // degraded (stale alignment), not failed.
    ok=ok&&!dynamic->external_failed()&&dynamic->external_latency_degraded();
    bool audible=false;for(unsigned j=0;j<dl.size();++j)audible|=dl[j]!=0||dr[j]!=0;
    ok=ok&&audible;
    std::printf("LV2_LATENCY_PASS=%d delay=%u degraded=%d failed=%d audible=%d error=%s\n",ok,delayed->latency(),dynamic->external_latency_degraded(),dynamic->external_failed(),audible,error.c_str());
    // Total graph latency cap: 8x16384 is exactly at the cap, 9 exceeds it.
    {
        auto chain=[&](unsigned nodes){
            GraphSpec spec;spec.output=int(nodes)-1;
            for(unsigned i=0;i<nodes;++i)
                spec.nodes.push_back({delayId,{{"delay",16384}},{{i?int(i)-1:-1,1}}});
            return PreparedGraph::prepare(spec,48000,2,error,allowed);
        };
        auto atCap=chain(8);
        bool cap_ok=atCap&&atCap->latency()==131072;
        auto overCap=chain(9);
        cap_ok&=!overCap&&error.find("cap")!=std::string::npos;
        std::printf("GRAPH_LATENCY_CAP_PASS=%d error=%s\n",cap_ok,error.c_str());
        ok=ok&&cap_ok;
    }
    {
        GraphSpec live_before{{{id,{{"gain",.5}},{{-1,1}}}},0};
        auto live_graph=PreparedGraph::prepare(live_before,48000,2,error,allowed);
        bool patch_ok=bool(live_graph);
        if(live_graph){
            float pl=.4f,pr=-.16f;float* pp[]={&pl,&pr};
            live_graph->process(pp,2,1);patch_ok&=std::abs(pl-.2f)<1e-6f;
            auto live_after=live_before;live_after.nodes[0].params["gain"]=1.5;
            PreparedGraph::ParameterSnapshot next{};
            patch_ok&=PreparedGraph::prepare_parameter_patch(live_before,live_after,live_graph->parameter_snapshot(),next,error,live_graph.get());
            live_graph->apply_validated_parameters(next);
            for(unsigned i=0;i<500;++i){pl=.4f;pr=-.16f;live_graph->process(pp,2,1);}
            patch_ok&=std::abs(pl-.6f)<1e-5f;
            auto state_change=live_after;state_change.nodes[0].lv2_state=captured;
            patch_ok&=!PreparedGraph::prepare_parameter_patch(live_after,state_change,next,next,error,live_graph.get());
        }
        std::printf("LV2_LIVE_PATCH_PASS=%d\n",patch_ok);ok=ok&&patch_ok;
    }
    std::printf("LV2_GRAPH_PASS=%d preview=%d audition=%d\n",ok,preview.ok,audition.ok);return ok?0:1;
}
