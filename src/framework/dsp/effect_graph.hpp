#pragma once
#include "parameter_schema.hpp"
#include "external_script.hpp"
#include "node_telemetry.hpp"
#include "fractional_delay.hpp"
#include "engines/mic_dsp_engine.hpp"
#include "ladspa_engine.hpp"
#include "clap_engine.hpp"
#include "lv2_engine.hpp"
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
#include "retro_space.hpp"
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
#include "convolution.hpp"
#endif
#ifdef HYPERDSP_FAUST_GRAPH
#pragma push_macro("signals")
#undef signals
#pragma push_macro("slots")
#undef slots
#pragma push_macro("emit")
#undef emit
#include "faust_effect.hpp"
#pragma pop_macro("emit")
#pragma pop_macro("slots")
#pragma pop_macro("signals")
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
#include "csound_effect.hpp"
#endif
#include <fstream>
#include <filesystem>
#include <memory>
#include <variant>
#include <functional>
#include <charconv>
#include <chrono>
#include <set>
#include <type_traits>
namespace hyperdsp {
struct GraphEdge {int source=-1;double weight=1;bool operator==(const GraphEdge&)const=default;};
struct GraphNode {std::string effect;Parameters params;std::vector<GraphEdge> inputs;ClapState clap_state={};Lv2State lv2_state={};bool bypass=false;bool trusted=false;};
struct GraphBinding {int node;std::string parameter;double low,high;bool operator==(const GraphBinding&)const=default;};
struct GraphControl {std::string id,name;double initial=0;std::vector<GraphBinding> bindings;bool operator==(const GraphControl&)const=default;};
struct GraphRoute {std::string control;RouteConfig config;std::string channel,category,formula;bool operator==(const GraphRoute&)const=default;};
struct GraphSpec {std::vector<GraphNode> nodes;int output=-1;std::vector<GraphControl> controls;std::vector<GraphRoute> routes;std::vector<std::vector<int>> bypass_racks;};
struct RackBypassPlan {std::vector<int> members;int input=-1,output=-1;double weight=1;};
inline bool resolve_rack_bypass(const GraphSpec& s,std::vector<RackBypassPlan>& plans,std::string& error){
    const int count=int(s.nodes.size());
    auto fail=[&](const char* why){error=why;return false;};
    if(s.bypass_racks.size()>31||count>16)return fail("Rack bypass limit exceeded");
    std::vector<RackBypassPlan> all;
    for(const auto& members:s.bypass_racks){
        if(members.empty()||members.size()>16||members.front()<0||members.back()>=count||
           !std::is_sorted(members.begin(),members.end())||std::adjacent_find(members.begin(),members.end())!=members.end())
            return fail("Invalid rack bypass members");
        for(auto& other:all){
            std::vector<int> overlap;
            std::set_intersection(members.begin(),members.end(),other.members.begin(),other.members.end(),std::back_inserter(overlap));
            if(members==other.members||(!overlap.empty()&&overlap.size()!=members.size()&&overlap.size()!=other.members.size()))
                return fail("Overlapping or duplicate rack bypass");
        }
        auto has=[&](int n){return std::binary_search(members.begin(),members.end(),n);};
        RackBypassPlan plan;plan.members=members;
        std::set<int> inputs,outputs;unsigned entering=0;
        for(int i=0;i<count;++i){
            if(has(i)){
                if(s.nodes[i].effect.starts_with("ladspa:")||s.nodes[i].effect.starts_with("lv2:"))return fail("Rack bypass requires known effect latency (LADSPA/LV2 are unsupported)");
                if(i==s.output)outputs.insert(i);
            }
            for(const auto& edge:s.nodes[i].inputs){
                if(edge.source<-1||edge.source>=count||!std::isfinite(edge.weight)||std::abs(edge.weight)>4)return fail("Invalid rack edge");
                if(has(i)&&!has(edge.source)){inputs.insert(edge.source);++entering;plan.weight=edge.weight;}
                if(!has(i)&&has(edge.source))outputs.insert(edge.source);
            }
        }
        if(inputs.size()!=1||outputs.size()!=1)return fail("Rack bypass requires one upstream signal and one output node");
        plan.input=*inputs.begin();plan.output=*outputs.begin();
        // Multiple internal branches share one dry input; their mix weights
        // are rack processing. A lone crossing cable retains its signed gain.
        if(entering>1)plan.weight=1;
        std::set<int> reachable;
        std::function<void(int)> visit=[&](int i){
            if(!has(i)||!reachable.insert(i).second)return;
            for(auto& edge:s.nodes[i].inputs)visit(edge.source);
        };
        visit(plan.output);
        if(reachable.size()!=members.size())return fail("Rack bypass requires a connected rack");
        all.push_back(std::move(plan));
    }
    // A bypassed parent dominates its bypassed children.
    plans.clear();
    for(auto& p:all){
        if(std::none_of(all.begin(),all.end(),[&](const auto& q){
            return q.members.size()>p.members.size()&&std::includes(q.members.begin(),q.members.end(),p.members.begin(),p.members.end());
        }))plans.push_back(p);
    }
    return true;
}
// Keep the existing 64 KiB graph-document limit, including hex encoding.
inline constexpr size_t graph_clap_state_limit=24*1024;
inline bool capture_clap_effect_state(const std::string& identity,const Parameters& params,unsigned rate,unsigned channels,
                                      const std::vector<std::string>& allowed,ClapState& state,std::string& error){
    error.clear();
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
    if(!identity.starts_with("clap:")||std::find(allowed.begin(),allowed.end(),identity)==allowed.end()){
        error="CLAP effect not in the local scanned catalog";return false;
    }
    auto id=identity.substr(5);auto sep=id.find('\t');
    ClapEngine engine;
    if(sep==std::string::npos||!engine.open(id.substr(0,sep),id.substr(sep+1),rate,channels)){
        error="Cannot prepare compatible CLAP effect";return false;
    }
    for(auto& [key,value]:params){
        int i=engine.find(key);
        if(i<0||!engine.valid(unsigned(i),value)){error="Invalid CLAP parameter: "+key;return false;}
        engine.set(unsigned(i),value);
    }
    std::array<float,8> samples{};std::array<float*,8> planes{};
    for(unsigned c=0;c<channels;++c)planes[c]=&samples[c];
    engine.process(planes.data(),channels,1);
    auto captured=engine.snapshot();
    if(!captured||captured->size()>graph_clap_state_limit){
        error="Native effect state unavailable, failed or exceeds 24 KiB";return false;
    }
    state=std::move(captured);return true;
#else
    error="CLAP effect hosting requires Linux";return false;
#endif
}
inline bool capture_lv2_effect_state(const std::string& identity,const Parameters& params,unsigned rate,unsigned channels,
                                     const std::vector<std::string>& allowed,Lv2State& state,std::string& error){
    error.clear();
#ifdef __linux__
    if(!identity.starts_with("lv2:")||std::find(allowed.begin(),allowed.end(),identity)==allowed.end()){
        error="LV2 effect not in the local qualified catalog";return false;
    }
    auto id=identity.substr(4);auto sep=id.find('\t');
    Lv2Engine engine;
    if(sep==std::string::npos||!engine.open(id.substr(0,sep),id.substr(sep+1),rate,channels,error))return false;
    for(auto& [key,value]:params){
        int i=engine.find(key);
        if(i<0||!engine.valid(unsigned(i),value)){error="Invalid LV2 parameter: "+key;return false;}
        engine.set(unsigned(i),value);
    }
    if(!engine.prepare_latency(error))return false;
    std::array<float,8> samples{};std::array<float*,8> planes{};
    for(unsigned c=0;c<channels;++c)planes[c]=&samples[c];
    engine.process(planes.data(),channels,1);
    auto captured=engine.snapshot(error);
    if(!captured)return false;
    state=std::move(captured);return true;
#else
    error="LV2 effect hosting requires Linux";return false;
#endif
}
inline bool graph_control_id(std::string_view id){
    if(id.empty()||id.size()>32)return false;
    for(char c:id)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'))return false;
    return true;
}
template<class T> struct GraphSnapshotType {using type=T;};
template<> struct GraphSnapshotType<ColorSettings>{using type=ColorSettingsBase;};
template<> struct GraphSnapshotType<SpectralSettings>{using type=SpectralSettingsBase;};
template<> struct GraphSnapshotType<FilterSettings>{using type=FilterSettingsBase;};
template<> struct GraphSnapshotType<DynamicsSettings>{using type=DynamicsSettingsBase;};
template<> struct GraphSnapshotType<TimeSettings>{using type=TimeSettingsBase;};
template<> struct GraphSnapshotType<SpaceSettings>{using type=SpaceSettingsBase;};
template<> struct GraphSnapshotType<FormantSettings>{using type=FormantSettingsBase;};
template<class T> struct GraphSnapshotVariant;
template<class... Ts> struct GraphSnapshotVariant<std::variant<Ts...>>{using type=std::variant<typename GraphSnapshotType<Ts>::type...>;};
template<class T>
typename GraphSnapshotType<T>::type graph_snapshot_value(const T& value){
    using S=typename GraphSnapshotType<T>::type;
    if constexpr(std::is_same_v<S,T>)return value;
    else return S(value);
}
class PreparedGraph {
    static constexpr unsigned chunk=256;
    // Graph edges have fixed integer latency, not fractional read heads.
    // A zero-initialized ring of exactly delay samples per channel is enough.
    struct Edge {
        int source;float weight;unsigned delay;
        std::vector<float> history;
        unsigned position=0;
    };
    struct MicNode {
        std::array<stts::MicDspEngine,8> engines;
        void reset(unsigned rate,unsigned count,int mode,MicSettings s){
            count_=count;
            for(unsigned c=0;c<count;++c){
                engines[c].configure(stts::MicDspEngine::Profile(mode),rate);
                engines[c].set_parameters(s.vibe,s.resonance);
            }
        }
        unsigned count_=0;
        void set(MicSettings s){for(unsigned c=0;c<count_;++c)engines[c].set_parameters(s.vibe,s.resonance);}
        void process(float*const* p,unsigned channels,unsigned frames){
            for(unsigned c=0;c<channels;++c)engines[c].process(p[c],frames);
        }
    };
    static constexpr unsigned max_controls=8;
    using Values=std::array<double,max_controls>;
    struct Mapping {unsigned control;std::string key;double lo,hi;double value(const Values& v)const{return std::lerp(lo,hi,v[control]);}};
    struct GainNode {
        LinearRamp gain;
        unsigned ramp=480;
        void set(float db){gain.set(std::pow(10.f,db/20),ramp);}
        void process(float*const* p,unsigned channels,unsigned frames){
            for(unsigned j=0;j<frames;++j){float v=gain.next();for(unsigned c=0;c<channels;++c)p[c][j]*=v;}
        }
    };
public:
    // All settings are plain fixed-size data. The control owner prepares a
    // complete latest-wins target; audio alone modifies the running engines.
    struct LadspaBase {
        std::array<float,max_ports> ports{};
        float wet=1,input=0,output=0;
    };
    struct ExternalBase {
        std::array<float,max_ports> values{};
        unsigned count=0;
    };
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
    static inline constexpr FloatParameter<RetroSpaceSettings> retro_space_parameters[]={
        {"reverb_send","Reverb input send",0,1,.01,"",&RetroSpaceSettings::reverb_send},
        {"chorus_send","Chorus input send",0,1,.01,"",&RetroSpaceSettings::chorus_send},
        {"mix","Wet / dry",0,1,.01,"",&RetroSpaceSettings::mix},
        {"input_db","Input gain",-24,24,.1," dB",&RetroSpaceSettings::input_db},
        {"output_db","Output gain",-24,24,.1," dB",&RetroSpaceSettings::output_db}};
#endif
    struct VocoderNode {
        std::unique_ptr<Vocoder> engine=std::make_unique<Vocoder>();
        unsigned rate=48000;
        void reset(unsigned r,const VocoderSettings& s){rate=r;engine->apply(VocoderConfig::prepare(r,s));}
        void set(const VocoderSettings& s){engine->apply(VocoderConfig::prepare(rate,s));}
        void process(float*const* p,unsigned ch,unsigned n){engine->process(p,ch,n);}
    };
#ifdef HYPERDSP_CONVOLUTION_GRAPH
    struct ConvolutionNode {
        std::unique_ptr<Convolution> engine=std::make_unique<Convolution>();
        float mix=.5f,gain=1.f;
        void set(const ConvolutionGraphSettings& s){mix=s.mix;gain=s.gain;}
        void process(float*const* p,unsigned ch,unsigned n){engine->process(p,ch,n,mix,gain);}
    };
#endif
#ifdef HYPERDSP_FAUST_GRAPH
    struct FaustNode {
        std::unique_ptr<FaustEffect> engine;
        std::array<float,FaustEffect::max_controls> values{};
        void process(float*const* p,unsigned ch,unsigned n){if(engine)engine->process(p,ch,n,values);}
    };
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    struct CsoundNode {
        std::unique_ptr<CsoundEffect> engine;
        std::array<float,CsoundEffect::max_controls> values{};
        void process(float*const* p,unsigned ch,unsigned n){if(engine)engine->process(p,ch,n,values);}
    };
#endif
    using BaseSettings=std::variant<std::monostate,float,NeuralSettings,AmpSettings,PedalSettings,ColorSettings,SpectralSettings,FilterSettings,DynamicsSettings,MultibandSettings,StereoSettings,TransientSettings,BandTransientSettings,DynamicEqSettings,TimeSettings,SpaceSettings,FormantSettings,MicSettings,VocoderSettings,ConvolutionGraphSettings
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
    ,RetroSpaceSettings
#endif
    ,LadspaBase,ExternalBase>;
    using SnapshotBaseSettings=typename GraphSnapshotVariant<BaseSettings>::type;
    struct ParameterEntry {BaseSettings base;uint64_t version=0;bool bypass=false;};
    struct SnapshotParameterEntry {SnapshotBaseSettings base;uint64_t version=0;bool bypass=false;};
    struct ParameterSnapshot {
        std::array<SnapshotParameterEntry,16> nodes{};
        uint64_t revision=0;
    };
    static_assert(std::is_trivially_copyable_v<ParameterSnapshot>);
    static SnapshotBaseSettings snapshot_base(const BaseSettings& base){
        return std::visit([](const auto& value)->SnapshotBaseSettings{return graph_snapshot_value(value);},base);
    }
    template<class Full,class Base>
    static Full restore_base(const Base& value,const BaseSettings& current){
        Full result;
        if(auto* old=std::get_if<Full>(&current))result=*old;
        static_cast<Base&>(result)=value;
        return result;
    }
    static BaseSettings full_base(const SnapshotBaseSettings& base,const BaseSettings& current){
        return std::visit([&](const auto& value)->BaseSettings{
            using S=std::decay_t<decltype(value)>;
            if constexpr(std::is_same_v<S,ColorSettingsBase>)return restore_base<ColorSettings>(value,current);
            else if constexpr(std::is_same_v<S,SpectralSettingsBase>)return restore_base<SpectralSettings>(value,current);
            else if constexpr(std::is_same_v<S,FilterSettingsBase>)return restore_base<FilterSettings>(value,current);
            else if constexpr(std::is_same_v<S,DynamicsSettingsBase>)return restore_base<DynamicsSettings>(value,current);
            else if constexpr(std::is_same_v<S,TimeSettingsBase>)return restore_base<TimeSettings>(value,current);
            else if constexpr(std::is_same_v<S,SpaceSettingsBase>)return restore_base<SpaceSettings>(value,current);
            else if constexpr(std::is_same_v<S,FormantSettingsBase>)return restore_base<FormantSettings>(value,current);
            else return value;
        },base);
    }
    static SnapshotParameterEntry snapshot_entry(const ParameterEntry& entry){
        SnapshotParameterEntry result;
        result.base=snapshot_base(entry.base);result.version=entry.version;result.bypass=entry.bypass;
        return result;
    }
    static ParameterEntry full_entry(const SnapshotParameterEntry& entry,const ParameterEntry& current){
        ParameterEntry result;
        result.base=full_base(entry.base,current.base);result.version=entry.version;result.bypass=entry.bypass;
        return result;
    }
private:
    struct Node {
        std::variant<GainNode,std::unique_ptr<Neural>,std::unique_ptr<Amp>,std::unique_ptr<Pedal>,std::unique_ptr<Color>,std::unique_ptr<Spectral>,std::unique_ptr<NativeFilter>,std::unique_ptr<Dynamics>,std::unique_ptr<Multiband>,std::unique_ptr<Stereo>,std::unique_ptr<Transient>,std::unique_ptr<BandTransient>,std::unique_ptr<DynamicEq>,std::unique_ptr<TimeEffect>,std::unique_ptr<Space>,std::unique_ptr<Formant>,std::unique_ptr<MicNode>,std::unique_ptr<LadspaEngine>,VocoderNode
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
        ,std::unique_ptr<RetroSpace>
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
        ,ConvolutionNode
#endif
#ifdef HYPERDSP_FAUST_GRAPH
        ,FaustNode
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
        ,CsoundNode
#endif
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
        ,std::unique_ptr<ClapEngine>
#endif
#ifdef __linux__
        ,std::unique_ptr<Lv2Engine>
#endif
        > engine{GainNode{}};
        std::function<void(const Values&)> apply;
        ParameterEntry parameters;
        bool mapped=false,bypassed=false,soft_bypass=false;
        LinearRamp bypass_wet;
        unsigned bypass_ramp=480;
        std::vector<Edge> inputs;
        std::vector<float> audio,dry,dry_history;
        unsigned latency=0,own_latency=0,dry_pos=0;
    };
    std::vector<Node> nodes_;
    std::vector<TimeEffect*> tempo_nodes_; // immutable after preparation, audio-owned engines
    std::vector<unsigned> order_;
    unsigned channels_=0,latency_=0;
    int output_=-1;
    bool unknown_latency_=false;
    bool profile_=false;
    std::array<uint64_t,16> node_ns_{};
    std::vector<GraphControl> controls_;
    Values values_{},current_{},morph_start_{},effective_{},offsets_{},sums_{};
    unsigned morph_total_=0,morph_elapsed_=0,morph_tick_=0;
    ModulationMatrix modulation_;
    static constexpr unsigned control_quantum=64;
    unsigned quantum_position_=0;
    bool reactive_=false;
    uint64_t parameter_revision_=0;
    void apply_effective(){
        auto next=current_;
        for(unsigned i=0;i<controls_.size();++i)next[i]=std::clamp(next[i]+offsets_[i],0.,1.);
        if(next!=effective_){for(auto& n:nodes_)if(n.mapped&&n.apply)n.apply(next);effective_=next;}
    }

