#include "framework/dsp/graph_preview.hpp"
#include "framework/dsp/graph_audition.hpp"
#include <cstdio>
#include <cmath>
#include <thread>
#include <chrono>
#include <cstdlib>
using namespace hyperdsp;
int main(int argc,char** argv){
#ifdef HYPERDSP_CLAP_MAIN_OWNER
    if(!clap_live::Service::instance().bind_main_thread())return 2;
#endif
    if(argc!=3&&argc!=5)return 2;
    std::string id=std::string("clap:")+argv[1]+"\t"+argv[2],error;
    std::vector<std::string> allowed{id};
    if(argc==5){
        Parameters patch{{argv[3],std::stod(argv[4])}};
        ClapState state;
        if(!capture_clap_effect_state(id,patch,48000,2,allowed,state,error)||!state){
            std::fprintf(stderr,"Native state capture: %s\n",error.c_str());return 7;
        }
        GraphSpec base{{{id,patch,{{-1,1}}}},0};
        GraphSpec frozen=base;frozen.nodes[0].params.clear();frozen.nodes[0].clap_state=state;
        auto a=PreparedGraph::prepare(base,48000,2,error,allowed);
        auto b=PreparedGraph::prepare(frozen,48000,2,error,allowed);
        if(!a||!b){std::fprintf(stderr,"Native state prepare: %s\n",error.c_str());return 8;}
        double energy=0,difference=0;
        for(unsigned block=0;block<64;++block){
            std::array<float,256> l{},r{},x{},y{};
            for(unsigned i=0;i<256;++i){x[i]=l[i]=.4f*std::sin((block*256+i)*6.283185307179586*1000/48000);y[i]=r[i]=.4f*l[i];}
            float* first[]{l.data(),r.data()},*second[]{x.data(),y.data()};
            a->process(first,2,256);b->process(second,2,256);
            for(unsigned i=0;i<256;++i){energy+=l[i]*l[i]+r[i]*r[i];difference+=(l[i]-x[i])*(l[i]-x[i])+(r[i]-y[i])*(r[i]-y[i]);}
        }
        bool ok=!a->external_failed()&&!b->external_failed()&&energy>0&&std::isfinite(difference)&&difference/energy<1e-6;
        std::printf("CLAP_REAL_STATE bytes=%zu relative_error=%g pass=%d\n",state->size(),std::sqrt(difference/energy),ok);
        return ok?0:9;
    }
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
    // The fixture implements no CLAP latency extension, so its zero
    // latency is unknown, not a known zero.
    const bool clap_latency_unknown=graph->latency()==0&&!graph->latency_known();
    std::printf("CLAP_UNKNOWN_LATENCY_PASS=%d\n",clap_latency_unknown);
    ok=ok&&clap_latency_unknown;
    ok=ok&&graph->set_controls({{"level",.75}},error);
    l=.4f;r=-.16f;graph->process(p,2,1);ok=ok&&std::abs(l-.6)<1e-6;
    // request_restart is graceful: audio continues at the prepared
    // latency, flagged degraded, not failed/silenced.
    GraphSpec restart{{{id,{{"param_18",1}},{{-1,1}}}},0};
    auto restarted=PreparedGraph::prepare(restart,48000,2,error,allowed);
    if(!restarted)return 5;
    l=.4f;r=-.16f;restarted->process(p,2,1);
    ok=ok&&std::abs(l-.4f)<1e-6&&std::abs(r+.16f)<1e-6&&!restarted->external_failed()&&restarted->external_latency_degraded();
    // constant_mask: constant input block, fixture writes only
    // sample 0 (+sentinel); host must expand it to every frame.
    {
        GraphSpec plain{{{id,{{"param_17",.5}},{{-1,1}}}},0};
        auto cg=PreparedGraph::prepare(plain,48000,2,error,allowed);
        std::array<float,256> cl{},cr{};cl.fill(.4f);cr.fill(-.16f);
        float* cp[]={cl.data(),cr.data()};
        bool constant_ok=bool(cg);
        if(cg){cg->process(cp,2,256);
            for(unsigned i=0;i<256;++i)constant_ok&=std::abs(cl[i]-.2f)<1e-6&&std::abs(cr[i]+.08f)<1e-6;}
        std::printf("CLAP_CONSTANT_MASK_PASS=%d\n",constant_ok);ok=ok&&constant_ok;
    }
    // One non-finite output sample silences only itself; clearing
    // the fault recovers without rebuilding the graph.
    {
        GraphSpec fault{{{id,{{"param_19",1}},{{-1,1}}}},0};
        auto fg=PreparedGraph::prepare(fault,48000,2,error,allowed);
        bool fault_ok=bool(fg);
        if(fg){
            l=.4f;r=-.16f;fg->process(p,2,1);
            std::printf("CLAP_FAULT first l=%g r=%g failed=%d\n",l,r,fg->external_failed());
            fault_ok&=l==0&&r==0&&!fg->external_failed();
            auto cleared=fault;cleared.nodes[0].params["param_19"]=0;
            PreparedGraph::ParameterSnapshot snap{};
            fault_ok&=PreparedGraph::prepare_parameter_patch(fault,cleared,fg->parameter_snapshot(),snap,error,fg.get());
            fg->apply_validated_parameters(snap);
            l=.4f;r=-.16f;fg->process(p,2,1);
            std::printf("CLAP_FAULT recovered l=%g r=%g failed=%d error=%s\n",l,r,fg->external_failed(),error.c_str());
            fault_ok&=std::abs(l-.4f)<1e-6&&std::abs(r+.16f)<1e-6&&!fg->external_failed();
        }
        std::printf("CLAP_NONFINITE_RECOVERY_PASS=%d\n",fault_ok);ok=ok&&fault_ok;
    }
    auto json=[&](const char* parameter,double value){
        auto* root=json_pack("{s:i,s:i,s:[{s:s,s:{s:f},s:[{s:i,s:i}]}]}",
            "schema",1,"output",0,"nodes","effect",id.c_str(),"params",parameter,value,
            "inputs","source",-1,"weight",1);
        char* raw=json_dumps(root,JSON_COMPACT);std::string bytes=raw?raw:"";std::free(raw);json_decref(root);return bytes;
    };
    auto raw=json("param_17",.5);
    auto preview=preview_graph(raw,48000,2,1000,-12,allowed);
    ok=ok&&preview.ok&&!preview.linear&&std::abs(preview.output_rms_db-preview.input_rms_db+6.0206)<.001;
    ok=ok&&!preview_graph(raw,48000,2,1000,-12).ok;
    auto audition=audition_graph(raw,48000,2,AuditionSignal::Sine,1000,-12,{},allowed);
    ok=ok&&audition.ok&&audition.dry.size()==audition.wet.size()&&!audition.dry.empty();
    for(size_t i=0;i<audition.dry.size();++i)if(std::abs(audition.wet[i]-.5f*audition.dry[i])>1e-7){ok=false;break;}
    ok=ok&&!audition_graph(raw,48000,2,AuditionSignal::Sine,1000,-12,{}).ok;
    auto restartJson=json("param_18",1);
    ok=ok&&preview_graph(restartJson,48000,2,1000,-12,allowed).ok&&
        audition_graph(restartJson,48000,2,AuditionSignal::Sine,1000,-12,{},allowed).ok;
    ok=ok&&measure(other,.5);
    std::printf("CLAP_PREVIEW_AUDITION preview=%d audition=%d independent=%d\n",preview.ok,audition.ok,ok);
    ClapState state;
    if(!capture_clap_effect_state(id,{{"param_17",.25}},48000,2,allowed,state,error)||!state)return 6;
    auto native=s;native.controls.clear();native.nodes[0].clap_state=state;
    ok=ok&&g.replace(native,48000,2,error,allowed)&&measure(g,.25)&&measure(other,.5);
    auto macro=native;macro.controls={{"level","Level",.5,{{0,"param_17",0,2}}}};
    ok=ok&&g.replace(macro,48000,2,error,allowed)&&measure(g,1);
    ok=ok&&g.replace(native,48000,2,error,allowed)&&measure(g,.25);
    auto broken=native;broken.nodes[0].clap_state=std::string("bad");
    ok=ok&&!g.replace(broken,48000,2,error,allowed)&&measure(g,.25);
    broken=native;broken.nodes[0].params["param_17"]=.5;
    ok=ok&&!g.replace(broken,48000,2,error,allowed)&&measure(g,.25);
    broken=native;broken.nodes[0].clap_state=std::string(graph_clap_state_limit+1,'x');
    ok=ok&&!g.replace(broken,48000,2,error,allowed)&&measure(g,.25);
    broken=native;broken.nodes[0].effect="gain";
    ok=ok&&!g.replace(broken,48000,2,error,allowed)&&measure(g,.25);
    auto* document=json_loads(raw.c_str(),0,nullptr);
    auto* node=json_array_get(json_object_get(document,"nodes"),0);
    json_object_del(node,"params");json_object_set_new(node,"clap_state",json_string(encode_clap_state(*state).c_str()));
    auto* encoded=json_dumps(document,JSON_COMPACT);
    GraphSpec parsed;
    ok=ok&&graph_json::parse(encoded,parsed,error)&&parsed.nodes[0].clap_state==state;
    auto response=preview_graph(encoded,48000,2,1000,-12,allowed);
    ok=ok&&response.ok&&std::abs(response.output_rms_db-response.input_rms_db+12.0412)<.001;
    std::free(encoded);json_object_set_new(node,"clap_state",json_string("zz"));
    encoded=json_dumps(document,JSON_COMPACT);GraphSpec invalid;
    ok=ok&&!graph_json::parse(encoded,invalid,error);std::free(encoded);json_decref(document);
    std::printf("CLAP_EFFECT_STATE_PASS=%d\n",ok);
    {
        GraphSpec live_before{{{id,{{"param_17",.5}},{{-1,1}}}},0};
        auto live_graph=PreparedGraph::prepare(live_before,48000,2,error,allowed);
        bool patch_ok=bool(live_graph);
        if(live_graph){
            float pl=.4f,pr=-.16f;float* pp[]={&pl,&pr};
            live_graph->process(pp,2,1);patch_ok&=std::abs(pl-.2f)<1e-6f;
            auto live_after=live_before;live_after.nodes[0].params["param_17"]=1.5;
            PreparedGraph::ParameterSnapshot next{};
            patch_ok&=PreparedGraph::prepare_parameter_patch(live_before,live_after,live_graph->parameter_snapshot(),next,error,live_graph.get());
            live_graph->apply_validated_parameters(next);
            pl=.4f;pr=-.16f;live_graph->process(pp,2,1);patch_ok&=std::abs(pl-.6f)<1e-6f;
            auto bad_range=live_after;bad_range.nodes[0].params["param_17"]=9.;
            patch_ok&=!PreparedGraph::prepare_parameter_patch(live_after,bad_range,next,next,error,live_graph.get());
            auto state_change=live_after;state_change.nodes[0].clap_state=state;
            patch_ok&=!PreparedGraph::prepare_parameter_patch(live_after,state_change,next,next,error,live_graph.get());
        }
        std::printf("CLAP_LIVE_PATCH_PASS=%d\n",patch_ok);ok=ok&&patch_ok;
    }
    {
        GraphSpec parsed_ok,parsed_bad;
        bool bypass_json_ok=graph_json::parse(R"({"schema":1,"nodes":[{"effect":"gain","bypass":true,"inputs":[{"source":-1,"weight":1}]}],"output":0})",parsed_ok,error)&&parsed_ok.nodes[0].bypass;
        bypass_json_ok&=!graph_json::parse(R"({"schema":1,"nodes":[{"effect":"gain","bypass":1,"inputs":[{"source":-1,"weight":1}]}],"output":0})",parsed_bad,error);
        std::printf("SOFT_BYPASS_JSON_PASS=%d\n",bypass_json_ok);ok=ok&&bypass_json_ok;
    }
#ifndef HYPERDSP_CLAP_MAIN_OWNER
    // Lifecycle timeout: a plugin hanging in init must fail open() in
    // bounded time, mark the engine failed, and clean up deferred on the
    // service worker once it wakes -- after which normal opens work.
    {
        setenv("HYPERDSP_TEST_CLAP_HANG_MS","2000",1);
        bool hung_ok=false;
        {
            ClapEngine hung;
            auto started=std::chrono::steady_clock::now();
            bool opened=hung.open(argv[1],argv[2],48000,2,false,{},false,std::chrono::milliseconds(200));
            auto elapsed=std::chrono::steady_clock::now()-started;
            hung_ok=!opened&&hung.failed()&&elapsed<std::chrono::milliseconds(1500);
            std::printf("CLAP_TIMEOUT_OPEN opened=%d failed=%d elapsed_ms=%lld\n",opened,hung.failed(),
                (long long)std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        } // destructor close also times out bounded; cleanup stays deferred
        unsetenv("HYPERDSP_TEST_CLAP_HANG_MS");
        bool drained=false;
        for(int i=0;i<100&&!drained;++i){
            drained=clap_live::Service::instance().timed_out_jobs()==0;
            if(!drained)std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        bool recovered=false;
        {
            ClapEngine engine;
            recovered=engine.open(argv[1],argv[2],48000,2);
            if(recovered){
                float l=.4f,r=-.16f;float* p[]={&l,&r};
                engine.process(p,2,1);
                recovered=std::abs(l-.4f)<1e-6f&&std::abs(r+.16f)<1e-6f&&!engine.failed();
            }
        }
        std::printf("CLAP_TIMEOUT_PASS=%d drained=%d recovered=%d\n",hung_ok&&drained&&recovered,drained,recovered);
        ok=ok&&hung_ok&&drained&&recovered;
    }
#endif
    std::printf("CLAP_GRAPH_PASS=%d\n",ok);return ok?0:1;
}
