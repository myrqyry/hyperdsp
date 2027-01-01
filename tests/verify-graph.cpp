#include "framework/dsp/effect_graph.hpp"
#include "framework/dsp/graph_json.hpp"
#include "framework/dsp/graph_transition.hpp"
#include "elastic-graph-fixture.hpp"
#include <cstdio>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#ifdef __linux__
#include <sys/stat.h>
#endif
using namespace hyperdsp;
int main(){
    static_assert(sizeof(PreparedGraph::ParameterSnapshot)<20000);
    std::printf("PARAMETER_SNAPSHOT_SIZE=%zu\n",sizeof(PreparedGraph::ParameterSnapshot));
    GraphSpec s;
    s.nodes={{"gain",{{"gain_db",6}},{{-1,1}}},
             {"native:hyperdsp_color_filter:3",{{"drive",20}},{{0,1}}}};
    s.output=1;
    GraphRuntime g;std::string error;bool ok=g.replace(s,48000,2,error)&&g.latency()==0;
    float l=.2f,r=.01f;float* p[]={&l,&r};g.process(p,2,1);
    ok=ok&&std::abs(l-1)<1e-5&&std::abs(r-.1995262)<1e-5;
    // Parallel identity and spectral branch must cancel sample-exactly.
    s.nodes={{"native:hyperdsp_spectral_filter:1",{{"range",0}},{{-1,1}}},
             {"gain",{},{{-1,1},{0,-1}}}};
    ok=ok&&g.replace(s,48000,2,error)&&g.latency()==1024;
    double max_error=0;
    for(unsigned i=0;i<6000;++i){
        l=.3f*std::sin(.071*i);r=-.4f*l;g.process(p,2,1);
        max_error=std::max(max_error,double(std::max(std::abs(l),std::abs(r))));
    }
    ok=ok&&max_error<1e-6;
    // Fixed integer alignment must not interpolate adjacent samples. Even
    // finite full-range floats can overflow the unused interpolation delta.
    GraphSpec exact{{{"native:hyperdsp_color_filter:3",{{"mix",0},{"oversample",4}},{{-1,1}}},
                     {"gain",{},{{-1,1},{0,0}}}},1};
    bool exact_ok=true;
    for(unsigned count:{1u,2u,8u}){
        auto graph=PreparedGraph::prepare(exact,48000,count,error);
        if(!graph||graph->latency()!=24){exact_ok=false;continue;}
        std::array<std::vector<float>,8> input;
        for(unsigned c=0;c<count;++c){
            input[c].resize(777);
            for(unsigned i=0;i<777;++i){
                if(i%37==0)input[c][i]=std::numeric_limits<float>::quiet_NaN();
                else if(i%37==1)input[c][i]=std::numeric_limits<float>::infinity();
                else if(i%37==2)input[c][i]=3e38f;
                else if(i%37==3)input[c][i]=-3e38f;
                else input[c][i]=float(c+1)*.01f*std::sin(i*.19f);
            }
        }
        auto out=input;
        for(unsigned pos=0;pos<777;){
            const unsigned n=std::min(777-pos,1+(pos*13+63)%291);
            std::array<float*,8> ptr{};
            for(unsigned c=0;c<count;++c)ptr[c]=out[c].data()+pos;
            graph->process(ptr.data(),count,n);
            pos+=n;
        }
        for(unsigned c=0;c<count;++c)for(unsigned i=0;i<777;++i){
            float want=i<24?0:input[c][i-24];
            if(!std::isfinite(want))want=0;
            exact_ok&=out[c][i]==want;
        }
    }
    std::printf("GRAPH_INTEGER_ALIGNMENT_PASS=%d\n",exact_ok);ok&=exact_ok;
    // Invalid graph must not replace the active one.
    s.nodes[0].inputs={{1,1}};
    ok=ok&&!g.replace(s,48000,2,error)&&!error.empty()&&g.latency()==1024;
    l=.1;r=.2;g.process(p,2,1);ok=ok&&std::abs(l)<1e-6&&std::abs(r)<1e-6;
    s.nodes[0].inputs={{-1,1}};s.nodes[0].params["range"]=std::numeric_limits<double>::quiet_NaN();
    ok=ok&&!g.replace(s,48000,2,error);
    s.nodes[0].params={{"unknown",1}};ok=ok&&!g.replace(s,48000,2,error);
    // Non-topological node order, output impulse and cumulative delay.
    s.nodes={{"gain",{},{{2,1},{-1,1}}},
             {"native:hyperdsp_color_filter:1",{{"mix",0},{"oversample",4}},{{-1,1}}},
             {"native:hyperdsp_spectral_filter:1",{{"range",0}},{{1,1}}}};
    s.output=0;
    ok=ok&&g.replace(s,48000,2,error)&&g.latency()==1048;
    for(unsigned i=0;i<2100;++i){
        l=i==0?.25f:0;r=i==0?.1f:0;g.process(p,2,1);
        ok=ok&&std::abs(l-(i==1048?.5f:0))<1e-6&&std::abs(r-(i==1048?.2f:0))<1e-6;
    }
    // Partition invariance even when host blocks exceed the prepared scratch size.
    GraphRuntime block,sample;
    ok=ok&&block.replace(s,44100,2,error)&&sample.replace(s,44100,2,error);
    for(unsigned k=0;k<9;++k){
        std::array<float,777> x{},y{};
        for(unsigned j=0;j<x.size();++j){x[j]=.3f*std::sin(.08*(k*x.size()+j));y[j]=-.4f*x[j];}
        auto left=x,right=y;float* buf[]={x.data(),y.data()};block.process(buf,2,x.size());
        for(unsigned j=0;j<x.size();++j){
            float a=left[j],b=right[j];float* one[]={&a,&b};sample.process(one,2,1);
            ok=ok&&std::abs(a-x[j])<1e-6&&std::abs(b-y[j])<1e-6;
        }
    }
    auto invalid=s;invalid.output=2;ok=ok&&!g.replace(invalid,48000,2,error);
    invalid=s;invalid.nodes[0].inputs[0].weight=5;ok=ok&&!g.replace(invalid,48000,2,error);
    invalid=s;invalid.nodes[0].inputs[0].source=99;ok=ok&&!g.replace(invalid,48000,2,error);
    invalid=s;invalid.nodes.resize(17);ok=ok&&!g.replace(invalid,48000,2,error);
    invalid=s;invalid.nodes[1].effect="ladspa:unqualified";ok=ok&&!g.replace(invalid,48000,2,error);
    s.nodes[1].params["oversample"]=3;ok=ok&&!g.replace(s,48000,2,error);
    // Each remaining native mode must compile and actually process audio.
    const std::pair<const char*,int> families[]={{"mic_modeler_filter",6},{"hyperdsp_native_filter",9},
        {"hyperdsp_dynamics_filter",4},{"hyperdsp_multiband_filter",1},{"hyperdsp_stereo_filter",1},{"hyperdsp_transient_filter",2},{"hyperdsp_dynamic_eq_filter",1},{"hyperdsp_time_filter",5},{"hyperdsp_space_filter",2},{"hyperdsp_formant_filter",2},{"hyperdsp_pedal_filter",8},{"hyperdsp_amp_filter",13}};
    for(auto [family,count]:families)for(int mode=1;mode<=count;++mode){
        GraphSpec native{{{std::string("native:")+family+":"+std::to_string(mode),{},{{-1,1}}}},0};
        GraphRuntime a,b;
        if(!a.replace(native,48000,2,error)||!b.replace(native,48000,2,error)){
            std::printf("GRAPH_NATIVE rejected %s: %s\n",native.nodes[0].effect.c_str(),error.c_str());ok=false;continue;
        }
        double energy=0,delta=0,right_energy=0,partition=0;bool finite=true;
        for(unsigned k=0;k<64;++k){
            std::array<float,777> x{},y{};
            for(unsigned j=0;j<x.size();++j)x[j]=.3f*std::sin(.071*(k*x.size()+j));
            auto dry=x;float* ptr[]={x.data(),y.data()};a.process(ptr,2,x.size());
            for(unsigned j=0;j<x.size();++j){
                float l=dry[j],r=0;float* single[]={&l,&r};b.process(single,2,1);
                finite=finite&&std::isfinite(x[j])&&std::isfinite(y[j]);partition=std::max(partition,double(std::max(std::abs(l-x[j]),std::abs(r-y[j]))));right_energy+=y[j]*y[j];
                energy+=x[j]*x[j];delta+=std::abs(x[j]-dry[j]);
            }
        }
        bool cross=(std::string_view(family)=="hyperdsp_time_filter"&&mode==2)||(std::string_view(family)=="hyperdsp_space_filter"&&mode==2);
        bool identity=(std::string_view(family)=="hyperdsp_native_filter"&&mode>=5&&mode<=7)||std::string_view(family)=="hyperdsp_dynamic_eq_filter"||std::string_view(family)=="hyperdsp_stereo_filter"||(std::string_view(family)=="hyperdsp_transient_filter"&&mode==1);
        bool pass=finite&&partition<2e-6&&energy>1e-8&&(identity||delta>1e-3)&&(cross||right_energy<1e-10);
        std::printf("GRAPH_NATIVE %s:%d energy=%g delta=%g partition=%g right=%g pass=%d\n",family,mode,energy,delta,partition,right_energy,pass);
        ok=ok&&pass;
    }
    // Compare every neural graph node to the same independent channel engine.
    for(unsigned mode=1;mode<=3;++mode){
        GraphSpec spec{{{std::string("native:hyperdsp_neural_filter:")+std::to_string(mode),{{"mix",.75}},{{-1,1}}}},0};
        auto graph=PreparedGraph::prepare(spec,48000,2,error);
        auto incompatible=PreparedGraph::prepare(spec,44100,2,error);
        Neural reference;NeuralSettings ns;ns.mode=mode;ns.wet=.75f;reference.reset(48000,2,ns);
        bool pass=graph&&!incompatible;
        for(unsigned b=0;b<12&&graph;++b){
            std::array<float,257> left{},right{};
            for(unsigned j=0;j<left.size();++j){left[j]=.4f*std::sin((b*257+j)*.07f);right[j]=.15f*std::cos((b*257+j)*.04f);}
            auto x=left,y=right;float* p[]={left.data(),right.data()},*q[]={x.data(),y.data()};
            graph->process(p,2,left.size());reference.process(q,2,x.size());
            pass&=left==x&&right==y;
        }
        std::printf("GRAPH_NEURAL mode=%u PASS=%d\n",mode,pass);ok&=pass;
    }
    // Multi-digit mode IDs are canonical; reject ambiguous zero-padded
    // variants and modes outside the declared family range.
    for(const char* id:{"native:hyperdsp_amp_filter:01","native:hyperdsp_amp_filter:014","native:hyperdsp_amp_filter:14","native:hyperdsp_amp_filter:10x"}){
        GraphSpec invalid_amp{{{id,{},{{-1,1}}}},0};
        ok=ok&&!PreparedGraph::prepare(invalid_amp,48000,2,error);
    }
    GraphSpec wrong{{{"native:hyperdsp_space_filter:1",{{"stages",3}},{{-1,1}}}},0};
    ok=ok&&!g.replace(wrong,48000,2,error);
    wrong.nodes[0]={"native:hyperdsp_time_filter:4",{{"delay_ms",20}},{{-1,1}}};
    ok=ok&&!g.replace(wrong,48000,2,error);
    wrong.nodes[0]={"native:hyperdsp_formant_filter:2",{{"f3",17000}},{{-1,1}}};
    ok=ok&&!g.replace(wrong,48000,2,error);
    wrong.nodes[0]={"native:hyperdsp_formant_filter:2",{{"from",5}},{{-1,1}}};
    ok=ok&&!g.replace(wrong,48000,2,error);
    wrong.nodes[0]={"native:hyperdsp_native_filter:1",{{"alignment",2}},{{-1,1}}};
    ok=ok&&!g.replace(wrong,48000,2,error);
    // The lower-latency path has already been padded before the transition.
    // Validate every output sample against a non-periodic reference, not
    // a tone whose period could conceal a 1024-sample alignment error.
    auto aligned=[&](unsigned block){
        GraphSpec a{{{"gain",{{"gain_db",-6}},{{-1,1}}}},0};
        GraphSpec b{{{"native:hyperdsp_spectral_filter:1",{{"mix",0}},{{-1,1}}}},0};
        auto old=PreparedGraph::prepare(a,48000,2,error),next=PreparedGraph::prepare(b,48000,2,error);
        GraphOutputDelay pad;pad.prepare(1024,2);
        GraphCrossfade fade(1024,1800);
        std::array<float,5000> x{},y{},original{};
        for(unsigned i=0;i<x.size();++i){
            original[i]=x[i]=.2f*std::sin(.173*i)+.1f*std::cos(.0713*i);
            y[i]=-.37f*x[i];
        }
        auto prior=[&](float*const* p,unsigned c,unsigned n){old->process(p,c,n);pad.process(p,c,n);};
        auto after=[&](float*const* p,unsigned c,unsigned n){next->process(p,c,n);};
        float* warm[]={x.data(),y.data()};prior(warm,2,1024);
        for(unsigned i=1024;i<x.size();){
            unsigned n=std::min<unsigned>(block,x.size()-i);
            float* p[]={x.data()+i,y.data()+i};fade.process(p,2,n,prior,after);i+=n;
        }
        double err=0;
        for(unsigned i=1024;i<x.size();++i){
            const float t=std::clamp(float(int(i)-2048+1)/1800.f,0.f,1.f);
            const float expect=original[i-1024]*std::lerp(std::pow(10.f,-6.f/20),1.f,t);
            err=std::max({err,double(std::abs(x[i]-expect)),double(std::abs(y[i]+.37f*expect))});
        }
        return err;
    };
    // Channel-bound hardening: surplus planes past the prepared/8
    // bound must not write out of bounds (ASan) and pass untouched.
    {
        GraphOutputDelay delay;delay.prepare(16,2);
        GraphCrossfade fade(0,16);
        std::array<std::array<float,32>,16> planes{};
        std::array<float*,16> ptrs{};
        for(unsigned c=0;c<16;++c){planes[c].fill(float(c));ptrs[c]=planes[c].data();}
        delay.process(ptrs.data(),16,32);
        bool bound_ok=planes[15][0]==15.f&&planes[2][0]==2.f;
        auto identity=[](float*const*,unsigned,unsigned){};
        fade.process(ptrs.data(),16,32,identity,identity);
        FractionalDelay ring;ring.prepare_samples(4,2);
        ring.write(15,1.f);ring.write(0,.5f);ring.advance();
        bound_ok&=ring.read(15,1)==0;
        std::printf("CHANNEL_BOUND_PASS=%d\n",bound_ok);ok=ok&&bound_ok;
    }
    // Two independent note divisions use the same BPM; manual and invalid
    // snapshots retain the authored millisecond fallback.
    GraphSpec tempo{{{"native:hyperdsp_time_filter:1",{{"delay_ms",10},{"tempo_division",2},{"feedback",0},{"mix",1}},{{-1,1}}},
        {"native:hyperdsp_time_filter:2",{{"delay_ms",20},{"tempo_division",3},{"feedback",0},{"mix",1}},{{-1,1}}},
        {"gain",{},{{0,1},{1,1}}}},2};
    auto clock=PreparedGraph::prepare(tempo,48000,2,error);
    bool tempo_ok=clock&&clock->uses_timeline_tempo();
    auto impulse=[&](float bpm,unsigned first,unsigned second){
        auto graph=PreparedGraph::prepare(tempo,48000,2,error);
        if(!graph)return false;
        graph->set_transport_bpm(bpm);
        std::array<float,480> a{},b{};float* warm[]={a.data(),b.data()};graph->process(warm,2,480);
        bool exact=true;
        for(unsigned i=0;i<=std::max(first,second)+2;++i){
            float x=i==0?1:0,y=0;float* buf[]={&x,&y};graph->process(buf,2,1);
            exact&=std::abs(x-float((i==first)+(i==second)))<.0002f&&y==0;
        }
        return exact;
    };
    tempo_ok&=impulse(120,12000,6000)&&impulse(150,9600,4800)&&impulse(0,480,960);
    auto bad=tempo;bad.nodes[0].params["tempo_division"]=1.5;
    tempo_ok&=!PreparedGraph::prepare(bad,48000,2,error);
    bad=tempo;bad.nodes[0].effect="native:hyperdsp_time_filter:3";
    tempo_ok&=!PreparedGraph::prepare(bad,48000,2,error);
    bad=tempo;bad.controls={{"note","Note",0,{{0,"tempo_division",0,6}}}};
    tempo_ok&=!PreparedGraph::prepare(bad,48000,2,error);
    // Explicit manual crossfade is a discrete graph option, with
    // macro changes routed to the same stationary-tap engine.
    GraphSpec retime{{{"native:hyperdsp_time_filter:1",{{"delay_ms",1},{"feedback",0},{"mix",1},{"retime_mode",2}},{{-1,1}}}},0};
    retime.controls={{"time","Time",0,{{0,"delay_ms",1,2}}}};
    auto retimed=PreparedGraph::prepare(retime,48000,1,error);
    bool retime_ok=bool(retimed);
    if(retimed){
        auto signal=[](int n){return n<0?0.f:float(.5*std::sin(n*.173));};
        for(int i=0;i<1000;++i){
            if(i==200)retime_ok&=retimed->set_controls({{"time",1}},error);
            float x=signal(i);float* p[]={&x};retimed->process(p,1,1);
            float u=std::clamp(float(i-200+1)/480.f,0.f,1.f),w=u*u*(3-2*u);
            retime_ok&=std::abs(x-std::lerp(signal(i-48),signal(i-96),w))<.0002f;
        }
    }
    bad=retime;bad.nodes[0].params["retime_mode"]=3;retime_ok&=!PreparedGraph::prepare(bad,48000,1,error);
    bad=retime;bad.nodes[0].params["retime_mode"]=.5;retime_ok&=!PreparedGraph::prepare(bad,48000,1,error);
    bad=retime;bad.nodes[0].effect="native:hyperdsp_time_filter:3";retime_ok&=!PreparedGraph::prepare(bad,48000,1,error);
    bad=retime;bad.controls[0].bindings={{0,"retime_mode",0,2}};retime_ok&=!PreparedGraph::prepare(bad,48000,1,error);
    // A skipped parameter packet must not lose changes on another node;
    // the queued impulse and existing delay line must survive the update.
    GraphSpec initial{{{"native:hyperdsp_time_filter:1",{{"delay_ms",20},{"feedback",0},{"mix",1}},{{-1,1}}},
                       {"gain",{},{{0,1}}}},1};
    auto patched=PreparedGraph::prepare(initial,48000,1,error);
    bool patch_ok=bool(patched);
    if(patched){
        auto base=patched->parameter_snapshot();
        auto first=initial;first.nodes[0].params["feedback"]=.5;
        auto second=first;second.nodes[1].params["gain_db"]=-6;
        PreparedGraph::ParameterSnapshot a{},b{},bad_patch{};
        patch_ok&=PreparedGraph::prepare_parameter_patch(initial,first,base,a,error);
        patch_ok&=PreparedGraph::prepare_parameter_patch(first,second,a,b,error);
        auto invalid=second;invalid.nodes[0].params["tempo_division"]=1;
        patch_ok&=!PreparedGraph::prepare_parameter_patch(second,invalid,b,bad_patch,error);
        invalid=second;invalid.nodes[1].params["gain_db"]=99;
        patch_ok&=!PreparedGraph::prepare_parameter_patch(second,invalid,b,bad_patch,error);
        invalid=second;invalid.nodes[1].inputs[0].weight=.5;
        patch_ok&=!PreparedGraph::prepare_parameter_patch(second,invalid,b,bad_patch,error);
        float first_echo=0,second_echo=0;
        for(unsigned i=0;i<2000;++i){
            if(i==240)patched->apply_validated_parameters(b);
            // Reapplying the same packet must not restart the ramps.
            if(i>240)patched->apply_validated_parameters(b);
            float x=i==0?.5f:0.f;float* ptr[]={&x};patched->process(ptr,1,1);
            if(i==960)first_echo=x;
            if(i==1920)second_echo=x;
        }
        const float gain=std::pow(10.f,-6.f/20);
        patch_ok&=std::abs(first_echo-.5f*gain)<1e-5f&&std::abs(second_echo-.25f*gain)<1e-5f;
        std::printf("GRAPH_PATCH_ECHO first=%g second=%g\n",first_echo,second_echo);
        // Removing an explicit parameter restores its schema default.
        auto restore=second;restore.nodes[1].params.clear();
        PreparedGraph::ParameterSnapshot reset{};
        patch_ok&=PreparedGraph::prepare_parameter_patch(second,restore,b,reset,error);
    }
    // Compare against an uninterrupted twin. Wet reverb and dry-aligned
    // spectral history must survive a trim edit while the input goes silent.
    for(const char* effect:{"native:hyperdsp_space_filter:2","native:hyperdsp_spectral_filter:1"}){
        const bool spectral=std::string_view(effect).find("spectral")!=std::string_view::npos;
        GraphSpec tail{{{effect,{{"mix",spectral?0.:1.}},{{-1,1}}}},0};
        auto ref=PreparedGraph::prepare(tail,48000,1,error),live=PreparedGraph::prepare(tail,48000,1,error);
        if(!ref||!live){patch_ok=false;continue;}
        auto changed=tail;changed.nodes[0].params["output_db"]=-6;
        PreparedGraph::ParameterSnapshot target{};
        patch_ok&=PreparedGraph::prepare_parameter_patch(tail,changed,live->parameter_snapshot(),target,error);
        double energy=0,delta=0;
        for(unsigned i=0;i<12000;++i){
            if(i==2200)live->apply_validated_parameters(target);
            float a=i<2200?.2f*std::sin(.13f*i):0,b=a;float* pa[]={&a},*pb[]={&b};
            ref->process(pa,1,1);live->process(pb,1,1);
            if(i>=2680){energy+=double(a)*a;delta=std::max(delta,double(std::abs(b-a*std::pow(10.f,-6.f/20))));}
        }
        patch_ok&=energy>1e-7&&delta<2e-6;
        std::printf("GRAPH_PATCH_TAIL effect=%s energy=%g error=%g\n",effect,energy,delta);
    }
    std::printf("GRAPH_PATCH_PASS=%d\n",patch_ok);ok&=patch_ok;
    std::printf("GRAPH_RETIME_PASS=%d\n",retime_ok);ok&=retime_ok;
    std::printf("GRAPH_TEMPO_PASS=%d\n",tempo_ok);ok&=tempo_ok;
    const double aligned_error=std::max(aligned(1),aligned(777));
    ok=ok&&aligned_error<2e-6;
    std::printf("GRAPH_XFADE_ALIGNED error=%g pass=%d\n",aligned_error,int(aligned_error<2e-6));
    GraphSpec pitch_graph{{{"native:hyperdsp_time_filter:6",{{"pitch",12},{"mix",1}},{{-1,1}}}},0};
    auto pitch=PreparedGraph::prepare(pitch_graph,48000,2,error);
    bool pitch_ok=bool(pitch)&&pitch->latency()==0;
    if(pitch){
        TimeEffect ref;TimeSettings settings;settings.mode=TimeMode::Pitch;settings.pitch=12;settings.wet=1;ref.reset(48000,2,settings);
        for(unsigned i=0;i<12000;++i){
            if(i==6000){
                auto changed=pitch_graph;changed.nodes[0].params["pitch"]=-12;changed.nodes[0].params["pitch_window_ms"]=80;
                PreparedGraph::ParameterSnapshot next{};
                pitch_ok&=PreparedGraph::prepare_parameter_patch(pitch_graph,changed,pitch->parameter_snapshot(),next,error);
                if(pitch_ok)pitch->apply_validated_parameters(next);
                settings.pitch=-12;settings.pitch_window_ms=80;ref.set(settings);
            }
            float a=.2f*std::sin(.13f*i),b=-.3f*a,c=a,d=b;
            float* pa[]={&a,&b};float* pb[]={&c,&d};
            pitch->process(pa,2,1);ref.process(pb,2,1);
            pitch_ok&=std::isfinite(a)&&std::abs(a-c)<1e-6&&std::abs(b-d)<1e-6;
        }
    }
    pitch_graph.nodes[0].params["pitch"]=25;
    pitch_ok&=!PreparedGraph::prepare(pitch_graph,48000,2,error);
    pitch_graph.nodes[0].params["pitch"]=12;pitch_graph.nodes[0].params["pitch_window_ms"]=121;
    pitch_ok&=!PreparedGraph::prepare(pitch_graph,48000,2,error);
    std::printf("GRAPH_DELAY_PITCH_PASS=%d\n",pitch_ok);ok&=pitch_ok;
    GraphSpec repeat_graph{{{"native:hyperdsp_time_filter:7",{{"delay_ms",10},{"mix",1},{"repeat_count",2},{"repeat_fade_ms",0}},{{-1,1}}}},0};
    repeat_graph.controls={{"trigger","Repeat",0,{{0,"repeat_trigger",0,1}}}};
    auto repeat=PreparedGraph::prepare(repeat_graph,48000,2,error);
    bool repeat_ok=bool(repeat)&&repeat->latency()==0;
    if(repeat){
        repeat_ok&=repeat->set_controls({{"trigger",1}},error);
        for(unsigned i=0;i<1920;++i){
            float a=i<480?.1f+float(i)*.001f:.8f,b=-.5f*a;
            const float expected=i<1440?.1f+float(i%480)*.001f:.8f;
            float* planes[]={&a,&b};repeat->process(planes,2,1);
            repeat_ok&=std::abs(a-expected)<1e-6&&std::abs(b+.5f*expected)<1e-6;
        }
    }
    std::printf("GRAPH_BEAT_REPEAT_PASS=%d\n",repeat_ok);ok&=repeat_ok;
    GraphSpec fold_graph{{{"native:hyperdsp_color_filter:6",{{"drive",20},{"oversample",4}},{{-1,1}}}},0};
    auto fold=PreparedGraph::prepare(fold_graph,48000,2,error);
    bool fold_ok=bool(fold)&&fold->latency()==24;
    if(fold){
        Color ref;ColorSettings f;f.mode=ColorMode::DampedFold;f.drive=20;f.oversample=4;ref.reset(48000,f);
        for(unsigned i=0;i<4096;++i){
            float a=.4f*std::sin(.13f*i),b=-.3f*a,c=a,d=b;float* pa[]={&a,&b};float* pb[]={&c,&d};
            fold->process(pa,2,1);ref.process(pb,2,1);
            fold_ok&=std::isfinite(a)&&std::abs(a-c)<1e-6&&std::abs(b-d)<1e-6;
        }
    }
    std::printf("GRAPH_DAMPED_FOLD_PASS=%d\n",fold_ok);ok&=fold_ok;
    // A bypass is the dry rack input, not the sum of its processed branches.
    // Preserve the original signed single input and exact rack latency.
    GraphSpec rack{{{"gain",{{"gain_db",-6}},{{-1,-.5}}},
        {"native:hyperdsp_spectral_filter:1",{{"mix",0}},{{0,1}}},
        {"gain",{},{{1,1},{-1,.5}}}},2};
    auto wet=PreparedGraph::prepare(rack,48000,2,error);
    rack.bypass_racks={{0,1}};
    auto dry=PreparedGraph::prepare(rack,48000,2,error);
    bool bypass_ok=wet&&dry&&wet->latency()==1024&&dry->latency()==wet->latency();
    if(dry)for(unsigned i=0;i<3500;++i){
        l=.4f*std::sin(.031*i);r=-l;dry->process(p,2,1);
        bypass_ok&=std::abs(l)<1e-6&&std::abs(r)<1e-6; // delayed signed dry cancels parallel direct path
    }
    auto nested=rack;nested.bypass_racks={{0},{0,1}};
    bypass_ok&=bool(PreparedGraph::prepare(nested,48000,2,error));
    auto badRack=rack;badRack.bypass_racks={{0,2}}; // boundary has two external sources / outputs
    bypass_ok&=!PreparedGraph::prepare(badRack,48000,2,error);
    badRack=rack;badRack.bypass_racks={{0,1},{1,2}};
    bypass_ok&=!PreparedGraph::prepare(badRack,48000,2,error);
    badRack=rack;badRack.bypass_racks={{99}};
    bypass_ok&=!PreparedGraph::prepare(badRack,48000,2,error);
    auto patchBefore=rack;patchBefore.bypass_racks.clear();
    if(wet){auto initial=wet->parameter_snapshot(),next=initial;
        bypass_ok&=!PreparedGraph::prepare_parameter_patch(patchBefore,rack,initial,next,error);
    }
    std::printf("RACK_BYPASS_CORE_PASS=%d\n",bypass_ok);ok=ok&&bypass_ok;
    bool profile_ok=false;
    if(wet){
        NodeTelemetryArray tel{};
        std::array<float,256> pl{},pr{};pl.fill(.2f);pr.fill(-.2f);
        float* pp[]={pl.data(),pr.data()};
        wet->set_profiling(false);
        wet->process(pp,2,256);
        auto count=wet->telemetry(tel);
        bool zero_when_off=!wet->profiling()&&count==3;
        for(unsigned i=0;i<count;++i)zero_when_off&=tel[i].process_us==0.f;
        wet->set_profiling(true);
        wet->process(pp,2,256);
        count=wet->telemetry(tel);
        bool valid_when_on=wet->profiling()&&count==3;
        float total_us=0;
        for(unsigned i=0;i<count;++i){valid_when_on&=std::isfinite(tel[i].process_us)&&tel[i].process_us>=0.f;total_us+=tel[i].process_us;}
        wet->set_profiling(false);
        count=wet->telemetry(tel);
        bool cleared_when_off=true;
        for(unsigned i=0;i<count;++i)cleared_when_off&=tel[i].process_us==0.f;
        profile_ok=zero_when_off&&valid_when_on&&cleared_when_off;
        std::printf("GRAPH_PROFILER_PASS=%d total_us=%g\n",profile_ok,total_us);
    }
    ok=ok&&profile_ok;
    bool soft_bypass_ok=false;
    {
        GraphSpec sb_before{{{"gain",{{"gain_db",-12}},{{-1,1}}}},0};
        auto sb_graph=PreparedGraph::prepare(sb_before,48000,2,error);
        if(sb_graph){
            const float expected_wet=std::pow(10.f,-12.f/20.f);
            std::array<float,240> bl{},br{};float* bp[]={bl.data(),br.data()};
            bl.fill(1.f);br.fill(-1.f);
            sb_graph->process(bp,2,240);
            bool active_ok=std::abs(bl.back()-expected_wet)<1e-4f&&std::abs(br.back()+expected_wet)<1e-4f;
            GraphSpec sb_after=sb_before;sb_after.nodes[0].bypass=true;
            PreparedGraph::ParameterSnapshot next{};
            bool patched=PreparedGraph::prepare_parameter_patch(sb_before,sb_after,sb_graph->parameter_snapshot(),next,error,sb_graph.get());
            sb_graph->apply_validated_parameters(next);
            bl.fill(1.f);br.fill(-1.f);
            sb_graph->process(bp,2,240); // half of 480-sample ~10 ms ramp
            bool mid_ok=bl.back()>expected_wet+.1f&&bl.back()<.95f;
            bl.fill(1.f);br.fill(-1.f);
            sb_graph->process(bp,2,240);
            bl.fill(1.f);br.fill(-1.f);
            sb_graph->process(bp,2,240); // settled bypassed
            bool dry_ok=std::abs(bl.back()-1.f)<1e-6f&&std::abs(br.back()+1.f)<1e-6f;
            PreparedGraph::ParameterSnapshot back{};
            bool unpatched=PreparedGraph::prepare_parameter_patch(sb_after,sb_before,next,back,error,sb_graph.get());
            sb_graph->apply_validated_parameters(back);
            for(int k=0;k<3;++k){bl.fill(1.f);br.fill(-1.f);sb_graph->process(bp,2,240);}
            bool restored_ok=std::abs(bl.back()-expected_wet)<1e-4f;
            soft_bypass_ok=active_ok&&patched&&mid_ok&&dry_ok&&unpatched&&restored_ok;
            std::printf("SOFT_BYPASS_PASS=%d active=%d patched=%d mid=%d dry=%d restored=%d\n",soft_bypass_ok,active_ok,patched,mid_ok,dry_ok,restored_ok);
        }
    }
    ok=ok&&soft_bypass_ok;
    // Settled soft bypass keeps the engine processing muted: a delay tail
    // queued before bypass must decay during bypass, not replay stale on
    // unbypass, and settled output stays dry.
    bool soft_bypass_stale_ok=false;
    {
        GraphSpec delay_spec{{{"native:hyperdsp_time_filter:1",{{"delay_ms",10},{"feedback",0},{"mix",1}},{{-1,1}}}},0};
        auto delay_graph=PreparedGraph::prepare(delay_spec,48000,1,error);
        if(delay_graph){
            std::vector<float> buf(480,0.f);float* p[]={buf.data()};
            buf[0]=1.f;delay_graph->process(p,1,240); // impulse queued, echo at 480 not yet emitted
            GraphSpec bypassed=delay_spec;bypassed.nodes[0].bypass=true;
            PreparedGraph::ParameterSnapshot snap{};
            bool patched=PreparedGraph::prepare_parameter_patch(delay_spec,bypassed,delay_graph->parameter_snapshot(),snap,error,delay_graph.get());
            delay_graph->apply_validated_parameters(snap);
            std::fill(buf.begin(),buf.end(),0.f);delay_graph->process(p,1,480); // fade-out ramp
            float settled_peak=0;
            for(int k=0;k<20;++k){std::fill(buf.begin(),buf.end(),0.f);delay_graph->process(p,1,480);
                for(float v:buf)settled_peak=std::max(settled_peak,std::abs(v));}
            PreparedGraph::ParameterSnapshot back{};
            bool unpatched=PreparedGraph::prepare_parameter_patch(bypassed,delay_spec,snap,back,error,delay_graph.get());
            delay_graph->apply_validated_parameters(back);
            float replay_peak=0;
            for(int k=0;k<10;++k){std::fill(buf.begin(),buf.end(),0.f);delay_graph->process(p,1,480);
                for(float v:buf)replay_peak=std::max(replay_peak,std::abs(v));}
            soft_bypass_stale_ok=patched&&unpatched&&settled_peak<1e-6f&&replay_peak<1e-6f;
            std::printf("SOFT_BYPASS_STALE_PASS=%d settled_peak=%g replay_peak=%g\n",soft_bypass_stale_ok,settled_peak,replay_peak);
        }
    }
    ok=ok&&soft_bypass_stale_ok;
    // E-47: Vocoder, RetroSpace, Convolution, Faust, and Csound inside PreparedGraph.
    bool e47_ok=true;
    {
        GraphSpec voc_spec{{{"native:hyperdsp_vocoder_filter:1",{{"bands",12},{"wet",1.0}},{{-1,1}}}},0};
        auto voc_g=PreparedGraph::prepare(voc_spec,48000,2,error);
        bool voc_ok=bool(voc_g)&&voc_g->latency()==0;
        if(voc_ok){
            std::array<float,512> vl{},vr{};
            for(unsigned i=0;i<512;++i){vl[i]=vr[i]=0.5f*std::sin(2.0f*3.1415926f*220.0f*i/48000.0f);}
            float* vp[]={vl.data(),vr.data()};
            voc_g->process(vp,2,512);
            double rms=0;for(unsigned i=0;i<512;++i){voc_ok&=std::isfinite(vl[i])&&std::isfinite(vr[i]);rms+=vl[i]*vl[i];}
            GraphSpec voc_after=voc_spec;voc_after.nodes[0].params["noise"]=0.5;
            PreparedGraph::ParameterSnapshot next{};
            voc_ok&=PreparedGraph::prepare_parameter_patch(voc_spec,voc_after,voc_g->parameter_snapshot(),next,error,voc_g.get());
            voc_g->apply_validated_parameters(next);
            voc_ok&=rms>1e-5;
        }
        std::printf("E47_VOCODER_PASS=%d\n",voc_ok);
        e47_ok&=voc_ok;
    }
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
    {
        GraphSpec rs_spec{{{"native:hyperdsp_retro_space_filter:1",{{"character",4},{"mix",0.5}},{{-1,1}}}},0};
        auto rs_g=PreparedGraph::prepare(rs_spec,48000,2,error);
        bool rs_ok=bool(rs_g)&&rs_g->latency()>0;
        if(rs_ok){
            std::array<float,512> rl{},rr{};rl[0]=rr[0]=0.8f;
            float* rp[]={rl.data(),rr.data()};
            rs_g->process(rp,2,512);
            for(unsigned i=0;i<512;++i)rs_ok&=std::isfinite(rl[i])&&std::isfinite(rr[i]);
            GraphSpec rs_after=rs_spec;rs_after.nodes[0].params["mix"]=0.8;
            PreparedGraph::ParameterSnapshot next{};
            rs_ok&=PreparedGraph::prepare_parameter_patch(rs_spec,rs_after,rs_g->parameter_snapshot(),next,error,rs_g.get());
            rs_g->apply_validated_parameters(next);
        }
        auto bad_ch=PreparedGraph::prepare(rs_spec,48000,6,error);
        rs_ok&=!bad_ch;
        std::printf("E47_RETRO_SPACE_PASS=%d\n",rs_ok);
        e47_ok&=rs_ok;
    }
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
    {
        GraphSpec conv_spec{{{"native:hyperdsp_convolution_filter:1",{{"decay_ms",120},{"mix",0.7},{"gain",1.0}},{{-1,1}}}},0};
        auto conv_g=PreparedGraph::prepare(conv_spec,48000,2,error);
        bool conv_ok=bool(conv_g)&&conv_g->latency()==0;
        if(conv_ok){
            std::array<float,1024> cl{},cr{};cl[0]=cr[0]=1.0f;
            float* cp[]={cl.data(),cr.data()};
            conv_g->process(cp,2,1024);
            double tail=0;for(unsigned i=1;i<1024;++i){conv_ok&=std::isfinite(cl[i])&&std::isfinite(cr[i]);tail+=cl[i]*cl[i];}
            conv_ok&=tail>1e-6;
            GraphSpec conv_after=conv_spec;conv_after.nodes[0].params["mix"]=0.25;
            PreparedGraph::ParameterSnapshot next{};
            conv_ok&=PreparedGraph::prepare_parameter_patch(conv_spec,conv_after,conv_g->parameter_snapshot(),next,error,conv_g.get());
            conv_g->apply_validated_parameters(next);
        }
        std::printf("E47_CONVOLUTION_PASS=%d\n",conv_ok);
        e47_ok&=conv_ok;
    }
#endif
#ifdef HYPERDSP_FAUST_GRAPH
    {
        GraphSpec f_spec{{{"faust:/nonexistent/hyperdsp_e47_test.dsp",{},{{-1,1}}}},0};
        f_spec.nodes[0].trusted=true;
        bool f_ok=!PreparedGraph::prepare(f_spec,48000,2,error)&&!error.empty();
        std::printf("E47_FAUST_GUARD_PASS=%d err=%s\n",f_ok,error.c_str());
        e47_ok&=f_ok;
    }
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    {
        GraphSpec c_spec{{{"csound:/nonexistent/hyperdsp_e47_test.csd",{},{{-1,1}}}},0};
        c_spec.nodes[0].trusted=true;
        bool c_ok=!PreparedGraph::prepare(c_spec,48000,2,error)&&!error.empty();
        std::printf("E47_CSOUND_GUARD_PASS=%d err=%s\n",c_ok,error.c_str());
        e47_ok&=c_ok;
    }
#endif
    ok=ok&&e47_ok;
    // BUG-1: omitting continuous keys in live parameter patches restores defaults while preserving structural fields.
    bool bug1_ok=true;
    {
        GraphSpec voc_spec{{{"native:hyperdsp_vocoder_filter:1",{{"bands",8},{"wet",0.2}},{{-1,1}}}},0};
        auto voc_g=PreparedGraph::prepare(voc_spec,48000,2,error);
        bool voc_ok=bool(voc_g);
        if(voc_ok){
            GraphSpec voc_after=voc_spec;
            voc_after.nodes[0].params={{"bands",8}};
            PreparedGraph::ParameterSnapshot next{};
            voc_ok&=PreparedGraph::prepare_parameter_patch(voc_spec,voc_after,voc_g->parameter_snapshot(),next,error,voc_g.get());
            voc_g->apply_validated_parameters(next);
            const auto voc_snapshot=voc_g->parameter_snapshot();
            const auto& vs=std::get<VocoderSettings>(voc_snapshot.nodes[0].base);
            voc_ok&=vs.wet==VocoderSettings{}.wet&&vs.bands==8;
        }
        std::printf("BUG1_VOCODER_DEFAULT_PASS=%d\n",voc_ok);
        bug1_ok&=voc_ok;
    }
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
    {
        GraphSpec rs_spec{{{"native:hyperdsp_retro_space_filter:1",{{"character",4},{"mix",0.1}},{{-1,1}}}},0};
        auto rs_g=PreparedGraph::prepare(rs_spec,48000,2,error);
        bool rs_ok=bool(rs_g);
        if(rs_ok){
            GraphSpec rs_after=rs_spec;
            rs_after.nodes[0].params={{"character",4}};
            PreparedGraph::ParameterSnapshot next{};
            rs_ok&=PreparedGraph::prepare_parameter_patch(rs_spec,rs_after,rs_g->parameter_snapshot(),next,error,rs_g.get());
            rs_g->apply_validated_parameters(next);
            const auto rs_snapshot=rs_g->parameter_snapshot();
            const auto& rss=std::get<RetroSpaceSettings>(rs_snapshot.nodes[0].base);
            rs_ok&=rss.mix==RetroSpaceSettings{}.mix&&rss.character==4;
        }
        std::printf("BUG1_RETRO_SPACE_DEFAULT_PASS=%d\n",rs_ok);
        bug1_ok&=rs_ok;
    }
#endif
    ok=ok&&bug1_ok;
    // Soft bypass latency alignment: a latency-bearing soft-bypassed node keeps exact own_latency dry alignment.
    bool soft_bypass_lat_ok=true;
    {
        GraphSpec sb_spec{{{"native:hyperdsp_color_filter:1",{{"oversample",4},{"drive",12}},{{-1,1}}}},0};
        sb_spec.nodes[0].bypass=true;
        auto sb_g=PreparedGraph::prepare(sb_spec,48000,2,error);
        const unsigned lat=sb_g?sb_g->latency():0;
        bool lat_ok=bool(sb_g)&&lat>0&&lat<2048;
        if(lat_ok){
            const unsigned total=lat+256;
            std::vector<float> l(total,0.f),r(total,0.f);
            l[0]=1.f;r[0]=-0.75f;
            float* p[]={l.data(),r.data()};
            sb_g->process(p,2,total);
            bool finite=true;
            for(unsigned i=0;i<total;++i)finite&=std::isfinite(l[i])&&std::isfinite(r[i]);
            bool before_zero=true;
            for(unsigned i=0;i<lat;++i)before_zero&=std::abs(l[i])<1e-6f&&std::abs(r[i])<1e-6f;
            const bool impulse_aligned=std::abs(l[lat]-1.f)<1e-6f&&std::abs(r[lat]+0.75f)<1e-6f;
            // Toggle back active and verify crossfade stays finite with no dropouts.
            GraphSpec sb_on=sb_spec;sb_on.nodes[0].bypass=false;
            PreparedGraph::ParameterSnapshot next{};
            bool unpatched=PreparedGraph::prepare_parameter_patch(sb_spec,sb_on,sb_g->parameter_snapshot(),next,error,sb_g.get());
            sb_g->apply_validated_parameters(next);
            std::vector<float> fl(512,0.25f),fr(512,0.25f);
            float* fp[]={fl.data(),fr.data()};
            sb_g->process(fp,2,512);
            bool fade_finite=true;
            for(unsigned i=0;i<512;++i)fade_finite&=std::isfinite(fl[i])&&std::isfinite(fr[i]);
            lat_ok=finite&&before_zero&&impulse_aligned&&unpatched&&fade_finite;
            std::printf("SOFT_BYPASS_LATENCY_PASS=%d lat=%u aligned=%d before_zero=%d fade_finite=%d\n",lat_ok,lat,impulse_aligned,before_zero,fade_finite);
        }else{
            std::printf("SOFT_BYPASS_LATENCY_PASS=0 lat=%u\n",lat);
        }
        soft_bypass_lat_ok&=lat_ok;
    }
    ok=ok&&soft_bypass_lat_ok;
    bool script_guard_ok=true;
    const auto dir=std::filesystem::temp_directory_path()/("hyperdsp-script-guard-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    // Create our own empty directory. Missing-file checks must use a native
    // absolute path; "/nonexistent" is root-relative, not absolute, on Windows.
    if(!std::filesystem::create_directory(dir,ec)||ec){
        std::fprintf(stderr,"Could not create script guard fixture directory\n");
        return 1;
    }
    {
        auto parse=[&](const std::string& raw,GraphSpec& out){out={};return graph_json::parse(raw,out,error);};
        const std::string untrusted=R"({"schema":1,"nodes":[{"effect":"faust:/nonexistent/guard.dsp","inputs":[{"source":-1,"weight":1}]}],"output":0})";
        GraphSpec parsed;
        script_guard_ok&=parse(untrusted,parsed)&&parsed.nodes.size()==1&&!parsed.nodes[0].trusted;
        script_guard_ok&=!PreparedGraph::prepare(parsed,48000,2,error)&&error.find("trusted")!=std::string::npos;
        const std::string trusted=R"({"schema":1,"nodes":[{"effect":"faust:/nonexistent/guard.dsp","trusted":true,"inputs":[{"source":-1,"weight":1}]}],"output":0})";
        script_guard_ok&=parse(trusted,parsed)&&parsed.nodes.size()==1&&parsed.nodes[0].trusted;
#ifdef HYPERDSP_FAUST_GRAPH
        const auto missing_faust=dir/"missing.dsp";
        parsed.nodes[0].effect="faust:"+platform::utf8_path(missing_faust);
        const bool missing_faust_ok=missing_faust.is_absolute()&&!PreparedGraph::prepare(parsed,48000,2,error)&&error.find("regular file")!=std::string::npos;
        std::printf("FAUST_MISSING_NATIVE_PATH_PASS=%d\n",missing_faust_ok);
        script_guard_ok&=missing_faust_ok;
        auto relative=parsed;relative.nodes[0].effect="faust:relative.dsp";
        script_guard_ok&=!PreparedGraph::prepare(relative,48000,2,error)&&error.find("absolute")!=std::string::npos;
#endif
        const std::string wrong_type=R"({"schema":1,"nodes":[{"effect":"faust:/nonexistent/guard.dsp","trusted":1,"inputs":[{"source":-1,"weight":1}]}],"output":0})";
        script_guard_ok&=!parse(wrong_type,parsed);
        const std::string native_trusted=R"({"schema":1,"nodes":[{"effect":"gain","trusted":true,"inputs":[{"source":-1,"weight":1}]}],"output":0})";
        script_guard_ok&=parse(native_trusted,parsed)&&!PreparedGraph::prepare(parsed,48000,2,error);
#ifdef HYPERDSP_CSOUND_GRAPH
        GraphSpec csound{{{"csound:/nonexistent/guard.csd",{},{{-1,1}}}},0};
        script_guard_ok&=!PreparedGraph::prepare(csound,48000,2,error)&&error.find("trusted")!=std::string::npos;
        csound.nodes[0].trusted=true;
        const auto missing_csound=dir/"missing.csd";
        csound.nodes[0].effect="csound:"+platform::utf8_path(missing_csound);
        const bool missing_csound_ok=missing_csound.is_absolute()&&!PreparedGraph::prepare(csound,48000,2,error)&&error.find("regular file")!=std::string::npos;
        std::printf("CSOUND_MISSING_NATIVE_PATH_PASS=%d\n",missing_csound_ok);
        script_guard_ok&=missing_csound_ok;
        csound.nodes[0].effect="csound:relative.csd";
        script_guard_ok&=!PreparedGraph::prepare(csound,48000,2,error)&&error.find("absolute")!=std::string::npos;
#endif
        GraphSpec patch_before{{{"gain",{},{{-1,1}}}},0},patch_after=patch_before;
        patch_after.nodes[0].trusted=true;
        PreparedGraph::ParameterSnapshot current{},next{};
        script_guard_ok&=!PreparedGraph::prepare_parameter_patch(patch_before,patch_after,current,next,error);
    }
    {
        const auto read=[&](const std::filesystem::path& path,std::string_view extension){
            try{return read_external_script(platform::utf8_path(path),extension).source;}catch(...){return std::string{};}
        };
        const auto good=dir/"good.dsp";
        {std::ofstream out(good,std::ios::binary);out<<"process = _;";}
        script_guard_ok&=read(good,".dsp")=="process = _;";
#ifdef HYPERDSP_FAUST_GRAPH
        {
            GraphSpec faust_spec{{{"faust:"+platform::utf8_path(good),{},{{-1,1}}}},0};
            faust_spec.nodes[0].trusted=true;
            auto faust_graph=PreparedGraph::prepare(faust_spec,48000,2,error);
            // Faust exposes no latency contract: assumed zero own
            // latency must be reported as unknown.
            const bool faust_latency_unknown=faust_graph&&faust_graph->latency()==0&&!faust_graph->latency_known();
            std::printf("FAUST_UNKNOWN_LATENCY_PASS=%d err=%s\n",faust_latency_unknown,error.c_str());
            script_guard_ok&=faust_latency_unknown;
        }
#endif
        script_guard_ok&=read(good,".csd").empty();
        script_guard_ok&=read(std::filesystem::path("relative.dsp"),".dsp").empty();
        script_guard_ok&=read(dir/"missing.dsp",".dsp").empty();
        std::filesystem::create_directory(dir/"folder.dsp",ec);
        script_guard_ok&=read(dir/"folder.dsp",".dsp").empty();
        const auto empty=dir/"empty.dsp";
        {std::ofstream out(empty);}
        script_guard_ok&=read(empty,".dsp").empty();
        const auto large=dir/"large.dsp";
        {std::ofstream out(large,std::ios::binary);out<<std::string(external_script_limit+1,'x');}
        script_guard_ok&=read(large,".dsp").empty();
        const auto exact=dir/"exact.dsp";
        {std::ofstream out(exact,std::ios::binary);out<<std::string(external_script_limit,'x');}
        script_guard_ok&=read(exact,".dsp").size()==external_script_limit;
#ifdef __linux__
        const auto fifo=dir/"pipe.dsp";
        script_guard_ok&=::mkfifo(fifo.c_str(),0600)==0;
        script_guard_ok&=read(fifo,".dsp").empty();
#endif
        std::filesystem::remove_all(dir,ec);
    }
    std::printf("SCRIPT_GUARD_PASS=%d\n",script_guard_ok);
    ok=ok&&script_guard_ok;
    std::printf("GRAPH_CORE cancellation=%g latency=%u pass=%d\n",max_error,g.latency(),ok);
    ok &= verify_elastic_graph();
    return ok?0:1;
}
