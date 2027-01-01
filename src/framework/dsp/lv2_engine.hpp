#pragma once
#include "lv2_state.hpp"
#include "port_ramp.hpp"
#ifdef __linux__
#include "../../platform/runtime_library.hpp"
#include <lilv/lilv.h>
#include <lv2/urid/urid.h>
#include <lv2/options/options.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/atom/atom.h>
#include <lv2/state/state.h>
#include <lv2/parameters/parameters.h>
#include <cstring>
#include <string_view>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

namespace hyperdsp {
namespace lv2_live {
// LV2 discovery functions may share process-global plugin resources.
// Serialize discovery, instantiation and disposal, never audio processing.
inline std::mutex discovery;
inline constexpr int32_t max_block=256;
inline constexpr std::array supported_features{
    std::string_view(LV2_URID__map),std::string_view(LV2_URID__unmap),
    std::string_view(LV2_OPTIONS__options),std::string_view(LV2_BUF_SIZE__boundedBlockLength),std::string_view(LV2_CORE__inPlaceBroken)};
inline constexpr std::array supported_options{
    std::string_view(LV2_BUF_SIZE__minBlockLength),std::string_view(LV2_BUF_SIZE__maxBlockLength),
    std::string_view(LV2_BUF_SIZE__nominalBlockLength),std::string_view(LV2_PARAMETERS__sampleRate)};
// Per-instance stable storage. Readers only inspect fully published slots.
// A new mapping takes a non-waiting writer claim; no heap work in run().
class FeatureContext {
    static constexpr unsigned capacity=512,uri_bytes=1024;
    std::array<std::array<char,uri_bytes>,capacity> uris_{};
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::atomic<unsigned> count_{0};
    std::atomic_flag writing_=ATOMIC_FLAG_INIT;
    int32_t minimum_=1,maximum_=max_block,nominal_=max_block;
    float rate_;
    LV2_URID_Map map_{this,map_uri};
    LV2_URID_Unmap unmap_{this,unmap_uri};
    std::array<LV2_Options_Option,5> options_{};
    std::array<LV2_Feature,5> features_{{
        {LV2_URID__map,&map_},{LV2_URID__unmap,&unmap_},
        {LV2_OPTIONS__options,options_.data()},{LV2_BUF_SIZE__boundedBlockLength,nullptr},{LV2_CORE__inPlaceBroken,nullptr}}};
    std::array<const LV2_Feature*,6> pointers_{};
    LV2_URID lookup(const char* uri,unsigned n)const noexcept{
        for(unsigned i=0;i<n;++i)if(!std::strcmp(uris_[i].data(),uri))return i+1;
        return 0;
    }
    static LV2_URID map_uri(LV2_URID_Map_Handle h,const char* uri) noexcept{
        auto& self=*static_cast<FeatureContext*>(h);
        if(!uri||!*uri)return 0;
        size_t len=0;while(len<uri_bytes&&uri[len])++len;
        if(len==uri_bytes)return 0;
        auto n=self.count_.load(std::memory_order_acquire);
        if(auto id=self.lookup(uri,n))return id;
        if(self.writing_.test_and_set(std::memory_order_acquire))return 0;
        n=self.count_.load(std::memory_order_acquire);
        auto id=self.lookup(uri,n);
        if(!id&&n<capacity){
            std::memcpy(self.uris_[n].data(),uri,len+1);
            id=n+1;self.count_.store(id,std::memory_order_release);
        }
        self.writing_.clear(std::memory_order_release);
        return id;
    }
    static const char* unmap_uri(LV2_URID_Unmap_Handle h,LV2_URID id) noexcept{
        auto& self=*static_cast<FeatureContext*>(h);
        return id&&id<=self.count_.load(std::memory_order_acquire)?self.uris_[id-1].data():nullptr;
    }
public:
    explicit FeatureContext(unsigned rate):rate_(float(rate)){
        const auto integer=map_uri(this,LV2_ATOM__Int),real=map_uri(this,LV2_ATOM__Float);
        options_[0]={LV2_OPTIONS_INSTANCE,0,map_uri(this,LV2_BUF_SIZE__minBlockLength),sizeof(minimum_),integer,&minimum_};
        options_[1]={LV2_OPTIONS_INSTANCE,0,map_uri(this,LV2_BUF_SIZE__maxBlockLength),sizeof(maximum_),integer,&maximum_};
        options_[2]={LV2_OPTIONS_INSTANCE,0,map_uri(this,LV2_BUF_SIZE__nominalBlockLength),sizeof(nominal_),integer,&nominal_};
        options_[3]={LV2_OPTIONS_INSTANCE,0,map_uri(this,LV2_PARAMETERS__sampleRate),sizeof(rate_),real,&rate_};
        for(unsigned i=0;i<features_.size();++i)pointers_[i]=&features_[i];
    }
    FeatureContext(const FeatureContext&)=delete;
    FeatureContext& operator=(const FeatureContext&)=delete;
    LV2_URID map(std::string_view uri){return map_uri(this,std::string(uri).c_str());}
    const char* unmap(LV2_URID id)const noexcept{return unmap_uri(const_cast<FeatureContext*>(this),id);}
    const LV2_Feature* const* data()const noexcept{return pointers_.data();}
};

struct Api {
    platform::RuntimeLibrary lib{"lilv",{"liblilv-0.so.0"}};
#define HDSP_LILV(name) decltype(&::lilv_##name) name=lib.required<decltype(&::lilv_##name)>("lilv_" #name)
    HDSP_LILV(world_new);HDSP_LILV(world_free);HDSP_LILV(world_load_bundle);
    HDSP_LILV(world_get_all_plugins);HDSP_LILV(plugins_get_by_uri);
    HDSP_LILV(plugins_begin);HDSP_LILV(plugins_next);HDSP_LILV(plugins_is_end);HDSP_LILV(plugins_get);
    HDSP_LILV(new_uri);HDSP_LILV(new_file_uri);HDSP_LILV(node_free);HDSP_LILV(node_as_string);
    HDSP_LILV(plugin_get_uri);HDSP_LILV(plugin_get_name);HDSP_LILV(plugin_get_bundle_uri);
    HDSP_LILV(plugin_get_required_features);HDSP_LILV(nodes_size);HDSP_LILV(nodes_free);HDSP_LILV(nodes_begin);HDSP_LILV(nodes_next);HDSP_LILV(nodes_get);HDSP_LILV(nodes_is_end);HDSP_LILV(node_is_uri);
    HDSP_LILV(plugin_has_extension_data);HDSP_LILV(plugin_has_feature);HDSP_LILV(plugin_get_value);HDSP_LILV(nodes_contains);HDSP_LILV(plugin_has_latency);HDSP_LILV(plugin_get_num_ports);
    HDSP_LILV(plugin_get_port_ranges_float);HDSP_LILV(plugin_get_port_by_index);
    HDSP_LILV(port_is_a);HDSP_LILV(port_has_property);HDSP_LILV(port_get_symbol);HDSP_LILV(port_get_name);HDSP_LILV(port_get_value);
    HDSP_LILV(port_get_scale_points);HDSP_LILV(scale_points_free);HDSP_LILV(scale_points_size);
    HDSP_LILV(scale_points_begin);HDSP_LILV(scale_points_next);HDSP_LILV(scale_points_get);HDSP_LILV(scale_points_is_end);
    HDSP_LILV(scale_point_get_value);HDSP_LILV(scale_point_get_label);
    HDSP_LILV(node_is_float);HDSP_LILV(node_is_int);HDSP_LILV(node_as_float);HDSP_LILV(node_is_string);
    HDSP_LILV(plugin_instantiate);HDSP_LILV(instance_free);
#undef HDSP_LILV
};
struct Bundle {
    Api api;
    LilvWorld* world=api.world_new();
    std::string uri;
    Bundle()=default;
    ~Bundle(){if(world)api.world_free(world);}
    Bundle(const Bundle&)=delete;
    bool load(const std::string& path){
        if(!world||!platform::absolute_library_path(path)||path.size()>4096)return false;
        std::error_code ec;auto dir=std::filesystem::canonical(platform::native_path(path),ec);
        if(ec||!std::filesystem::is_directory(dir,ec)||ec||dir.extension()!=".lv2"||
            !std::filesystem::is_regular_file(dir/"manifest.ttl",ec)||ec)return false;
        auto directory=platform::utf8_path(dir)+"/";
        auto* node=api.new_file_uri(world,nullptr,directory.c_str());if(!node)return false;
        uri=api.node_as_string(node);api.world_load_bundle(world,node);api.node_free(node);return true;
    }
    bool owns(const LilvPlugin* p)const{
        auto* node=p?api.plugin_get_bundle_uri(p):nullptr;
        return node&&uri==api.node_as_string(node);
    }
    const LilvPlugin* get(const std::string& id){
        if(id.empty()||id.size()>4096||id.find_first_of("\t\r\n")!=id.npos||id.find('\0')!=id.npos)return nullptr;
        auto* node=api.new_uri(world,id.c_str());if(!node)return nullptr;
        auto* p=api.plugins_get_by_uri(api.world_get_all_plugins(world),node);api.node_free(node);
        return owns(p)?p:nullptr;
    }
};
struct Choice {float value;std::string label;};
struct Control {
    unsigned port;std::string key,name;float lo,hi,initial;bool stepped;
    bool sample_scaled=false;
    std::vector<Choice> choices;
    bool cv=false,immediate=false;
};
struct Layout {
    std::vector<unsigned> in,out,control_out,freewheel,cv_out,unconnected;
    std::vector<Control> controls;
    unsigned ports=0;
    int latency_port=-1;
    bool state=false;
};
inline bool inspect(Bundle& b,const LilvPlugin* plugin,Layout& out,std::string& error){
    auto fail=[&](const char* why){error=why;return false;};
    if(!plugin)return fail("LV2 URI not found in exact bundle");
    auto& a=b.api;
    auto node=[&](const char* uri){return std::unique_ptr<LilvNode,decltype(a.node_free)>(a.new_uri(b.world,uri),a.node_free);};
    auto unsupported=[&](LilvNodes* raw,const auto& allowed){
        auto nodes=std::unique_ptr<LilvNodes,decltype(a.nodes_free)>(raw,a.nodes_free);
        if(nodes)for(auto it=a.nodes_begin(nodes.get());!a.nodes_is_end(nodes.get(),it);it=a.nodes_next(nodes.get(),it)){
            auto* value=a.nodes_get(nodes.get(),it);
            if(!value||!a.node_is_uri(value))return std::string("invalid URI");
            std::string_view uri=a.node_as_string(value);
            if(std::find(allowed.begin(),allowed.end(),uri)==allowed.end())return std::string(uri);
        }
        return std::string{};
    };
    auto feature=unsupported(a.plugin_get_required_features(plugin),supported_features);
    if(!feature.empty()){error="Unsupported required LV2 feature: "+feature;return false;}
    auto option=node(LV2_OPTIONS__requiredOption);
    if(!option)return fail("LV2 metadata allocation failed");
    auto missing=unsupported(a.plugin_get_value(plugin,option.get()),supported_options);
    if(!missing.empty()){error="Unsupported required LV2 option: "+missing;return false;}
    auto hard=node(LV2_CORE__hardRTCapable);
    // Some older LV2 plugins (notably SWH) explicitly declare the legacy
    // pluginProperty/hardRtCapable spelling. Treat that as an admission
    // hint for qualification, not proof of real-time behavior.
    if(!hard||!a.plugin_has_feature(plugin,hard.get())){
        auto property=node(LV2_CORE_PREFIX "pluginProperty");
        auto oldHard=node(LV2_CORE_PREFIX "hardRtCapable");
        auto* values=property?a.plugin_get_value(plugin,property.get()):nullptr;
        bool legacy=values&&((hard&&a.nodes_contains(values,hard.get()))||(oldHard&&a.nodes_contains(values,oldHard.get())));
        if(values)a.nodes_free(values);
        if(!legacy)return fail("LV2 effect does not declare hardRTCapable feature");
    }

    auto input=node(LV2_CORE__InputPort),output=node(LV2_CORE__OutputPort);
    auto audio=node(LV2_CORE__AudioPort),control=node(LV2_CORE__ControlPort),cv=node(LV2_CORE__CVPort);
    auto sidechain=node(LV2_CORE_PREFIX "isSideChain"),optional=node(LV2_CORE__connectionOptional);
    auto latency=node(LV2_CORE__latency),reports=node(LV2_CORE__reportsLatency);
    auto integer=node(LV2_CORE__integer),toggle=node(LV2_CORE__toggled),rate=node(LV2_CORE__sampleRate);
    auto trigger=node("http://lv2plug.in/ns/ext/port-props#trigger");
    auto enumeration=node(LV2_CORE__enumeration),designation=node(LV2_CORE__designation),freewheel=node(LV2_CORE__freeWheeling);
    if(!input||!output||!audio||!control||!integer||!toggle||!rate||!enumeration||!designation||!freewheel||!cv||!sidechain||!optional||!latency||!reports)return fail("LV2 metadata allocation failed");
    Layout next;next.ports=a.plugin_get_num_ports(plugin);
    auto state=node(LV2_STATE__interface);next.state=state&&a.plugin_has_extension_data(plugin,state.get());
    if(!next.ports||next.ports>256)return fail("Unsupported LV2 port count");
    std::array<float,256> lo{},hi{},def{};
    a.plugin_get_port_ranges_float(plugin,lo.data(),hi.data(),def.data());
    std::set<std::string> symbols;
    for(unsigned i=0;i<next.ports;++i){
        auto* p=a.plugin_get_port_by_index(plugin,i);if(!p)return fail("Missing LV2 port");
        const bool in=a.port_is_a(plugin,p,input.get()),outp=a.port_is_a(plugin,p,output.get());
        const bool pcm=a.port_is_a(plugin,p,audio.get()),scalar=a.port_is_a(plugin,p,control.get());
        const bool voltage=a.port_is_a(plugin,p,cv.get());
        const bool isOptional=a.port_has_property(plugin,p,optional.get());
        auto designated=std::unique_ptr<LilvNodes,decltype(a.nodes_free)>(a.port_get_value(plugin,p,designation.get()),a.nodes_free);
        bool reports_latency=a.port_has_property(plugin,p,reports.get())||(designated&&a.nodes_contains(designated.get(),latency.get()));
        if(reports_latency){
            if(next.latency_port>=0||!outp||in||!scalar||pcm||voltage||a.port_has_property(plugin,p,sidechain.get()))
                return fail("Invalid or duplicate LV2 latency port");
            next.latency_port=int(i);
        }
        if(in==outp||unsigned(pcm)+unsigned(scalar)+unsigned(voltage)>1)return fail("Unsupported LV2 port type or direction");
        if(a.port_has_property(plugin,p,sidechain.get())){
            if(!isOptional)return fail("Required LV2 sidechain needs explicit routing");
            next.unconnected.push_back(i);continue;
        }
        if(!pcm&&!scalar&&!voltage){
            if(!isOptional)return fail("Unsupported LV2 port type or direction");
            next.unconnected.push_back(i);continue;
        }
        if(pcm){(in?next.in:next.out).push_back(i);continue;}
        if(outp){(voltage?next.cv_out:next.control_out).push_back(i);continue;}
        if(designated&&a.nodes_contains(designated.get(),freewheel.get())){
            if(voltage)return fail("Unsupported CV freewheel designation");
            next.freewheel.push_back(i);continue;
        }
        bool scaled=a.port_has_property(plugin,p,rate.get()),enumerated=a.port_has_property(plugin,p,enumeration.get());
        bool toggled=a.port_has_property(plugin,p,toggle.get());
        bool stepped=a.port_has_property(plugin,p,integer.get())||toggled;
        if(scaled&&(stepped||enumerated))return fail("Unsupported scaled discrete LV2 control");
        if(!std::isfinite(lo[i])||!std::isfinite(hi[i])||!std::isfinite(def[i])||lo[i]>hi[i]||
            def[i]<lo[i]||def[i]>hi[i]||(stepped&&std::round(def[i])!=def[i])||(toggled&&(lo[i]!=0||hi[i]!=1)))
            return fail("LV2 control missing valid bounds/default");
        auto* symbol=a.port_get_symbol(plugin,p);if(!symbol)return fail("LV2 control missing symbol");
        std::string key=a.node_as_string(symbol);
        if(key.empty()||key.size()>64||!symbols.insert(key).second)return fail("Invalid LV2 control symbol");
        auto name=std::unique_ptr<LilvNode,decltype(a.node_free)>(a.port_get_name(plugin,p),a.node_free);
        Control c{i,key,name?a.node_as_string(name.get()):key,lo[i],hi[i],def[i],stepped,scaled};
        c.cv=voltage;c.immediate=trigger&&a.port_has_property(plugin,p,trigger.get());
        if(scaled&&(!std::isfinite(lo[i]*192000.f)||!std::isfinite(hi[i]*192000.f)))
            return fail("Scaled LV2 control exceeds supported range");
        if(enumerated){
            auto points=std::unique_ptr<LilvScalePoints,decltype(a.scale_points_free)>(a.port_get_scale_points(plugin,p),a.scale_points_free);
            if(!points||!a.scale_points_size(points.get())||a.scale_points_size(points.get())>256)return fail("Invalid LV2 enumeration size");
            for(auto it=a.scale_points_begin(points.get());!a.scale_points_is_end(points.get(),it);it=a.scale_points_next(points.get(),it)){
                auto* point=a.scale_points_get(points.get(),it);
                auto* val=a.scale_point_get_value(point);auto* label=a.scale_point_get_label(point);
                if(!val||(!a.node_is_float(val)&&!a.node_is_int(val))||!label||!a.node_is_string(label))return fail("Invalid LV2 scale point");
                float v=a.node_as_float(val);std::string title=a.node_as_string(label);
                if(!std::isfinite(v)||v<c.lo||v>c.hi||(stepped&&std::round(v)!=v)||title.empty()||title.size()>256||
                   std::any_of(c.choices.begin(),c.choices.end(),[&](auto& x){return x.value==v;}))return fail("Invalid LV2 enumeration value");
                c.choices.push_back({v,std::move(title)});
            }
            if(std::none_of(c.choices.begin(),c.choices.end(),[&](auto& x){return x.value==c.initial;}))return fail("LV2 enumeration default is not a choice");
            std::sort(c.choices.begin(),c.choices.end(),[](auto& a,auto& b){return a.value<b.value;});
        }
        next.controls.push_back(std::move(c));
    }
    if(next.in.empty()||next.in.size()!=next.out.size()||next.in.size()>8)return fail("LV2 requires matching audio input/output channels");
    out=std::move(next);error.clear();return true;
}
}
class Lv2Engine {
    static constexpr unsigned block=lv2_live::max_block;
    struct Voice {
        explicit Voice(unsigned rate):features(rate){}
        lv2_live::FeatureContext features;
        LilvInstance* instance=nullptr;
        bool activated=false;
        std::array<float,256> values{};
        std::vector<std::array<float,block>> cv_buffers;
        std::vector<std::pair<unsigned,unsigned>> cv_inputs;
        std::array<std::array<float,block>,8> input{},output{};
    };
    std::unique_ptr<lv2_live::Bundle> bundle_;
    std::vector<std::unique_ptr<Voice>> voices_;
    lv2_live::Layout layout_;
    std::string plugin_uri_;
    unsigned channels_=0,rate_=0,latency_=0;
    bool latency_ready_=false;
    std::array<PortRamp,256> port_ramps_{};
    bool process_started_=false,scalar_ramping_=false;
    unsigned scalar_quantum_left_=0;
    void write_port(unsigned port,float value){for(auto& voice:voices_)voice->values[port]=value;}
    unsigned scalar_segment(unsigned n){
        if(!scalar_ramping_)return n;
        if(!scalar_quantum_left_){
            scalar_quantum_left_=port_control_quantum;
            for(const auto& c:layout_.controls)if(!c.cv)if(auto left=port_ramps_[c.port].remaining())
                scalar_quantum_left_=std::min(scalar_quantum_left_,left);
            // Hold the quantum midpoint, not its start (half-quantum lag).
            for(const auto& c:layout_.controls)if(!c.cv&&port_ramps_[c.port].remaining())
                write_port(c.port,port_ramps_[c.port].current_after(scalar_quantum_left_/2));
        }
        return std::min(n,scalar_quantum_left_);
    }
    void advance_scalar(unsigned n){
        if(!scalar_ramping_)return;
        scalar_quantum_left_-=n;bool pending=false;
        for(const auto& c:layout_.controls)if(!c.cv){
            auto& ramp=port_ramps_[c.port];
            if(!ramp.remaining())continue;
            ramp.advance(n);pending|=ramp.remaining()!=0;
            if(!ramp.remaining())write_port(c.port,ramp.current());
        }
        scalar_ramping_=pending;
    }
    void fill_cv(unsigned n){
        if(voices_.empty())return;
        // Generate one envelope for all mono instances, not one clock per voice.
        for(auto [port,buffer]:voices_.front()->cv_inputs){
            auto& ramp=port_ramps_[port];auto& values=voices_.front()->cv_buffers[buffer];
            if(ramp.remaining())for(unsigned j=0;j<n;++j)values[j]=ramp.next();
            else std::fill_n(values.data(),n,ramp.current());
            write_port(port,ramp.current());
            for(unsigned i=1;i<voices_.size();++i)std::copy_n(values.data(),n,voices_[i]->cv_buffers[buffer].data());
        }
    }
    static bool valid_latency(float x){return std::isfinite(x)&&x>=0&&x<=16384&&std::floor(x)==x;}
    std::atomic<bool> failed_{false};
    // Mid-stream latency change: audio keeps flowing at the prepared
    // alignment (stale by the reported delta) instead of silencing
    // the whole block and latching failure. Status can surface it;
    // a graph rebuild re-prepares exact alignment.
    std::atomic<bool> latency_changed_{false};
    std::atomic<unsigned> reported_latency_{0};
    std::atomic<uint64_t> sanitized_{0};
    void clear(){
        for(auto& v:voices_)if(v->instance){
            if(v->activated)lilv_instance_deactivate(v->instance);
            bundle_->api.instance_free(v->instance);
        }
        voices_.clear();bundle_.reset();layout_={};channels_=0;latency_=0;latency_ready_=false;process_started_=scalar_ramping_=false;scalar_quantum_left_=0;
    }
public:
    Lv2Engine()=default;
    ~Lv2Engine(){std::lock_guard lock(lv2_live::discovery);clear();}
    Lv2Engine(const Lv2Engine&)=delete;
    bool open(const std::string& path,const std::string& uri,unsigned rate,unsigned channels,std::string& error){
        std::lock_guard lock(lv2_live::discovery);
        if(bundle_||rate<8000||rate>192000||channels<1||channels>8){error="Invalid LV2 prepare request";return false;}
        auto fail=[&](std::string reason){error=std::move(reason);clear();return false;};
        try{
            bundle_=std::make_unique<lv2_live::Bundle>();
            if(!bundle_->load(path))return fail("Invalid LV2 bundle");
            auto* plugin=bundle_->get(uri);
            if(!lv2_live::inspect(*bundle_,plugin,layout_,error))return fail(error);
            unsigned width=unsigned(layout_.in.size());
            if(width!=1&&width!=channels)return fail("LV2 channel layout does not match graph");
            unsigned count=width==1?channels:1;voices_.reserve(count);
            for(unsigned i=0;i<count;++i){
                auto v=std::make_unique<Voice>(rate);
                v->instance=bundle_->api.plugin_instantiate(plugin,rate,v->features.data());
                if(!v->instance)return fail("LV2 instantiation failed");
                voices_.push_back(std::move(v));
                auto& voice=*voices_.back();
                auto* descriptor=lilv_instance_get_descriptor(voice.instance);
                if(!descriptor||!descriptor->connect_port||!descriptor->run)return fail("Invalid LV2 native descriptor");
                for(auto& c:layout_.controls)voice.values[c.port]=c.initial*(c.sample_scaled?rate:1u);
                unsigned cv_count=unsigned(layout_.cv_out.size());
                for(auto& c:layout_.controls)if(c.cv)++cv_count;
                voice.cv_buffers.resize(cv_count);
                voice.cv_inputs.reserve(cv_count);
                unsigned cv_index=0;
                for(auto& c:layout_.controls){
                    if(c.cv){
                        auto& buffer=voice.cv_buffers[cv_index];
                        buffer.fill(voice.values[c.port]);
                        lilv_instance_connect_port(voice.instance,c.port,buffer.data());
                        voice.cv_inputs.emplace_back(c.port,cv_index++);
                    }else lilv_instance_connect_port(voice.instance,c.port,&voice.values[c.port]);
                }
                for(auto p:layout_.cv_out)lilv_instance_connect_port(voice.instance,p,voice.cv_buffers[cv_index++].data());
                for(auto p:layout_.unconnected)lilv_instance_connect_port(voice.instance,p,nullptr);
                for(auto p:layout_.freewheel)lilv_instance_connect_port(voice.instance,p,&voice.values[p]);
                for(auto p:layout_.control_out)lilv_instance_connect_port(voice.instance,p,&voice.values[p]);
                for(unsigned j=0;j<width;++j){
                    lilv_instance_connect_port(voice.instance,layout_.in[j],voice.input[j].data());
                    lilv_instance_connect_port(voice.instance,layout_.out[j],voice.output[j].data());
                }
                lilv_instance_activate(voice.instance);voice.activated=true;
            }
            for(const auto& c:layout_.controls)port_ramps_[c.port].reset(c.initial*(c.sample_scaled?rate:1u));
            channels_=channels;rate_=rate;plugin_uri_=uri;failed_=false;error.clear();return true;
        }catch(const std::exception& e){return fail(e.what());}
    }
    const auto& controls()const{return layout_.controls;}
    unsigned width()const{return unsigned(layout_.in.size());}
    int find(std::string_view key)const{for(unsigned i=0;i<layout_.controls.size();++i)if(layout_.controls[i].key==key)return int(i);return -1;}
    bool valid(unsigned i,double v,bool continuous=false)const{
        if(i>=layout_.controls.size()||!std::isfinite(v))return false;
        auto& c=layout_.controls[i];
        float rounded=float(v);
        if(!std::isfinite(rounded)||rounded<c.lo||rounded>c.hi)return false;
        if(!c.choices.empty())return !continuous&&std::any_of(c.choices.begin(),c.choices.end(),[&](auto& choice){return choice.value==rounded;});
        return !c.stepped||(!continuous&&std::round(v)==v);
    }
    void set(unsigned i,double v){
        if(!valid(i,v))return;
        const auto& c=layout_.controls[i];const float value=float(v)*(c.sample_scaled?rate_:1u);
        auto& ramp=port_ramps_[c.port];
        // A reported latency may depend on any control, even an unmarked
        // continuous one. Preserve immediate updates and fault detection.
        if(!process_started_||c.stepped||!c.choices.empty()||c.immediate||layout_.latency_port>=0){
            ramp.reset(value);write_port(c.port,value);
        }else if(ramp.set(value,std::max(1u,rate_/100))&&!c.cv){
            scalar_ramping_=true;scalar_quantum_left_=0;
        }
    }
    // State callbacks are worker/preparation-only; never use on a published graph.
    Lv2State snapshot(std::string& error){
        error.clear();
        if(!layout_.state||failed()||voices_.empty()){error="LV2 state unavailable";return {};}
        struct Save {
            Voice* voice;
            std::vector<lv2_state::Property> properties;
            size_t bytes=0;bool bad=false;
            static LV2_State_Status store(LV2_State_Handle h,uint32_t key,const void* value,size_t size,uint32_t type,uint32_t flags) noexcept{
                auto& s=*static_cast<Save*>(h);
                try{
                    auto* k=s.voice->features.unmap(key);auto* t=s.voice->features.unmap(type);
                    constexpr uint32_t portable=LV2_STATE_IS_POD|LV2_STATE_IS_PORTABLE;
                    if(!k||!t||!value||!size||size>8||flags!=portable||s.properties.size()>=256){s.bad=true;return LV2_STATE_ERR_BAD_TYPE;}
                    lv2_state::Property p;p.key=k;p.type=t;p.size=unsigned(size);std::memcpy(p.bytes.data(),value,size);
                    if(!lv2_state::valid(p)||std::any_of(s.properties.begin(),s.properties.end(),[&](auto& x){return x.key==p.key;})){
                        s.bad=true;return LV2_STATE_ERR_BAD_TYPE;
                    }
                    s.bytes+=p.key.size()+p.type.size()+size+4;
                    if(s.bytes>graph_lv2_state_limit){s.bad=true;return LV2_STATE_ERR_NO_SPACE;}
                    s.properties.push_back(std::move(p));return LV2_STATE_SUCCESS;
                }catch(...){s.bad=true;return LV2_STATE_ERR_NO_SPACE;}
            }
        };
        Lv2State captured;
        for(auto& v:voices_){
            auto* iface=static_cast<const LV2_State_Interface*>(lilv_instance_get_extension_data(v->instance,LV2_STATE__interface));
            if(!iface||!iface->save||!iface->restore){error="LV2 state interface missing";return {};}
            Save save{v.get()};
            auto status=iface->save(lilv_instance_get_handle(v->instance),Save::store,&save,
                LV2_STATE_IS_POD|LV2_STATE_IS_PORTABLE,v->features.data());
            if(status!=LV2_STATE_SUCCESS||save.bad){error="LV2 state save failed or requires unsupported property types";return {};}
            auto raw=lv2_state::encode(plugin_uri_,std::move(save.properties));
            if(raw.empty()||(captured&&*captured!=raw)){error="LV2 state exceeds bounds or differs between mono voices";return {};}
            captured=std::move(raw);
        }
        return captured;
    }
    bool restore_state(std::string_view raw,std::string& error){
        error.clear();std::vector<lv2_state::Property> properties;
        if(!layout_.state||failed()||latency_ready_||voices_.empty()||!lv2_state::decode(raw,plugin_uri_,properties)){
            error="Invalid or unsupported LV2 state";return false;
        }
        struct Restore {
            struct Entry {uint32_t key,type;const lv2_state::Property* p;};
            std::vector<Entry> entries;
            static const void* retrieve(LV2_State_Handle h,uint32_t key,size_t* size,uint32_t* type,uint32_t* flags) noexcept{
                auto& r=*static_cast<Restore*>(h);
                for(auto& e:r.entries)if(e.key==key){
                    if(size)*size=e.p->size;if(type)*type=e.type;
                    if(flags)*flags=LV2_STATE_IS_POD|LV2_STATE_IS_PORTABLE;
                    return e.p->bytes.data();
                }
                return nullptr;
            }
        };
        for(auto& v:voices_){
            auto* iface=static_cast<const LV2_State_Interface*>(lilv_instance_get_extension_data(v->instance,LV2_STATE__interface));
            if(!iface||!iface->restore||!iface->save){failed_=true;error="LV2 state interface missing";return false;}
            Restore r;
            for(auto& p:properties){
                auto key=v->features.map(p.key),type=v->features.map(p.type);
                if(!key||!type){failed_=true;error="LV2 state URI table exhausted";return false;}
                r.entries.push_back({key,type,&p});
            }
            if(iface->restore(lilv_instance_get_handle(v->instance),Restore::retrieve,&r,0,v->features.data())!=LV2_STATE_SUCCESS){
                failed_=true;error="LV2 native state restore failed";return false;
            }
        }
        return true;
    }
    bool latency_known()const noexcept{return latency_ready_&&layout_.latency_port>=0;}
    unsigned latency()const noexcept{return latency_;}
    // Only call on an exclusively owned, unpublished prepared instance.
    // LV2 run(0) updates scalar output ports without consuming audio.
    bool prepare_latency(std::string& error){
        if(!bundle_||failed()||latency_ready_){error="Invalid LV2 latency preparation";return false;}
        if(layout_.latency_port<0){latency_ready_=true;return true;}
        bool first=true;
        for(auto& v:voices_){
            for(auto [port,buffer]:v->cv_inputs)v->cv_buffers[buffer].fill(v->values[port]);
            auto& value=v->values[unsigned(layout_.latency_port)];
            value=std::numeric_limits<float>::quiet_NaN();
            lilv_instance_run(v->instance,0);
            if(!valid_latency(value)||(!first&&unsigned(value)!=latency_)){
                error="Invalid, missing or mismatched LV2 latency report";return false;
            }
            latency_=unsigned(value);first=false;
        }
        latency_ready_=true;return true;
    }
    bool failed()const noexcept{return failed_.load(std::memory_order_relaxed);}
    bool latency_changed()const noexcept{return latency_changed_.load(std::memory_order_relaxed);}
    unsigned reported_latency()const noexcept{return reported_latency_.load(std::memory_order_relaxed);}
    uint64_t sanitized_samples()const noexcept{return sanitized_.load(std::memory_order_relaxed);}
    void process(float*const* p,unsigned channels,unsigned frames){
        if(!p||channels!=channels_||!channels)return;
        if(failed()||(layout_.latency_port>=0&&!latency_ready_)){for(unsigned c=0;c<channels;++c)std::fill_n(p[c],frames,0.f);return;}
        const unsigned w=width();if(frames)process_started_=true;
        for(unsigned at=0;at<frames;){
            unsigned n=scalar_segment(std::min(block,frames-at));
            fill_cv(n);
            for(unsigned i=0;i<voices_.size();++i){
                auto& v=*voices_[i];
                for(unsigned c=0;c<w;++c){
                    for(unsigned j=0;j<n;++j){float x=p[i*w+c][at+j];v.input[c][j]=std::isfinite(x)?x:0.f;}
                    std::fill_n(v.output[c].data(),n,0.f);
                }
                lilv_instance_run(v.instance,n);
                if(latency_known()){
                    const auto reported=v.values[unsigned(layout_.latency_port)];
                    if(!valid_latency(reported)||unsigned(reported)!=latency_){
                        latency_changed_=true;
                        if(valid_latency(reported))reported_latency_=unsigned(reported);
                    }
                }
                for(unsigned c=0;c<w;++c)for(unsigned j=0;j<n;++j){
                    float x=v.output[c][j];
                    if(!std::isfinite(x)){x=0;sanitized_.fetch_add(1,std::memory_order_relaxed);}
                    p[i*w+c][at+j]=x;
                }
            }
            advance_scalar(n);at+=n;
        }
    }
};
}
#endif