    template<class S,class E,size_t N>
    static bool bind_native(Node& node,E* engine,S& settings,const FloatParameter<S>(&schema)[N],
        const std::vector<Mapping>& mappings,const Values& values,int short_mode=0){
        for(auto& m:mappings){
            auto temp=settings;
            if(!assign_parameter(temp,schema,m.key,m.lo)||!assign_parameter(temp,schema,m.key,m.hi))return false;
            if(short_mode>=3&&short_mode<=5&&m.key=="delay_ms"&&(std::min(m.lo,m.hi)<.1||std::max(m.lo,m.hi)>short_delay_max(short_mode)))return false;
        }
        node.parameters.base=settings;
        node.mapped=!mappings.empty();
        auto resolve=[&node,mappings,&schema](const Values& v){
            auto out=std::get<S>(node.parameters.base);
            for(auto& m:mappings)assign_parameter(out,schema,m.key,m.value(v));
            return out;
        };
        settings=resolve(values);
        node.apply=[engine,resolve](const Values& v){engine->set(resolve(v));};
        return true;
    }

    // Structural parameters are deliberately absent from these schemas.
    // Rebuild only changed base fields, restoring mode-aware defaults when
    // a JSON key disappears. Unchanged fixed configuration is copied.
    template<class S,size_t N>
    static bool patch_fields(S& base,const S& defaults,const FloatParameter<S>(&schema)[N],
                             const Parameters& before,const Parameters& after){
        for(auto& [key,value]:after){
            auto old=before.find(key);
            if(old!=before.end()&&old->second==value)continue;
            if(!assign_parameter(base,schema,key,value))return false;
        }
        for(auto& [key,value]:before)if(!after.contains(key)){
            bool found=false;
            for(const auto& field:schema)if(key==field.key){field.get(base)=field.get(defaults);found=true;break;}
            if(!found)return false;
        }
        return true;
    }

