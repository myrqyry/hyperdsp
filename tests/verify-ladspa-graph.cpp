#include "framework/dsp/effect_graph.hpp"
#include <cstdio>
#include <cmath>
#include <limits>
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
            // Quantum midpoint value, not quantum start (no half-quantum lag).
            const float expected=.4f*(.5f+.5f*std::min(1.f,float(i/16*16+8)/480));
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
        const unsigned qs=i/16*16,qq=std::min(16u,441-qs);
        const float expected=.4f*(from+(.25f-from)*std::min(1.f,float(qs+qq/2)/441));
        // Last segment is shortened to end exactly at sample 441.
        const float got=sample();
        if(std::abs(got-(i>=441?.1f:expected))>1e-6){std::printf("LADSPA_RETARGET i=%u got=%g expected=%g\n",i,got,i>=441?.1f:expected);return 5;}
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
    // A complete latest-wins snapshot must retain both LADSPA edits,
    // use current macro precedence, restore defaults, and reject invalid
    // changes atomically without replacing the prepared graph.
    GraphSpec live{{{mono,{{"port_0",.5}},{{-1,1}}}},0};
    auto f=PreparedGraph::prepare(live,48000,2,error,allowed);
    if(!f)return 6;
    auto pcm=[&](unsigned count=1){for(unsigned i=0;i<count;++i){l=.4f;r=-.16f;f->process(p,2,1);}return l;};
    ok=ok&&std::abs(pcm()-.2f)<1e-6;
    auto one=live;one.nodes[0].params["port_0"]=1;
    auto two=one;two.nodes[0].params["output_db"]=-6;
    PreparedGraph::ParameterSnapshot a{},b{},bad_patch{};
    bool patched=PreparedGraph::prepare_parameter_patch(live,one,f->parameter_snapshot(),a,error,f.get())&&
                 PreparedGraph::prepare_parameter_patch(one,two,a,b,error,f.get());
    if(patched){
        f->apply_validated_parameters(b);
        const float first_pcm=pcm(),settled_pcm=pcm(1024);
        std::printf("LADSPA_PATCH_VALUES first=%g settled=%g\n",first_pcm,settled_pcm);
        patched=first_pcm>.202f&&first_pcm<.204f&& // quantum-midpoint port, trim smoothing just starting
                 std::abs(settled_pcm-.4f*std::pow(10.f,-6.f/20))<1e-6;
        auto invalid=two;invalid.nodes[0].params["port_999"]=1;
        patched&=!PreparedGraph::prepare_parameter_patch(two,invalid,b,bad_patch,error,f.get());
        invalid=two;invalid.nodes[0].params["port_0"]=-1;
        patched&=!PreparedGraph::prepare_parameter_patch(two,invalid,b,bad_patch,error,f.get());
        auto restored=two;restored.nodes[0].params.erase("output_db");
        patched&=PreparedGraph::prepare_parameter_patch(two,restored,b,a,error,f.get());
        f->apply_validated_parameters(a);
        const float restored_pcm=pcm(1024);
        std::printf("LADSPA_PATCH_RESTORED value=%g pass=%d\n",restored_pcm,patched);
        patched&=std::abs(restored_pcm-.4f)<1e-6;
    }
    std::printf("LADSPA_PATCH_FIRST pass=%d\n",patched);
    // Macro precedence is resolved from the current effective value,
    // not the edited base. The unbound mix/trim remains patchable.
    GraphSpec bound=live;
    bound.controls={{"level","Level",.25,{{0,"port_0",0,1}}}};
    auto mapped=PreparedGraph::prepare(bound,48000,2,error,allowed);
    if(!mapped)return 7;
    auto target=bound;target.nodes[0].params["port_0"]=.9;target.nodes[0].params["output_db"]=-6;
    PreparedGraph::ParameterSnapshot mapped_patch{};
    patched&=PreparedGraph::prepare_parameter_patch(bound,target,mapped->parameter_snapshot(),mapped_patch,error,mapped.get());
    mapped->apply_validated_parameters(mapped_patch);
    for(unsigned i=0;i<1024;++i){l=.4f;r=-.16f;mapped->process(p,2,1);}
    patched&=std::abs(l-.1f*std::pow(10.f,-6.f/20))<1e-6;
    std::printf("LADSPA_PATCH_MAPPED pass=%d l=%g\n",patched,l);
    patched&=mapped->set_controls({{"level",.75}},error);
    for(unsigned i=0;i<1024;++i){l=.4f;r=-.16f;mapped->process(p,2,1);}
    patched&=std::abs(l-.3f*std::pow(10.f,-6.f/20))<1e-6;
    // The impulse already stored upstream survives the LADSPA edit.
    GraphSpec delayed{{{"native:hyperdsp_time_filter:1",{{"delay_ms",20},{"feedback",0},{"mix",1}},{{-1,1}}},{mono,{{"port_0",.5}},{{0,1}}}},1};
    auto history=PreparedGraph::prepare(delayed,48000,2,error,allowed);
    if(!history)return 8;
    auto changed=delayed;changed.nodes[1].params["port_0"]=1;
    PreparedGraph::ParameterSnapshot history_patch{};
    patched&=PreparedGraph::prepare_parameter_patch(delayed,changed,history->parameter_snapshot(),history_patch,error,history.get());
    float echo=0;
    for(unsigned i=0;i<1100;++i){
        if(i==240)history->apply_validated_parameters(history_patch);
        l=i==0?.5f:0;r=0;history->process(p,2,1);if(i==960)echo=l;
    }
    patched&=std::abs(echo-.5f)<1e-6;
    std::printf("LADSPA_LIVE_HISTORY echo=%g macro=%g pass=%d\n",echo,.3f*std::pow(10.f,-6.f/20),patched);
    std::printf("LADSPA_PATCH_STAGES ok=%d\n",ok);
    std::printf("LADSPA_LIVE_PATCH pass=%d error=%s\n",patched,error.c_str());
    ok&=patched;
    // Standalone NaN sanitize: non-finite input/output silences only
    // itself and the engine recovers on the next finite sample.
    {
        LadspaEngine engine;
        bool nan_ok=engine.open(argv[1],"amp_mono",48000,2,[&](auto& e){
            e.modulation.reset(48000,MixSettings::from(1,0,0));
            e.set_control(e.controls.front(),.5f);return true;
        });
        if(nan_ok){
            float a=std::numeric_limits<float>::quiet_NaN(),b=.4f;float* q[]={&a,&b};
            engine.process(q,2,1);
            nan_ok&=a==0&&std::abs(b-.2f)<1e-6;
            a=.4f;b=-.2f;engine.process(q,2,1);
            nan_ok&=std::abs(a-.2f)<1e-6&&std::abs(b+.1f)<1e-6;
        }
        std::printf("LADSPA_NAN_SANITIZE_PASS=%d\n",nan_ok);ok=ok&&nan_ok;
    }
    macro.controls[0].bindings[0].low=-1;
    ok=ok&&!PreparedGraph::prepare(macro,48000,2,error,allowed);
    std::printf("LADSPA_MACRO final=%g pass=%d\n",l,ok);
    std::printf("LADSPA_GRAPH cancellation=%g pass=%d error=%s\n",peak,ok,error.c_str());return ok?0:1;
}
