#pragma once
#ifdef __linux__
#include "../../platform/runtime_library.hpp"
#include <lilv/lilv.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

namespace hyperdsp {
namespace lv2_live {
// LV2 discovery functions may share process-global plugin resources.
// Serialize discovery, instantiation and disposal, never audio processing.
inline std::mutex discovery;
struct Api {
    platform::RuntimeLibrary lib{"lilv",{"liblilv-0.so.0"}};
#define HDSP_LILV(name) decltype(&::lilv_##name) name=lib.required<decltype(&::lilv_##name)>("lilv_" #name)
    HDSP_LILV(world_new);HDSP_LILV(world_free);HDSP_LILV(world_load_bundle);
    HDSP_LILV(world_get_all_plugins);HDSP_LILV(plugins_get_by_uri);
    HDSP_LILV(plugins_begin);HDSP_LILV(plugins_next);HDSP_LILV(plugins_is_end);HDSP_LILV(plugins_get);
    HDSP_LILV(new_uri);HDSP_LILV(new_file_uri);HDSP_LILV(node_free);HDSP_LILV(node_as_string);
    HDSP_LILV(plugin_get_uri);HDSP_LILV(plugin_get_name);HDSP_LILV(plugin_get_bundle_uri);
    HDSP_LILV(plugin_get_required_features);HDSP_LILV(nodes_size);HDSP_LILV(nodes_free);
    HDSP_LILV(plugin_has_feature);HDSP_LILV(plugin_get_value);HDSP_LILV(nodes_contains);HDSP_LILV(plugin_has_latency);HDSP_LILV(plugin_get_num_ports);
    HDSP_LILV(plugin_get_port_ranges_float);HDSP_LILV(plugin_get_port_by_index);
    HDSP_LILV(port_is_a);HDSP_LILV(port_has_property);HDSP_LILV(port_get_symbol);HDSP_LILV(port_get_name);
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
struct Control {unsigned port;std::string key,name;float lo,hi,initial;bool stepped;};
struct Layout {
    std::vector<unsigned> in,out,control_out;
    std::vector<Control> controls;
    unsigned ports=0;
};
inline bool inspect(Bundle& b,const LilvPlugin* plugin,Layout& out,std::string& error){
    auto fail=[&](const char* why){error=why;return false;};
    if(!plugin)return fail("LV2 URI not found in exact bundle");
    auto& a=b.api;
    auto* required=a.plugin_get_required_features(plugin);
    bool unsupported=required&&a.nodes_size(required)>0;
    if(required)a.nodes_free(required);
    if(unsupported)return fail("Unsupported required LV2 feature");
    auto node=[&](const char* uri){return std::unique_ptr<LilvNode,decltype(a.node_free)>(a.new_uri(b.world,uri),a.node_free);};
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
    if(a.plugin_has_latency(plugin))return fail("LV2 latency-reporting ports not yet supported");
    auto input=node(LV2_CORE__InputPort),output=node(LV2_CORE__OutputPort);
    auto audio=node(LV2_CORE__AudioPort),control=node(LV2_CORE__ControlPort);
    auto integer=node(LV2_CORE__integer),toggle=node(LV2_CORE__toggled),rate=node(LV2_CORE__sampleRate);
    auto enumeration=node(LV2_CORE__enumeration);
    if(!input||!output||!audio||!control||!integer||!toggle||!rate||!enumeration)return fail("LV2 metadata allocation failed");
    Layout next;next.ports=a.plugin_get_num_ports(plugin);
    if(!next.ports||next.ports>256)return fail("Unsupported LV2 port count");
    std::array<float,256> lo{},hi{},def{};
    a.plugin_get_port_ranges_float(plugin,lo.data(),hi.data(),def.data());
    std::set<std::string> symbols;
    for(unsigned i=0;i<next.ports;++i){
        auto* p=a.plugin_get_port_by_index(plugin,i);if(!p)return fail("Missing LV2 port");
        const bool in=a.port_is_a(plugin,p,input.get()),outp=a.port_is_a(plugin,p,output.get());
        const bool pcm=a.port_is_a(plugin,p,audio.get()),scalar=a.port_is_a(plugin,p,control.get());
        if(in==outp||pcm==scalar)return fail("Unsupported LV2 port type or direction");
        if(pcm){(in?next.in:next.out).push_back(i);continue;}
        if(outp){next.control_out.push_back(i);continue;}
        if(a.port_has_property(plugin,p,rate.get())||a.port_has_property(plugin,p,enumeration.get()))return fail("Unsupported scaled or enumerated LV2 control");
        bool toggled=a.port_has_property(plugin,p,toggle.get());
        bool stepped=a.port_has_property(plugin,p,integer.get())||toggled;
        if(!std::isfinite(lo[i])||!std::isfinite(hi[i])||!std::isfinite(def[i])||lo[i]>hi[i]||
            def[i]<lo[i]||def[i]>hi[i]||(stepped&&std::round(def[i])!=def[i])||(toggled&&(lo[i]!=0||hi[i]!=1)))
            return fail("LV2 control missing valid bounds/default");
        auto* symbol=a.port_get_symbol(plugin,p);if(!symbol)return fail("LV2 control missing symbol");
        std::string key=a.node_as_string(symbol);
        if(key.empty()||key.size()>64||!symbols.insert(key).second)return fail("Invalid LV2 control symbol");
        auto name=std::unique_ptr<LilvNode,decltype(a.node_free)>(a.port_get_name(plugin,p),a.node_free);
        next.controls.push_back({i,key,name?a.node_as_string(name.get()):key,lo[i],hi[i],def[i],stepped});
    }
    if(next.in.empty()||next.in.size()!=next.out.size()||next.in.size()>8)return fail("LV2 requires matching audio input/output channels");
    out=std::move(next);error.clear();return true;
}
}
class Lv2Engine {
    static constexpr unsigned block=256;
    struct Voice {
        LilvInstance* instance=nullptr;
        bool activated=false;
        std::array<float,256> values{};
        std::array<std::array<float,block>,8> input{},output{};
    };
    std::unique_ptr<lv2_live::Bundle> bundle_;
    std::vector<std::unique_ptr<Voice>> voices_;
    lv2_live::Layout layout_;
    unsigned channels_=0;
    std::atomic<bool> failed_{false};
    void clear(){
        for(auto& v:voices_)if(v->instance){
            if(v->activated)lilv_instance_deactivate(v->instance);
            bundle_->api.instance_free(v->instance);
        }
        voices_.clear();bundle_.reset();layout_={};channels_=0;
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
                auto v=std::make_unique<Voice>();
                v->instance=bundle_->api.plugin_instantiate(plugin,rate,nullptr);
                if(!v->instance)return fail("LV2 instantiation failed");
                voices_.push_back(std::move(v));
                auto& voice=*voices_.back();
                auto* descriptor=lilv_instance_get_descriptor(voice.instance);
                if(!descriptor||!descriptor->connect_port||!descriptor->run)return fail("Invalid LV2 native descriptor");
                for(auto& c:layout_.controls)voice.values[c.port]=c.initial;
                for(auto& c:layout_.controls)lilv_instance_connect_port(voice.instance,c.port,&voice.values[c.port]);
                for(auto p:layout_.control_out)lilv_instance_connect_port(voice.instance,p,&voice.values[p]);
                for(unsigned j=0;j<width;++j){
                    lilv_instance_connect_port(voice.instance,layout_.in[j],voice.input[j].data());
                    lilv_instance_connect_port(voice.instance,layout_.out[j],voice.output[j].data());
                }
                lilv_instance_activate(voice.instance);voice.activated=true;
            }
            channels_=channels;failed_=false;error.clear();return true;
        }catch(const std::exception& e){return fail(e.what());}
    }
    const auto& controls()const{return layout_.controls;}
    unsigned width()const{return unsigned(layout_.in.size());}
    int find(std::string_view key)const{for(unsigned i=0;i<layout_.controls.size();++i)if(layout_.controls[i].key==key)return int(i);return -1;}
    bool valid(unsigned i,double v,bool continuous=false)const{
        if(i>=layout_.controls.size()||!std::isfinite(v))return false;
        auto& c=layout_.controls[i];
        return v>=c.lo&&v<=c.hi&&(!c.stepped||(!continuous&&std::round(v)==v));
    }
    void set(unsigned i,double v){if(valid(i,v))for(auto& voice:voices_)voice->values[layout_.controls[i].port]=float(v);}
    bool failed()const noexcept{return failed_.load(std::memory_order_relaxed);}
    void process(float*const* p,unsigned channels,unsigned frames){
        if(!p||channels!=channels_||!channels)return;
        if(failed()){for(unsigned c=0;c<channels;++c)std::fill_n(p[c],frames,0.f);return;}
        const unsigned w=width();
        for(unsigned at=0;at<frames;){
            unsigned n=std::min(block,frames-at);
            for(unsigned i=0;i<voices_.size();++i){
                auto& v=*voices_[i];
                for(unsigned c=0;c<w;++c){
                    for(unsigned j=0;j<n;++j){float x=p[i*w+c][at+j];v.input[c][j]=std::isfinite(x)?x:0.f;}
                    std::fill_n(v.output[c].data(),n,0.f);
                }
                lilv_instance_run(v.instance,n);
                for(unsigned c=0;c<w;++c)for(unsigned j=0;j<n;++j){
                    float x=v.output[c][j];if(!std::isfinite(x)){failed_=true;x=0;}
                    p[i*w+c][at+j]=x;
                }
            }
            if(failed()){for(unsigned c=0;c<channels;++c)std::fill_n(p[c],frames,0.f);return;}
            at+=n;
        }
    }
};
}
#endif