    // Only immutable prepared port metadata is read by the control owner.
    // The mutable audio-engine values are never consulted for validation.
    static bool patch_ladspa(LadspaBase& base,const LadspaEngine& engine,
                             const Parameters& before,const Parameters& after){
        auto assign=[&](const std::string& k,double v,bool reset){
            if(k=="mix"||k=="input_db"||k=="output_db"){
                const double lo=k=="mix"?0:-24,hi=k=="mix"?1:24;
                if(!reset&&(!std::isfinite(v)||v<lo||v>hi))return false;
                (k=="mix"?base.wet:k=="input_db"?base.input:base.output)=
                    reset?(k=="mix"?1.f:0.f):float(v);
                return true;
            }
            auto c=std::find_if(engine.controls.begin(),engine.controls.end(),[&](const auto& port){return key(port.port)==k;});
            if(c==engine.controls.end()||c->integer||c->toggle)return false;
            if(!reset&&(!std::isfinite(v)||v<c->min||v>c->max))return false;
            base.ports[c->port]=reset?c->initial:float(v);return true;
        };
        for(const auto& [k,v]:after){
            auto old=before.find(k);
            if(old!=before.end()&&old->second==v)continue;
            if(!assign(k,v,false))return false;
        }
        for(const auto& [k,v]:before)if(!after.contains(k)&&!assign(k,v,true))return false;
        return true;
    }
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
    static bool patch_clap(ExternalBase& base,const ClapEngine& engine,
                           const Parameters& before,const Parameters& after){
        if(base.count>engine.parameters.size()||base.count>max_ports)return false;
        auto assign=[&](const std::string& k,double v,bool reset){
            int i=engine.find(k);
            if(i<0||unsigned(i)>=base.count)return false;
            const auto& p=engine.parameters[unsigned(i)];
            if(p.stepped||!p.automatable)return false;
            if(!reset&&!engine.valid(unsigned(i),v,true))return false;
            base.values[unsigned(i)]=float(reset?p.initial:v);
            return true;
        };
        for(const auto& [k,v]:after){
            auto old=before.find(k);
            if(old!=before.end()&&old->second==v)continue;
            if(!assign(k,v,false))return false;
        }
        for(const auto& [k,v]:before)if(!after.contains(k)&&!assign(k,v,true))return false;
        return true;
    }
#endif
#ifdef __linux__
    static bool patch_lv2(ExternalBase& base,const Lv2Engine& engine,
                          const Parameters& before,const Parameters& after){
        const auto& controls=engine.controls();
        if(base.count>controls.size()||base.count>max_ports)return false;
        auto assign=[&](const std::string& k,double v,bool reset){
            int i=engine.find(k);
            if(i<0||unsigned(i)>=base.count)return false;
            const auto& c=controls[unsigned(i)];
            if(c.stepped||!c.choices.empty()||c.immediate)return false;
            if(!reset&&!engine.valid(unsigned(i),v,true))return false;
            base.values[unsigned(i)]=reset?c.initial:float(v);
            return true;
        };
        for(const auto& [k,v]:after){
            auto old=before.find(k);
            if(old!=before.end()&&old->second==v)continue;
            if(!assign(k,v,false))return false;
        }
        for(const auto& [k,v]:before)if(!after.contains(k)&&!assign(k,v,true))return false;
        return true;
    }
#endif
    static bool patch_node(BaseSettings& value,const Parameters& before,const Parameters& after){
        return std::visit([&](auto& base)->bool{
            using S=std::decay_t<decltype(base)>;
            if constexpr(std::is_same_v<S,std::monostate>)return false;
            else if constexpr(std::is_same_v<S,float>){
                if(after.size()>1)return false;
                if(after.empty()){base=0;return true;}
                auto it=after.find(gain_key);
                if(it==after.end()||!std::isfinite(it->second)||it->second<gain_min||it->second>gain_max)return false;
                base=float(it->second);return true;
            }
            else if constexpr(std::is_same_v<S,NeuralSettings>)return patch_fields(base,S{},neural_parameters,before,after);
            else if constexpr(std::is_same_v<S,AmpSettings>)return patch_fields(base,S{},amp_parameters,before,after);
            else if constexpr(std::is_same_v<S,PedalSettings>)return patch_fields(base,S{},pedal_parameters,before,after);
            else if constexpr(std::is_same_v<S,ColorSettings>)return patch_fields(base,S{},color_parameters,before,after);
            else if constexpr(std::is_same_v<S,SpectralSettings>)return patch_fields(base,S{},spectral_parameters,before,after);
            else if constexpr(std::is_same_v<S,FilterSettings>)return patch_fields(base,S{},native_parameters,before,after);
            else if constexpr(std::is_same_v<S,DynamicsSettings>)return patch_fields(base,S{},dynamics_parameters,before,after);
            else if constexpr(std::is_same_v<S,MultibandSettings>)return patch_fields(base,S{},multiband_parameters,before,after);
            else if constexpr(std::is_same_v<S,StereoSettings>)return patch_fields(base,S{},stereo_parameters,before,after);
            else if constexpr(std::is_same_v<S,TransientSettings>)return patch_fields(base,S{},transient_parameters,before,after);
            else if constexpr(std::is_same_v<S,BandTransientSettings>)return patch_fields(base,S{},band_transient_parameters,before,after);
            else if constexpr(std::is_same_v<S,DynamicEqSettings>)return patch_fields(base,S{},dynamic_eq_parameters,before,after);
            else if constexpr(std::is_same_v<S,SpaceSettings>)return patch_fields(base,S{},space_parameters,before,after);
            else if constexpr(std::is_same_v<S,FormantSettings>)return patch_fields(base,S{},formant_parameters,before,after);
            else if constexpr(std::is_same_v<S,MicSettings>)return patch_fields(base,S{},mic_parameters,before,after);
            else if constexpr(std::is_same_v<S,VocoderSettings>)return patch_fields(base,S{},vocoder_parameters,before,after);
            else if constexpr(std::is_same_v<S,ConvolutionGraphSettings>)return patch_fields(base,S{},convolution_parameters,before,after);
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
            else if constexpr(std::is_same_v<S,RetroSpaceSettings>)return patch_fields(base,S{},retro_space_parameters,before,after);
#endif
            else if constexpr(std::is_same_v<S,TimeSettings>){
                S defaults{};const auto mode=int(base.mode);
                if(mode>=3&&mode<=5)defaults.delay_ms=short_delay_default(mode);
                if(mode>=3&&mode<=5){
                    auto center=after.find("delay_ms");
                    if(center!=after.end()&&(center->second<.1||center->second>short_delay_max(mode)))return false;
                }
                return patch_fields(base,defaults,time_parameters,before,after);
            }
            else return false;
        },value);
    }

    static bool mode(std::string_view id,std::string_view prefix,int& value,int maximum=5){
        if(!id.starts_with(prefix))return false;
        id.remove_prefix(prefix.size());
        auto [end,ec]=std::from_chars(id.data(),id.data()+id.size(),value);
        return !id.empty()&&id.front()!='0'&&ec==std::errc{}&&end==id.data()+id.size()&&value>=1&&value<=maximum;
    }
public:
    using ControlValues=Values;
    // Initial snapshot is read only before publishing the prepared graph.
    ParameterSnapshot parameter_snapshot()const{
        ParameterSnapshot result;result.revision=parameter_revision_;
        for(unsigned i=0;i<nodes_.size();++i)result.nodes[i]=snapshot_entry(nodes_[i].parameters);
        return result;
    }
    static bool prepare_parameter_patch(const GraphSpec& before,const GraphSpec& after,
                                        const ParameterSnapshot& current,ParameterSnapshot& result,std::string& error,const PreparedGraph* prepared=nullptr){
        error.clear();
        if(before.nodes.size()>16||before.output!=after.output||before.nodes.size()!=after.nodes.size()||
           before.controls!=after.controls||before.routes!=after.routes||before.bypass_racks!=after.bypass_racks){
            error="Graph structure or control mapping changed";return false;
        }
        auto next=current;
        bool changed=false;
        for(unsigned i=0;i<before.nodes.size();++i){
            const auto& old=before.nodes[i];const auto& node=after.nodes[i];
            if(old.effect!=node.effect||old.inputs!=node.inputs||old.clap_state!=node.clap_state||old.lv2_state!=node.lv2_state||old.trusted!=node.trusted){
                error="Graph topology changed";return false;
            }
            if(old.params==node.params&&old.bypass==node.bypass)continue;
            ParameterEntry full=full_entry(next.nodes[i],ParameterEntry{});
            bool node_changed=false;
            if(old.bypass!=node.bypass){
                full.bypass=node.bypass;
                node_changed=true;
            }
            if(old.params!=node.params){
                bool valid=false;
                const size_t max_params=(node.effect.starts_with("ladspa:")||node.effect.starts_with("clap:")||node.effect.starts_with("lv2:"))?259:(node.effect.starts_with("faust:")||node.effect.starts_with("csound:"))?64:24;
                if(node.params.size()<=max_params){
                    if(auto* base=std::get_if<LadspaBase>(&full.base)){
                        if(prepared&&prepared->nodes_.size()==before.nodes.size()){
                            auto* e=std::get_if<std::unique_ptr<LadspaEngine>>(&prepared->nodes_[i].engine);
                            valid=e&&*e&&patch_ladspa(*base,**e,old.params,node.params);
                        }
                    }else if(auto* ext=std::get_if<ExternalBase>(&full.base)){
                        if(prepared&&prepared->nodes_.size()==before.nodes.size()){
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
                            if(auto* e=std::get_if<std::unique_ptr<ClapEngine>>(&prepared->nodes_[i].engine))
                                valid=*e&&patch_clap(*ext,**e,old.params,node.params);
#endif
#ifdef __linux__
                            if(!valid)if(auto* e=std::get_if<std::unique_ptr<Lv2Engine>>(&prepared->nodes_[i].engine))
                                valid=*e&&patch_lv2(*ext,**e,old.params,node.params);
#endif
#ifdef HYPERDSP_FAUST_GRAPH
                            if(!valid)if(auto* fn=std::get_if<FaustNode>(&prepared->nodes_[i].engine);fn&&fn->engine){
                                const auto& ctrls=fn->engine->controls();
                                auto next_ext=*ext;bool ok=true;
                                for(const auto& [k,v]:node.params){
                                    auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.label==k;});
                                    if(it==ctrls.end()||!std::isfinite(v)||v<it->min||v>it->max){ok=false;break;}
                                    next_ext.values[unsigned(it-ctrls.begin())]=float(v);
                                }
                                if(ok){
                                    for(const auto& [k,v]:old.params)if(!node.params.count(k)){
                                        auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.label==k;});
                                        if(it!=ctrls.end())next_ext.values[unsigned(it-ctrls.begin())]=it->initial;
                                    }
                                    *ext=next_ext;valid=true;
                                }
                            }
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
                            if(!valid)if(auto* cn=std::get_if<CsoundNode>(&prepared->nodes_[i].engine);cn&&cn->engine){
                                const auto& ctrls=cn->engine->controls();
                                auto next_ext=*ext;bool ok=true;
                                for(const auto& [k,v]:node.params){
                                    auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.name==k;});
                                    if(it==ctrls.end()||!std::isfinite(v)||v<it->min||v>it->max){ok=false;break;}
                                    next_ext.values[unsigned(it-ctrls.begin())]=float(v);
                                }
                                if(ok){
                                    for(const auto& [k,v]:old.params)if(!node.params.count(k)){
                                        auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.name==k;});
                                        if(it!=ctrls.end())next_ext.values[unsigned(it-ctrls.begin())]=it->initial;
                                    }
                                    *ext=next_ext;valid=true;
                                }
                            }
#endif
                        }
                    }else valid=patch_node(full.base,old.params,node.params);
                }
                if(!valid){error="Invalid or fixed parameter change on node "+std::to_string(i+1);return false;}
                node_changed=true;
            }
            if(node_changed){++full.version;next.nodes[i]=snapshot_entry(full);changed=true;}
        }
        if(changed)++next.revision;
        result=next;return true;
    }
    void apply_validated_parameters(const ParameterSnapshot& next){
        if(next.revision==parameter_revision_)return;
        for(unsigned i=0;i<nodes_.size();++i){
            auto& node=nodes_[i];
            if(node.parameters.version==next.nodes[i].version)continue;
            const bool bypass_changed=node.soft_bypass!=next.nodes[i].bypass;
            node.parameters=full_entry(next.nodes[i],node.parameters);
            if(bypass_changed){
                node.soft_bypass=node.parameters.bypass;
                node.bypass_wet.set(node.soft_bypass?0.f:1.f,node.bypass_ramp);
            }
            if(node.apply)node.apply(effective_);
        }
        parameter_revision_=next.revision;
    }

    // Only the audio owner applies a validated snapshot to mutable DSP.
    ControlValues control_snapshot()const{return values_;}
    void apply_validated_controls(const ControlValues& next,unsigned transition_samples=0){
        if(next==values_)return; // same packet never restarts a transition
        values_=next;
        if(!transition_samples){
            current_=values_;morph_total_=morph_elapsed_=morph_tick_=0;
            apply_effective();return;
        }
        // Retarget from the last applied control value, not the old endpoint.
        morph_start_=current_;morph_total_=transition_samples;
        morph_elapsed_=morph_tick_=0;
    }
    unsigned latency()const{return latency_;}
    bool latency_known()const{return !unknown_latency_;}
    // Only the immutable variant and the engine's atomic fault flag are read.
    const char* external_failure_format()const{
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
        for(auto& n:nodes_)if(auto* e=std::get_if<std::unique_ptr<ClapEngine>>(&n.engine);!n.bypassed&&e&&(*e)->failed())return "CLAP";
#endif
#ifdef __linux__
        for(auto& n:nodes_)if(auto* e=std::get_if<std::unique_ptr<Lv2Engine>>(&n.engine);!n.bypassed&&e&&(*e)->failed())return "LV2";
#endif
        return nullptr;
    }
    bool external_failed()const{return external_failure_format()!=nullptr;}
    // Non-fatal staleness: a CLAP restart request or an LV2 latency
    // report change. Audio continues at prepared alignment; a graph
    // rebuild restores exact latency. Distinct from external_failed.
    bool external_latency_degraded()const{
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
        for(auto& n:nodes_)if(auto* e=std::get_if<std::unique_ptr<ClapEngine>>(&n.engine);!n.bypassed&&e&&(*e)->restart_requested())return true;
#endif
#ifdef __linux__
        for(auto& n:nodes_)if(auto* e=std::get_if<std::unique_ptr<Lv2Engine>>(&n.engine);!n.bypassed&&e&&(*e)->latency_changed())return true;
#endif
        return false;
    }
    // Total graph latency and delay-line memory caps, enforced at
    // prepare with an honest error instead of unbounded allocation
    // (16 nodes x 16384-sample external latency plus parallel dry
    // edges could otherwise allocate hundreds of MB).
    static constexpr unsigned max_total_latency=131072;
    static constexpr size_t max_delay_bytes=64*1024*1024;
    static std::unique_ptr<PreparedGraph> prepare(const GraphSpec& s,unsigned rate,unsigned channels,std::string& error,const std::vector<std::string>& allowed={},const Parameters& overrides={}){
        error.clear();
        auto fail=[&](std::string why)->std::unique_ptr<PreparedGraph>{error=std::move(why);return nullptr;};
        if(rate<8000||rate>192000||channels<1||channels>8)return fail("Unsupported audio format");
        if(s.nodes.size()>16)return fail("At most 16 nodes");
        const int count=int(s.nodes.size());
        if(s.output<-1||s.output>=count||(count&&s.output<0))return fail("Invalid output");
        auto g=std::make_unique<PreparedGraph>();g->channels_=channels;g->output_=s.output;g->nodes_.resize(count);
        if(s.controls.size()>max_controls)return fail("At most 8 exposed controls");
        std::vector<std::vector<Mapping>> mappings(count);
        std::set<std::string> ids;
        std::set<std::pair<int,std::string>> targets;
        unsigned bindings=0;
        for(unsigned i=0;i<s.controls.size();++i){
            const auto& c=s.controls[i];
            if(!graph_control_id(c.id)||!ids.insert(c.id).second||c.name.empty()||c.name.size()>80||
               !std::isfinite(c.initial)||c.initial<0||c.initial>1||c.bindings.empty()||c.bindings.size()>16)
                return fail("Invalid exposed control");
            bindings+=c.bindings.size();if(bindings>32)return fail("At most 32 control bindings");
            g->values_[i]=c.initial;
            for(auto& b:c.bindings){
                if(b.node<0||b.node>=count||b.parameter.empty()||b.parameter.size()>64||
                   !std::isfinite(b.low)||!std::isfinite(b.high)||!targets.emplace(b.node,b.parameter).second)
                    return fail("Invalid or duplicate control binding");
                mappings[b.node].push_back({i,b.parameter,b.low,b.high});
            }
        }
        g->controls_=s.controls;
        if(!g->resolve_values(overrides,g->values_,error))return nullptr;
        g->current_=g->effective_=g->values_;
        if(s.routes.size()>modulation_slots)return fail("At most 4 graph modulation routes");
        auto in_range=[](double v,double lo,double hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
        for(unsigned i=0;i<s.routes.size();++i){
            const auto& route=s.routes[i];auto c=route.config;
            auto it=std::find_if(s.controls.begin(),s.controls.end(),[&](auto& control){return control.id==route.control;});
            if(it==s.controls.end()||c.source<1||c.source>music_source_last||c.shape<0||c.shape>formula_wave_shape||(c.source==1&&c.shape==formula_wave_shape&&!c.curve.valid)||
               !in_range(c.amount,-1,1)||!in_range(c.hz,.05,20)||!in_range(c.attack,1,200)||
               !in_range(c.release,10,2000)||!in_range(c.sensitivity,-24,24)||
               route.channel.size()>160||route.category.size()>256||
               (c.source>=6&&c.source<=11&&route.channel.empty())||(c.source==6&&route.category.empty()))
                return fail("Invalid graph modulation route");
            c.destination=int(it-s.controls.begin());
            g->modulation_.configure(i,rate,c,true);g->reactive_=true;
        }

        unsigned edges=0;
        for(int i=0;i<count;++i){
            auto& n=s.nodes[i];
            if(n.inputs.empty()||n.inputs.size()>8||n.params.size()>((n.effect.starts_with("ladspa:")||n.effect.starts_with("clap:")||n.effect.starts_with("lv2:"))?259:(n.effect.starts_with("faust:")||n.effect.starts_with("csound:"))?64:24))return fail("Invalid node input or parameter count");
            const bool external_script=n.effect.starts_with("faust:")||n.effect.starts_with("csound:");
            if((external_script&&!n.trusted)||(n.trusted&&!external_script))return fail(external_script?"Faust/Csound graph nodes require explicit trusted opt-in":"Invalid trusted script flag");
            if(n.clap_state&&(!n.effect.starts_with("clap:")||!n.params.empty()||n.clap_state->size()>graph_clap_state_limit))return fail("Invalid CLAP native state");
            if(n.lv2_state&&(!n.effect.starts_with("lv2:")||n.lv2_state->empty()||n.lv2_state->size()>graph_lv2_state_limit))return fail("Invalid LV2 native state");
            edges+=n.inputs.size();if(edges>32)return fail("At most 32 edges");
            for(auto& e:n.inputs)if(e.source<-1||e.source>=count||!std::isfinite(e.weight)||std::abs(e.weight)>4)return fail("Invalid edge");
        }
        std::vector<unsigned> marks(count);
        std::function<bool(int)> visit=[&](int i){
            if(i<0)return true;
            if(marks[i]==1)return false;
            if(marks[i]==2)return true;
            marks[i]=1;
            for(auto& e:s.nodes[i].inputs)if(!visit(e.source))return false;
            marks[i]=2;g->order_.push_back(i);return true;
        };
        if(!visit(s.output))return fail("Graph contains a cycle");
        if(g->order_.size()!=s.nodes.size())return fail("Every node must contribute to output");
        std::vector<RackBypassPlan> bypass;
        if(!resolve_rack_bypass(s,bypass,error))return nullptr;
        size_t delay_bytes=0;
        for(auto i:g->order_){
            auto& n=g->nodes_[i];auto& spec=s.nodes[i];
            unsigned input_latency=0,own_latency=0;
            for(auto& e:spec.inputs)if(e.source>=0)input_latency=std::max(input_latency,g->nodes_[e.source].latency);
            int m=0;
            if(spec.effect=="gain"){
                float db=0;
                for(auto& [k,v]:spec.params){if(k!=gain_key||!std::isfinite(v)||v<gain_min||v>gain_max)return fail("Invalid gain parameter");db=float(v);}
                n.parameters.base=db;
                n.apply=[&n](const Values&){std::get<GainNode>(n.engine).set(std::get<float>(n.parameters.base));};
                if(!mappings[i].empty()){
                    auto b=mappings[i][0];
                    if(mappings[i].size()!=1||b.key!=gain_key||std::min(b.lo,b.hi)<gain_min||std::max(b.lo,b.hi)>gain_max)return fail("Invalid gain binding");
                    db=float(b.value(g->values_));
                    n.mapped=true;
                    n.apply=[&n,b](const Values& v){std::get<GainNode>(n.engine).set(float(b.value(v)));};
                }
                auto& gain=std::get<GainNode>(n.engine);
                gain.ramp=std::max(1u,rate/100);gain.gain.reset(std::pow(10.f,db/20));
            }else if(mode(spec.effect,"native:hyperdsp_neural_filter:",m,3)){
                if(rate!=48000)return fail("Neural effects require 48 kHz");
                NeuralSettings settings;settings.mode=m;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,neural_parameters,k,v))return fail("Invalid neural parameter: "+k);
                auto engine=std::make_unique<Neural>();
                if(!bind_native(n,engine.get(),settings,neural_parameters,mappings[i],g->values_))return fail("Invalid neural binding");
                engine->reset(rate,channels,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_amp_filter:",m,13)){
                AmpSettings settings;settings.mode=m;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,amp_parameters,k,v))return fail("Invalid amplifier parameter: "+k);
                auto engine=std::make_unique<Amp>();
                if(!bind_native(n,engine.get(),settings,amp_parameters,mappings[i],g->values_))return fail("Invalid amplifier binding");
                engine->reset(rate,channels,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_pedal_filter:",m,8)){
                PedalSettings settings;settings.mode=m;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,pedal_parameters,k,v))return fail("Invalid pedal parameter: "+k);
                auto engine=std::make_unique<Pedal>();
                if(!bind_native(n,engine.get(),settings,pedal_parameters,mappings[i],g->values_))return fail("Invalid pedal binding");
                engine->reset(rate,channels,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_color_filter:",m,6)){
                ColorSettings settings;settings.mode=ColorMode(m);
                for(auto& [k,v]:spec.params){
                    if(k=="oversample"){
                        if(!valid_oversampling(v))return fail("Invalid oversampling factor");
                        settings.oversample=unsigned(v);
                    }else if(!assign_parameter(settings,color_parameters,k,v))return fail("Invalid Color parameter: "+k);
                }
                auto engine=std::make_unique<Color>();
                if(!bind_native(n,engine.get(),settings,color_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,settings);own_latency=engine->latency_samples();n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_spectral_filter:",m)){
                SpectralSettings settings;settings.mode=SpectralMode(m);
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,spectral_parameters,k,v))return fail("Invalid Spectral parameter: "+k);
                auto engine=std::make_unique<Spectral>();
                if(!bind_native(n,engine.get(),settings,spectral_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,channels,settings);own_latency=engine->latency_samples();n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:mic_modeler_filter:",m,6)){
                MicSettings settings;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,mic_parameters,k,v))return fail("Invalid Microphone parameter: "+k);
                auto engine=std::make_unique<MicNode>();
                if(!bind_native(n,engine.get(),settings,mic_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,channels,m,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_native_filter:",m,9)){
                FilterSettings settings;settings.mode=FilterMode(m);
                for(auto& [k,v]:spec.params){
                    if(k=="stages"){if(!valid_choice(v,filter_stages))return fail("Invalid filter stages");settings.stages=unsigned(v);}
                    else if(k=="alignment"){if(!valid_choice(v,alignment_choices))return fail("Invalid filter alignment");settings.alignment=FilterAlignment(int(v));}
                    else if(!assign_parameter(settings,native_parameters,k,v))return fail("Invalid Filter parameter: "+k);
                }
                auto engine=std::make_unique<NativeFilter>();
                if(!bind_native(n,engine.get(),settings,native_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_dynamics_filter:",m,4)){
                DynamicsSettings settings;settings.mode=DynamicsMode(m);
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,dynamics_parameters,k,v))return fail("Invalid Dynamics parameter: "+k);
                auto engine=std::make_unique<Dynamics>();
                if(!bind_native(n,engine.get(),settings,dynamics_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_dynamic_eq_filter:",m,1)){
                DynamicEqSettings settings;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,dynamic_eq_parameters,k,v))return fail("Invalid Dynamic EQ parameter: "+k);
                auto engine=std::make_unique<DynamicEq>();
                if(!bind_native(n,engine.get(),settings,dynamic_eq_parameters,mappings[i],g->values_))return fail("Invalid Dynamic EQ binding");
                engine->reset(rate,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_transient_filter:",m,2)){
                if(m==1){
                    TransientSettings settings;
                    for(auto& [k,v]:spec.params)if(!assign_parameter(settings,transient_parameters,k,v))return fail("Invalid Transient parameter: "+k);
                    auto engine=std::make_unique<Transient>();
                    if(!bind_native(n,engine.get(),settings,transient_parameters,mappings[i],g->values_))return fail("Invalid Transient binding");
                    engine->reset(rate,settings);n.engine=std::move(engine);
                }else{
                    BandTransientSettings settings;
                    for(auto& [k,v]:spec.params)if(!assign_parameter(settings,band_transient_parameters,k,v)&&!assign_parameter(settings,band_transient_crossovers,k,v))return fail("Invalid multiband Transient parameter: "+k);
                    auto engine=std::make_unique<BandTransient>();
                    if(!bind_native(n,engine.get(),settings,band_transient_parameters,mappings[i],g->values_))return fail("Invalid multiband Transient binding (crossovers are fixed per graph)");
                    engine->reset(rate,settings);n.engine=std::move(engine);
                }
            }else if(mode(spec.effect,"native:hyperdsp_stereo_filter:",m,1)){
                if(channels!=2)return fail("Stereo imaging requires exactly two channels");
                StereoSettings settings;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,stereo_parameters,k,v))return fail("Invalid Stereo parameter: "+k);
                auto engine=std::make_unique<Stereo>();
                if(!bind_native(n,engine.get(),settings,stereo_parameters,mappings[i],g->values_))return fail("Invalid Stereo binding");
                engine->reset(rate,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_multiband_filter:",m,1)){
                MultibandSettings settings;
                for(auto& [k,v]:spec.params)if(!assign_parameter(settings,multiband_parameters,k,v)&&!assign_parameter(settings,multiband_crossovers,k,v))return fail("Invalid Multiband parameter: "+k);
                auto engine=std::make_unique<Multiband>();
                if(!bind_native(n,engine.get(),settings,multiband_parameters,mappings[i],g->values_))return fail("Invalid Multiband binding (crossovers are fixed per graph): "+spec.effect);
                engine->reset(rate,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_time_filter:",m,7)){
                TimeSettings settings;settings.mode=TimeMode(m);
                if(m>=3&&m<=5)settings.delay_ms=short_delay_default(m);
                for(auto& [k,v]:spec.params){
                    if(k=="retime_mode"){
                        if(m>2||!std::isfinite(v)||v<0||v>=std::size(time_retime_labels)||std::floor(v)!=v)return fail("Invalid Time retime mode");
                        settings.retime_mode=unsigned(v);continue;
                    }
                    if(k=="tempo_division"){
                        if((m>2&&m!=7)||!std::isfinite(v)||v<0||v>=std::size(time_tempo_labels)||std::floor(v)!=v)return fail("Invalid Time tempo division");
                        settings.tempo_division=unsigned(v);continue;
                    }
                    if(k=="delay_ms"&&m>=3&&m<=5&&(v<.1||v>short_delay_max(m)))return fail("Invalid short-delay center");
                    if(!assign_parameter(settings,time_parameters,k,v))return fail("Invalid Time parameter: "+k);
                }
                auto engine=std::make_unique<TimeEffect>();
                if(!bind_native(n,engine.get(),settings,time_parameters,mappings[i],g->values_,m))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,channels,settings);
                if(settings.tempo_division)g->tempo_nodes_.push_back(engine.get());
                n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_space_filter:",m,2)){
                SpaceSettings settings;settings.mode=SpaceMode(m);
                for(auto& [k,v]:spec.params){
                    if(k=="stages"){if(!valid_choice(v,space_stages))return fail("Invalid phaser stages");settings.stages=unsigned(v);}
                    else if(!assign_parameter(settings,space_parameters,k,v))return fail("Invalid Space parameter: "+k);
                }
                auto engine=std::make_unique<Space>();
                if(!bind_native(n,engine.get(),settings,space_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,channels,settings);n.engine=std::move(engine);
            }else if(mode(spec.effect,"native:hyperdsp_formant_filter:",m,2)){
                FormantSettings settings;settings.mode=FormantMode(m);
                for(auto& [k,v]:spec.params){
                    if(k=="from"||k=="to"){if(!valid_choice(v,vowel_choices))return fail("Invalid vowel");(k=="from"?settings.from:settings.to)=unsigned(v);}
                    else if(!assign_parameter(settings,formant_parameters,k,v))return fail("Invalid Formant parameter: "+k);
                }
                auto engine=std::make_unique<Formant>();
                if(!bind_native(n,engine.get(),settings,formant_parameters,mappings[i],g->values_))return fail("Invalid continuous parameter binding: "+spec.effect);
                engine->reset(rate,settings);n.engine=std::move(engine);
            }else if(spec.effect=="native:hyperdsp_vocoder_filter:1"){
                VocoderSettings settings;
                for(auto& [k,v]:spec.params){
                    if(k=="bands"){if(!std::isfinite(v)||v<4||v>32||std::floor(v)!=v)return fail("Invalid Vocoder bands");settings.bands=unsigned(v);}
                    else if(k=="carrier"){if(!std::isfinite(v)||v<0||v>3||std::floor(v)!=v)return fail("Invalid Vocoder carrier");settings.carrier=unsigned(v);}
                    else if(k=="pitch_mode"){if(!std::isfinite(v)||v<0||v>2||std::floor(v)!=v)return fail("Invalid Vocoder pitch_mode");settings.pitch_mode=unsigned(v);}
                    else if(!assign_parameter(settings,vocoder_parameters,k,v))return fail("Invalid Vocoder parameter: "+k);
                }
                VocoderNode vnode;vnode.reset(rate,settings);
                auto* vraw=vnode.engine.get();
                for(auto& m:mappings[i]){
                    auto temp=settings;
                    if(!assign_parameter(temp,vocoder_parameters,m.key,m.lo)||!assign_parameter(temp,vocoder_parameters,m.key,m.hi))
                        return fail("Invalid Vocoder binding");
                }
                n.parameters.base=settings;
                n.mapped=!mappings[i].empty();
                auto resolve=[&n,mappings_i=mappings[i]](const Values& v){
                    auto out=std::get<VocoderSettings>(n.parameters.base);
                    for(auto& m:mappings_i)assign_parameter(out,vocoder_parameters,m.key,m.value(v));
                    return out;
                };
                settings=resolve(g->values_);
                n.apply=[vraw,rate,resolve](const Values& v){
                    vraw->apply(VocoderConfig::prepare(rate,resolve(v)));
                };
                vraw->apply(VocoderConfig::prepare(rate,settings));
                n.engine=std::move(vnode);
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
            }else if(spec.effect=="native:hyperdsp_retro_space_filter:1"){
                if(channels<1||channels>2)return fail("Retro Space supports mono/stereo only");
                RetroSpaceSettings settings;
                auto clamp_u=[](double v,unsigned hi,unsigned& out){
                    if(!std::isfinite(v)||v<0||v>hi||std::floor(v)!=v)return false;
                    out=unsigned(v);return true;
                };
                for(auto& [k,v]:spec.params){
                    if(k=="character"){if(!clamp_u(v,7,settings.character))return fail("Invalid Retro Space character");}
                    else if(k=="reverb_time"){if(!clamp_u(v,127,settings.reverb_time))return fail("Invalid Retro Space reverb_time");}
                    else if(k=="reverb_feedback"){if(!clamp_u(v,127,settings.reverb_feedback))return fail("Invalid Retro Space reverb_feedback");}
                    else if(k=="reverb_level"){if(!clamp_u(v,127,settings.reverb_level))return fail("Invalid Retro Space reverb_level");}
                    else if(k=="reverb_lpf"){if(!clamp_u(v,4,settings.reverb_lpf))return fail("Invalid Retro Space reverb_lpf");}
                    else if(k=="chorus_rate"){if(!clamp_u(v,127,settings.chorus_rate))return fail("Invalid Retro Space chorus_rate");}
                    else if(k=="chorus_depth"){if(!clamp_u(v,127,settings.chorus_depth))return fail("Invalid Retro Space chorus_depth");}
                    else if(k=="chorus_delay"){if(!clamp_u(v,127,settings.chorus_delay))return fail("Invalid Retro Space chorus_delay");}
                    else if(k=="chorus_feedback"){if(!clamp_u(v,127,settings.chorus_feedback))return fail("Invalid Retro Space chorus_feedback");}
                    else if(k=="chorus_level"){if(!clamp_u(v,127,settings.chorus_level))return fail("Invalid Retro Space chorus_level");}
                    else if(k=="chorus_lpf"){if(!clamp_u(v,4,settings.chorus_lpf))return fail("Invalid Retro Space chorus_lpf");}
                    else if(k=="chorus_to_reverb"){if(!clamp_u(v,127,settings.chorus_to_reverb))return fail("Invalid Retro Space chorus_to_reverb");}
                    else if(!assign_parameter(settings,retro_space_parameters,k,v))return fail("Invalid Retro Space parameter: "+k);
                }
                auto engine=std::make_unique<RetroSpace>();
                if(!bind_native(n,engine.get(),settings,retro_space_parameters,mappings[i],g->values_))return fail("Invalid Retro Space binding");
                engine->reset(rate,channels,settings);
                own_latency=engine->latency();
                n.engine=std::move(engine);
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
            }else if(spec.effect=="native:hyperdsp_convolution_filter:1"){
                ConvolutionGraphSettings settings;
                double decay_ms=250.0,predelay_ms=0.0,damping=0.5;
                for(auto& [k,v]:spec.params){
                    if(k=="decay_ms"){if(!std::isfinite(v)||v<20||v>3000)return fail("Invalid Convolution decay_ms");decay_ms=v;}
                    else if(k=="predelay_ms"){if(!std::isfinite(v)||v<0||v>200)return fail("Invalid Convolution predelay_ms");predelay_ms=v;}
                    else if(k=="damping"){if(!std::isfinite(v)||v<0||v>1)return fail("Invalid Convolution damping");damping=v;}
                    else if(!assign_parameter(settings,convolution_parameters,k,v))return fail("Invalid Convolution parameter: "+k);
                }
                const unsigned len=std::clamp<unsigned>(unsigned(rate*decay_ms/1000.0),64u,rate*Convolution::max_seconds);
                std::vector<std::vector<float>> ir(channels,std::vector<float>(len,0.f));
                uint32_t rng=0x9e3779b9u;
                const float lp_a=float(0.08+0.82*(1.0-damping));
                for(unsigned ch=0;ch<channels;++ch){
                    rng^=(ch+1u)*0x85ebca6bu;
                    float lp=0.f;
                    ir[ch][0]=0.5f;
                    for(unsigned j=1;j<len;++j){
                        rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
                        const float noise=float(rng>>8)*(2.f/16777216.f)-1.f;
                        lp+=lp_a*(noise-lp);
                        const float env=std::exp(-6.9f*float(j)/float(len));
                        ir[ch][j]=lp*env*0.25f;
                    }
                }
                ConvolutionNode cnode;
                try{cnode.engine->prepare(rate,channels,ir,false,unsigned(predelay_ms));}
                catch(const std::exception& e){return fail(std::string("Convolution prepare failed: ")+e.what());}
                cnode.mix=settings.mix;cnode.gain=settings.gain;
                for(auto& m:mappings[i]){
                    auto temp=settings;
                    if(!assign_parameter(temp,convolution_parameters,m.key,m.lo)||!assign_parameter(temp,convolution_parameters,m.key,m.hi))
                        return fail("Invalid Convolution binding");
                }
                n.parameters.base=settings;n.mapped=!mappings[i].empty();
                n.engine=std::move(cnode);
                auto* cn=std::get_if<ConvolutionNode>(&n.engine);
                n.apply=[cn,mappings_i=mappings[i],&n](const Values& v){
                    auto out=std::get<ConvolutionGraphSettings>(n.parameters.base);
                    for(auto& m:mappings_i)assign_parameter(out,convolution_parameters,m.key,m.value(v));
                    cn->set(out);
                };
                if(n.mapped)n.apply(g->values_);
#endif
#ifdef HYPERDSP_FAUST_GRAPH
            }else if(spec.effect.starts_with("faust:")){
                const std::string path=spec.effect.substr(6);
                std::string source,inc;
                try{
                    auto script=read_external_script(path,".dsp");
                    source=std::move(script.source);
                    inc=platform::utf8_path(script.path.parent_path());
                }catch(const std::exception& e){return fail(std::string("Faust file rejected: ")+e.what());}
                FaustNode fnode;
                try{fnode.engine=FaustEffect::compile(source,inc,rate,channels);}
                catch(const std::exception& e){return fail(std::string("Faust compile failed: ")+e.what());}
                const auto& ctrls=fnode.engine->controls();
                ExternalBase base{};base.count=unsigned(ctrls.size());
                for(unsigned j=0;j<base.count;++j){base.values[j]=ctrls[j].initial;fnode.values[j]=ctrls[j].initial;}
                for(auto& [k,v]:spec.params){
                    auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.label==k;});
                    if(it==ctrls.end()||!std::isfinite(v)||v<it->min||v>it->max)return fail("Invalid Faust parameter: "+k);
                    const unsigned idx=unsigned(it-ctrls.begin());
                    base.values[idx]=float(v);fnode.values[idx]=float(v);
                }
                std::vector<std::pair<unsigned,Mapping>> bindings;
                for(auto& m:mappings[i]){
                    auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.label==m.key;});
                    if(it==ctrls.end()||!std::isfinite(m.lo)||!std::isfinite(m.hi)||m.lo<it->min||m.hi>it->max||m.lo>it->max||m.hi<it->min)
                        return fail("Invalid Faust binding: "+m.key);
                    bindings.emplace_back(unsigned(it-ctrls.begin()),m);
                }
                n.parameters.base=base;n.mapped=!bindings.empty();
                n.engine=std::move(fnode);
                // Faust programs may contain arbitrary delays and the
                // interpreter exposes no latency contract, so the
                // assumed zero own_latency is unknown, like LADSPA.
                g->unknown_latency_=true;
                auto* fn=std::get_if<FaustNode>(&n.engine);
                n.apply=[fn,bindings,&n](const Values& v){
                    const auto& cur=std::get<ExternalBase>(n.parameters.base);
                    for(unsigned j=0;j<cur.count;++j)fn->values[j]=cur.values[j];
                    for(const auto& [idx,b]:bindings)fn->values[idx]=float(b.value(v));
                };
                if(n.mapped)n.apply(g->values_);
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
            }else if(spec.effect.starts_with("csound:")){
                const std::string path=spec.effect.substr(7);
                std::string source;
                try{source=read_external_script(path,".csd").source;}catch(const std::exception& e){return fail(std::string("Csound file rejected: ")+e.what());}
                CsoundNode cnode;
                try{cnode.engine=CsoundEffect::compile(std::move(source),rate,channels);}
                catch(const std::exception& e){return fail(std::string("Csound compile failed: ")+e.what());}
                own_latency=cnode.engine->latency();
                const auto& ctrls=cnode.engine->controls();
                ExternalBase base{};base.count=unsigned(ctrls.size());
                for(unsigned j=0;j<base.count;++j){base.values[j]=ctrls[j].initial;cnode.values[j]=ctrls[j].initial;}
                for(auto& [k,v]:spec.params){
                    auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.name==k;});
                    if(it==ctrls.end()||!std::isfinite(v)||v<it->min||v>it->max)return fail("Invalid Csound parameter: "+k);
                    const unsigned idx=unsigned(it-ctrls.begin());
                    base.values[idx]=float(v);cnode.values[idx]=float(v);
                }
                std::vector<std::pair<unsigned,Mapping>> bindings;
                for(auto& m:mappings[i]){
                    auto it=std::find_if(ctrls.begin(),ctrls.end(),[&](const auto& c){return c.name==m.key;});
                    if(it==ctrls.end()||!std::isfinite(m.lo)||!std::isfinite(m.hi)||m.lo<it->min||m.hi>it->max||m.lo>it->max||m.hi<it->min)
                        return fail("Invalid Csound binding: "+m.key);
                    bindings.emplace_back(unsigned(it-ctrls.begin()),m);
                }
                n.parameters.base=base;n.mapped=!bindings.empty();
                n.engine=std::move(cnode);
                auto* cn=std::get_if<CsoundNode>(&n.engine);
                n.apply=[cn,bindings,&n](const Values& v){
                    const auto& cur=std::get<ExternalBase>(n.parameters.base);
                    for(unsigned j=0;j<cur.count;++j)cn->values[j]=cur.values[j];
                    for(const auto& [idx,b]:bindings)cn->values[idx]=float(b.value(v));
                };
                if(n.mapped)n.apply(g->values_);
#endif
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
            }else if(spec.effect.starts_with("clap:")){
                if(std::find(allowed.begin(),allowed.end(),spec.effect)==allowed.end())return fail("CLAP effect not in the local scanned catalog");
                auto id=spec.effect.substr(5);auto sep=id.find('\t');
                if(sep==std::string::npos||id.find('\t',sep+1)!=std::string::npos)return fail("Invalid CLAP identity");
                auto engine=std::make_unique<ClapEngine>();
                if(!engine->open(id.substr(0,sep),id.substr(sep+1),rate,channels,false,spec.clap_state))return fail("Cannot prepare compatible CLAP effect");
                ExternalBase base{};
                const bool patchable=engine->parameters.size()<=max_ports;
                if(patchable){
                    base.count=unsigned(engine->parameters.size());
                    for(unsigned j=0;j<base.count;++j)base.values[j]=float(engine->parameters[j].initial);
                }
                for(auto& [key,value]:spec.params){
                    int index=engine->find(key);
                    if(index<0||!engine->valid(unsigned(index),value))return fail("Invalid CLAP parameter: "+key);
                    engine->set(unsigned(index),value);
                    if(patchable)base.values[unsigned(index)]=float(value);
                }
                std::vector<std::pair<unsigned,Mapping>> bindings;
                for(auto& b:mappings[i]){
                    int index=engine->find(b.key);
                    if(index<0||!engine->valid(unsigned(index),b.lo,true)||!engine->valid(unsigned(index),b.hi,true))return fail("Invalid CLAP macro: "+b.key);
                    bindings.emplace_back(unsigned(index),b);
                }
                if(patchable){
                    n.parameters.base=base;
                    std::vector<float> last(base.values.begin(),base.values.begin()+base.count);
                    if(spec.clap_state)for(const auto& [idx,b]:bindings)if(idx<last.size())last[idx]=std::numeric_limits<float>::quiet_NaN();
                    n.apply=[e=engine.get(),bindings,&n,last=std::move(last)](const Values& v)mutable{
                        const auto& cur=std::get<ExternalBase>(n.parameters.base);
                        for(unsigned j=0;j<cur.count;++j){
                            float target=cur.values[j];
                            for(const auto& [idx,b]:bindings)if(idx==j){target=float(b.value(v));break;}
                            if(target!=last[j]){e->set(j,target);last[j]=target;}
                        }
                    };
                    if(!bindings.empty()){n.apply(g->values_);n.mapped=true;}
                }else if(!bindings.empty()){
                    auto apply=[e=engine.get(),bindings](const Values& v){for(auto& [index,b]:bindings)e->set(index,b.value(v));};
                    apply(g->values_);n.mapped=true;n.apply=std::move(apply);
                }
                own_latency=engine->latency();
                if(!engine->latency_known())g->unknown_latency_=true;
                n.engine=std::move(engine);
#endif
#ifdef __linux__
            }else if(spec.effect.starts_with("lv2:")){
                if(std::find(allowed.begin(),allowed.end(),spec.effect)==allowed.end())return fail("LV2 effect not in the local qualified catalog");
                auto id=spec.effect.substr(4);auto sep=id.find('\t');
                if(sep==std::string::npos||id.find('\t',sep+1)!=std::string::npos)return fail("Invalid LV2 identity");
                auto engine=std::make_unique<Lv2Engine>();
                std::string reason;
                if(!engine->open(id.substr(0,sep),id.substr(sep+1),rate,channels,reason))return fail("Cannot prepare LV2 effect: "+reason);
                if(spec.lv2_state&&!engine->restore_state(*spec.lv2_state,reason))return fail("Cannot restore LV2 state: "+reason);
                ExternalBase base{};
                const bool patchable=engine->controls().size()<=max_ports;
                if(patchable){
                    base.count=unsigned(engine->controls().size());
                    for(unsigned j=0;j<base.count;++j)base.values[j]=engine->controls()[j].initial;
                }
                for(auto& [key,value]:spec.params){
                    int index=engine->find(key);
                    if(index<0||!engine->valid(unsigned(index),value))return fail("Invalid LV2 parameter: "+key);
                    engine->set(unsigned(index),value);
                    if(patchable)base.values[unsigned(index)]=float(value);
                }
                std::vector<std::pair<unsigned,Mapping>> bindings;
                for(auto& b:mappings[i]){
                    int index=engine->find(b.key);
                    if(index<0||!engine->valid(unsigned(index),b.lo,true)||!engine->valid(unsigned(index),b.hi,true))return fail("Invalid LV2 macro: "+b.key);
                    bindings.emplace_back(unsigned(index),b);
                }
                if(patchable){
                    n.parameters.base=base;
                    std::vector<float> last(base.values.begin(),base.values.begin()+base.count);
                    if(spec.lv2_state)for(const auto& [idx,b]:bindings)if(idx<last.size())last[idx]=std::numeric_limits<float>::quiet_NaN();
                    n.apply=[e=engine.get(),bindings,&n,last=std::move(last)](const Values& v)mutable{
                        const auto& cur=std::get<ExternalBase>(n.parameters.base);
                        for(unsigned j=0;j<cur.count;++j){
                            float target=cur.values[j];
                            for(const auto& [idx,b]:bindings)if(idx==j){target=float(b.value(v));break;}
                            if(target!=last[j]){e->set(j,target);last[j]=target;}
                        }
                    };
                    if(!bindings.empty()){n.apply(g->values_);n.mapped=true;}
                }else if(!bindings.empty()){
                    auto apply=[e=engine.get(),bindings](const Values& v){for(auto& [index,b]:bindings)e->set(index,b.value(v));};
                    apply(g->values_);n.mapped=true;n.apply=std::move(apply);
                }
                if(!engine->prepare_latency(reason))return fail("Cannot prepare LV2 latency: "+reason);
                own_latency=engine->latency();
                if(!engine->latency_known())g->unknown_latency_=true;
                n.engine=std::move(engine);
#endif
            }else if(spec.effect.starts_with("ladspa:")){
                if(std::find(allowed.begin(),allowed.end(),spec.effect)==allowed.end())
                    return fail("LADSPA effect not in the local scanned catalog");
                auto id=spec.effect.substr(7);auto sep=id.find('\t');
                if(sep==std::string::npos||id.find('\t',sep+1)!=std::string::npos)return fail("Invalid LADSPA identity");
                auto engine=std::make_unique<LadspaEngine>();
                std::string parameter_error;
                if(!engine->open(id.substr(0,sep),id.substr(sep+1),rate,channels,[&](auto& e){
                    LadspaBase base;
                    for(auto& c:e.controls)base.ports[c.port]=c.integer||c.toggle?std::clamp(std::round(c.initial),c.min,c.max):c.initial;
                    for(auto& [k,v]:spec.params){
                        if(k=="mix"||k=="input_db"||k=="output_db"){
                            double lo=k=="mix"?0:-24,hi=k=="mix"?1:24;
                            if(!std::isfinite(v)||v<lo||v>hi){parameter_error=k;return false;}
                            (k=="mix"?base.wet:k=="input_db"?base.input:base.output)=float(v);
                        }else{
                            auto c=std::find_if(e.controls.begin(),e.controls.end(),[&](auto& c){return key(c.port)==k;});
                            if(c==e.controls.end()||!std::isfinite(v)||v<c->min||v>c->max||
                               ((c->integer||c->toggle)&&std::round(v)!=v)){parameter_error=k;return false;}
                            base.ports[c->port]=float(v);
                        }
                    }
                    n.parameters.base=base;
                    struct PortBinding {Mapping map;const Control* port;};
                    std::vector<PortBinding> ports;
                    for(auto& b:mappings[i]){
                        if(b.key=="mix"||b.key=="input_db"||b.key=="output_db"){
                            double lo=b.key=="mix"?0:-24,hi=b.key=="mix"?1:24;
                            if(std::min(b.lo,b.hi)<lo||std::max(b.lo,b.hi)>hi){parameter_error=b.key;return false;}
                            ports.push_back({b,nullptr});
                        }else{
                            auto c=std::find_if(e.controls.begin(),e.controls.end(),[&](auto& c){return key(c.port)==b.key;});
                            if(c==e.controls.end()||c->integer||c->toggle||std::min(b.lo,b.hi)<c->min||std::max(b.lo,b.hi)>c->max){parameter_error=b.key;return false;}
                            ports.push_back({b,&*c});
                        }
                    }
                    auto apply=[engine=&e,ports,&n](const Values& v){
                        auto out=std::get<LadspaBase>(n.parameters.base);
                        for(auto& b:ports){
                            float value=float(b.map.value(v));
                            if(b.port)out.ports[b.port->port]=value;
                            else (b.map.key=="mix"?out.wet:b.map.key=="input_db"?out.input:out.output)=value;
                        }
                        for(const auto& c:engine->controls)engine->set_control(c,out.ports[c.port]);
                        return MixSettings::from(out.wet,out.input,out.output);
                    };
                    e.modulation.reset(rate,apply(g->values_));
                    n.mapped=!ports.empty();
                    n.apply=[engine=&e,apply](const Values& v){engine->modulation.set(apply(v),{});};
                    return true;
                }))return fail(parameter_error.empty()?"Cannot instantiate compatible LADSPA effect":"Invalid LADSPA parameter: "+parameter_error);
                n.engine=std::move(engine);
                g->unknown_latency_=true;
                // LADSPA has no universal latency contract. Do not invent latency.
            }else return fail("Unsupported graph effect: "+spec.effect);
            if(uint64_t(input_latency)+own_latency>max_total_latency)
                return fail("Graph latency "+std::to_string(uint64_t(input_latency)+own_latency)+
                            " samples exceeds the "+std::to_string(max_total_latency)+"-sample total cap");
            {
                size_t node_delay=own_latency;
                for(auto& e:spec.inputs)
                    node_delay+=input_latency-(e.source<0?0:g->nodes_[e.source].latency);
                delay_bytes+=node_delay*channels*sizeof(float);
                if(delay_bytes>max_delay_bytes)
                    return fail("Graph delay-line memory exceeds the 64 MiB cap");
            }
            n.latency=input_latency+own_latency;
            n.own_latency=own_latency;
            n.bypass_ramp=std::max(1u,rate/100);
            n.soft_bypass=spec.bypass;
            n.parameters.bypass=spec.bypass;
            n.bypass_wet.reset(spec.bypass?0.f:1.f);
            n.audio.resize(size_t(channels)*chunk);
            n.dry.resize(size_t(channels)*chunk);
            if(own_latency)n.dry_history.assign(size_t(own_latency)*channels,0.f);
            for(auto& e:spec.inputs){
                unsigned delay=input_latency-(e.source<0?0:g->nodes_[e.source].latency);
                Edge edge{e.source,float(e.weight),delay,{}};
                if(delay)edge.history.assign(size_t(delay)*channels,0.f);
                n.inputs.push_back(std::move(edge));
            }
        }
        // Original prepared latencies define all downstream alignment.
        // Replace only the selected boundary with a delayed dry edge;
        // internal engines remain validated but are never processed.
        std::array<bool,16> skipped{};
        for(const auto& rack:bypass){
            auto& out=g->nodes_[rack.output];
            unsigned upstream=rack.input<0?0:g->nodes_[rack.input].latency;
            if(out.latency<upstream)return fail("Invalid bypass latency");
            unsigned delay=out.latency-upstream;
            if(size_t(delay)*channels*sizeof(float)>max_delay_bytes)
                return fail("Graph delay-line memory exceeds the 64 MiB cap");
            Edge edge{rack.input,float(rack.weight),delay,{}};
            if(delay)edge.history.assign(size_t(delay)*channels,0.f);
            out.inputs.clear();out.inputs.push_back(std::move(edge));
            for(int i:rack.members){g->nodes_[i].bypassed=true;if(i!=rack.output)skipped[i]=true;}
        }
        std::erase_if(g->order_,[&](unsigned i){return skipped[i];});
        if(s.output>=0)g->latency_=g->nodes_[s.output].latency;
        return g;
    }
    bool resolve_values(const Parameters& updates,Values& target,std::string& error)const{
        for(auto& [id,value]:updates){
            auto it=std::find_if(controls_.begin(),controls_.end(),[&](auto& c){return c.id==id;});
            if(it==controls_.end()||!std::isfinite(value)||value<0||value>1){error="Invalid exposed control value: "+id;return false;}
            target[it-controls_.begin()]=value;
        }
        return true;
    }
    unsigned telemetry(NodeTelemetryArray& result)const{
        result={};
        for(unsigned i=0;i<nodes_.size();++i){
            auto& n=result[i];
            if(nodes_[i].bypassed)continue;
            std::visit([&](const auto& engine){
                using T=std::decay_t<decltype(engine)>;
                if constexpr(std::is_same_v<T,std::unique_ptr<Dynamics>>){
                    n=dynamics_telemetry(*engine);
                }else if constexpr(std::is_same_v<T,std::unique_ptr<DynamicEq>>){
                    n=dynamic_eq_telemetry(*engine);
                }else if constexpr(std::is_same_v<T,std::unique_ptr<Multiband>>){
                    n=multiband_telemetry(*engine);
                }else if constexpr(std::is_same_v<T,std::unique_ptr<Transient>>){
                    n=transient_telemetry(*engine);
                }else if constexpr(std::is_same_v<T,std::unique_ptr<BandTransient>>){
                    n=band_transient_telemetry(*engine);
                }
            },nodes_[i].engine);
            if(profile_&&i<node_ns_.size())n.process_us=float(node_ns_[i])/1000.f;
        }
        return unsigned(nodes_.size());
    }
    void set_profiling(bool enabled)noexcept{
        if(profile_&&!enabled)node_ns_.fill(0);
        profile_=enabled;
    }
    bool profiling()const noexcept{return profile_;}
    const std::vector<GraphControl>& controls()const{return controls_;}
    double base_value(unsigned i)const{return i<controls_.size()?values_[i]:0;}
    double effective_value(unsigned i)const{return i<controls_.size()?effective_[i]:0;}
    Parameters base_values()const{
        Parameters result;
        for(unsigned i=0;i<controls_.size();++i)result.emplace(controls_[i].id,values_[i]);
        return result;
    }
    bool set_controls(const Parameters& updates,std::string& error){
        error.clear();auto next=values_;
        if(!resolve_values(updates,next,error))return false;
        apply_validated_controls(next);
        return true;
    }
    bool uses_timeline_tempo()const noexcept{return !tempo_nodes_.empty();}
    void set_transport_bpm(float bpm){for(auto* node:tempo_nodes_)node->set_transport_bpm(bpm);}
    void external_values(const std::array<float,modulation_slots>& values){modulation_.external_values(values);}
    void process(float*const* p,unsigned channels,unsigned frames){
        if(!p||channels!=channels_||output_<0)return;
        if(profile_)node_ns_.fill(0);
        for(unsigned offset=0;offset<frames;){
            unsigned size=std::min(chunk,frames-offset);
            if(reactive_)size=std::min(size,control_quantum-quantum_position_);
            if(morph_total_)size=std::min({size,control_quantum-morph_tick_,morph_total_-morph_elapsed_});
            if(reactive_){
                for(unsigned j=0;j<size;++j){
                    std::array<float,8> samples{};
                    for(unsigned c=0;c<channels;++c)if(p[c]&&std::isfinite(p[c][offset+j]))samples[c]=p[c][offset+j];
                    auto frame=modulation_.next(samples.data(),channels);
                    for(auto& e:frame.entries)if(e.destination>=0)sums_[e.destination]+=e.value;
                }
            }

            for(auto index:order_){
                auto& node=nodes_[index];
                const bool unity=node.inputs.size()==1&&!node.inputs[0].delay&&node.inputs[0].weight==1.f;
                if(unity){
                    const auto& edge=node.inputs[0];
                    for(unsigned c=0;c<channels;++c){
                        auto* dst=node.audio.data()+c*chunk;
                        if(edge.source>=0)std::copy_n(nodes_[edge.source].audio.data()+c*chunk,size,dst);
                        else if(p[c])std::transform(p[c]+offset,p[c]+offset+size,dst,
                            [](float x){return std::isfinite(x)?x:0.f;});
                        else std::fill_n(dst,size,0.f);
                    }
                }else{
                    for(unsigned c=0;c<channels;++c)std::fill_n(node.audio.data()+c*chunk,size,0.f);
                    for(auto& edge:node.inputs){
                        for(unsigned c=0;c<channels;++c){
                            auto* dst=node.audio.data()+c*chunk;
                            const float* src=edge.source<0?(p[c]?p[c]+offset:nullptr):nodes_[edge.source].audio.data()+c*chunk;
                            if(edge.delay){
                                auto* history=edge.history.data()+size_t(c)*edge.delay;
                                unsigned pos=edge.position;
                                for(unsigned j=0;j<size;++j){
                                    const float x=src?src[j]:0.f;
                                    const float delayed=history[pos];
                                    history[pos]=std::isfinite(x)?x:0.f;
                                    if(++pos==edge.delay)pos=0;
                                    dst[j]+=edge.weight*delayed;
                                }
                            }else if(src){
                                for(unsigned j=0;j<size;++j){
                                    const float x=src[j];
                                    dst[j]+=edge.weight*(std::isfinite(x)?x:0.f);
                                }
                            }
                        }
                        if(edge.delay)edge.position=(edge.position+size)%edge.delay;
                    }
                }
                for(unsigned c=0;c<channels;++c)for(unsigned j=0;j<size;++j)
                    if(!std::isfinite(node.audio[c*chunk+j]))node.audio[c*chunk+j]=0;
                std::array<float*,8> ptr{};
                for(unsigned c=0;c<channels;++c)ptr[c]=node.audio.data()+c*chunk;
                const bool settled_bypass=node.soft_bypass&&node.bypass_wet.current()==0.f;
                const bool needs_fade=!settled_bypass&&(node.soft_bypass||node.bypass_wet.current()!=1.f);
                if(!node.bypassed&&node.own_latency){
                    for(unsigned c=0;c<channels;++c){
                        float* hist=node.dry_history.data()+c*node.own_latency;
                        for(unsigned j=0;j<size;++j){
                            const unsigned idx=(node.dry_pos+j)%node.own_latency;
                            const float x=node.audio[c*chunk+j];
                            node.dry[c*chunk+j]=hist[idx];
                            hist[idx]=x;
                        }
                    }
                    node.dry_pos=(node.dry_pos+size)%node.own_latency;
                }
                // Soft-bypass policy: the engine keeps processing (muted)
                // while settled-bypassed, so delay/reverb tails decay and
                // detectors track the live input instead of freezing and
                // replaying stale state on unbypass. This trades the CPU
                // a bypass might have saved for state continuity; rack
                // bypass (node.bypassed) remains a structural skip.
                if(!node.bypassed){
                    if((needs_fade||settled_bypass)&&!node.own_latency)for(unsigned c=0;c<channels;++c)
                        std::copy_n(node.audio.data()+c*chunk,size,node.dry.data()+c*chunk);
                    if(profile_){
                        const auto t0=std::chrono::steady_clock::now();
                        std::visit([&](auto& engine){
                            using T=std::decay_t<decltype(engine)>;
                            if constexpr(std::is_same_v<T,GainNode>||std::is_same_v<T,VocoderNode>
#ifdef HYPERDSP_CONVOLUTION_GRAPH
                                ||std::is_same_v<T,ConvolutionNode>
#endif
#ifdef HYPERDSP_FAUST_GRAPH
                                ||std::is_same_v<T,FaustNode>
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
                                ||std::is_same_v<T,CsoundNode>
#endif
                            )engine.process(ptr.data(),channels,size);
                            else engine->process(ptr.data(),channels,size);
                        },node.engine);
                        const auto t1=std::chrono::steady_clock::now();
                        if(index<node_ns_.size())
                            node_ns_[index]+=uint64_t(std::max<int64_t>(0,std::chrono::duration_cast<std::chrono::nanoseconds>(t1-t0).count()));
                    }else std::visit([&](auto& engine){
                        using T=std::decay_t<decltype(engine)>;
                        if constexpr(std::is_same_v<T,GainNode>||std::is_same_v<T,VocoderNode>
#ifdef HYPERDSP_CONVOLUTION_GRAPH
                            ||std::is_same_v<T,ConvolutionNode>
#endif
#ifdef HYPERDSP_FAUST_GRAPH
                            ||std::is_same_v<T,FaustNode>
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
                            ||std::is_same_v<T,CsoundNode>
#endif
                        )engine.process(ptr.data(),channels,size);
                        else engine->process(ptr.data(),channels,size);
                    },node.engine);
                    if(settled_bypass){
                        for(unsigned c=0;c<channels;++c)
                            std::copy_n(node.dry.data()+c*chunk,size,node.audio.data()+c*chunk);
                    }else if(needs_fade){
                        for(unsigned j=0;j<size;++j){
                            const float w=node.bypass_wet.next();
                            const float d=1.f-w;
                            for(unsigned c=0;c<channels;++c)
                                ptr[c][j]=d*node.dry[c*chunk+j]+w*ptr[c][j];
                        }
                    }
                }
                for(unsigned c=0;c<channels;++c)for(unsigned j=0;j<size;++j)
                    if(!std::isfinite(ptr[c][j]))ptr[c][j]=0;
            }
            for(unsigned c=0;c<channels;++c)if(p[c])
                std::copy_n(nodes_[output_].audio.data()+c*chunk,size,p[c]+offset);
            offset+=size;
            bool changed=false;
            if(reactive_){
                quantum_position_+=size;
                if(quantum_position_==control_quantum){
                    for(unsigned i=0;i<controls_.size();++i)offsets_[i]=sums_[i]/control_quantum;
                    sums_={};quantum_position_=0;changed=true;
                }
            }
            if(morph_total_){
                morph_elapsed_+=size;morph_tick_+=size;
                if(morph_tick_==control_quantum||morph_elapsed_==morph_total_){
                    const double t=double(morph_elapsed_)/morph_total_;
                    for(unsigned i=0;i<controls_.size();++i)current_[i]=std::lerp(morph_start_[i],values_[i],t);
                    morph_tick_=0;changed=true;
                    if(morph_elapsed_==morph_total_){
                        current_=values_;morph_total_=morph_elapsed_=0;
                    }
                }
            }
            if(changed)apply_effective();
        }
    }
};
class GraphRuntime {
    std::unique_ptr<PreparedGraph> active_;
public:
    bool replace(const GraphSpec& s,unsigned rate,unsigned channels,std::string& error,const std::vector<std::string>& allowed={}){
        auto next=PreparedGraph::prepare(s,rate,channels,error,allowed);
        if(!next)return false;
        active_=std::move(next);return true;
    }
    unsigned latency()const{return active_?active_->latency():0;}
    void process(float*const* p,unsigned channels,unsigned frames){if(active_)active_->process(p,channels,frames);}
};
}
