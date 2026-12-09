// Native CLAP discovery and controlled audio qualification. Not an OBS host.
#include <clap/clap.h>
#include <jansson.h>
#include "../src/platform/native_library.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace hyperdsp::platform;
using Json=std::unique_ptr<json_t,decltype(&json_decref)>;
Json object(){return Json(json_object(),json_decref);}
void put(json_t* obj,const char* key,const char* value){json_object_set_new(obj,key,json_string(value?value:""));}
void put(json_t* obj,const char* key,double value){json_object_set_new(obj,key,json_real(value));}
void integer(json_t* obj,const char* key,uint32_t value){json_object_set_new(obj,key,json_integer(value));}
int fail(const char* msg){std::fprintf(stderr,"CLAP: %s\n",msg);return 1;}
int emit(const Json& root){if(json_dumpf(root.get(),stdout,JSON_COMPACT|JSON_ENSURE_ASCII))return fail("JSON serialization failed");std::puts("");return 0;}

struct Library {
    void* handle=nullptr;
    const clap_plugin_entry_t* entry=nullptr;
    const clap_plugin_factory_t* factory=nullptr;
    bool initialized=false;
    ~Library(){if(initialized)entry->deinit();close_library(handle);}
    bool open(const std::string& file){
        handle=open_library(file);
        entry=library_symbol<const clap_plugin_entry_t*>(handle,"clap_entry");
        if(!entry||!clap_version_is_compatible(entry->clap_version)||!entry->init||!entry->deinit||!entry->get_factory)return false;
        if(!entry->init(file.c_str()))return false;
        initialized=true;
        factory=static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
        return factory&&factory->get_plugin_count&&factory->get_plugin_descriptor&&factory->create_plugin;
    }
};
struct Host {
    std::thread::id owner=std::this_thread::get_id();
    bool audio=false;
    std::atomic<bool> callback{false},restart{false};
    static Host& get(const clap_host_t* h){return *static_cast<Host*>(h->host_data);}
    static const void* extension(const clap_host_t*,const char* id){
        static const clap_host_thread_check_t check{
            [](const clap_host_t* h){return std::this_thread::get_id()==get(h).owner;},
            [](const clap_host_t* h){auto& s=get(h);return std::this_thread::get_id()==s.owner&&s.audio;}
        };
        return id&&!std::strcmp(id,CLAP_EXT_THREAD_CHECK)?&check:nullptr;
    }
    clap_host_t host{CLAP_VERSION,this,"HyperDSP qualification","HyperDSP","https://github.com/myrqyry/hyperdsp","0.1",extension,
        [](const clap_host_t* h){get(h).restart.store(true);},
        [](const clap_host_t*){}, // continuous offline processing never sleeps
        [](const clap_host_t* h){get(h).callback.store(true);}};
    bool service(const clap_plugin_t* plugin){
        for(unsigned i=0;i<64;++i){
            if(!callback.exchange(false))return !restart.load();
            if(!plugin->on_main_thread)return false;
            plugin->on_main_thread(plugin);
        }
        return false;
    }
};
struct Instance {
    Host host;
    const clap_plugin_t* plugin=nullptr;
    bool active=false,processing=false;
    ~Instance(){
        if(!plugin)return;
        if(processing){host.audio=true;plugin->stop_processing(plugin);host.audio=false;}
        if(active)plugin->deactivate(plugin);
        plugin->destroy(plugin);
    }
    bool open(Library& lib,const char* id){
        plugin=lib.factory->create_plugin(lib.factory,&host.host,id);
        if(!plugin)return false;
        if(!plugin->destroy){plugin=nullptr;return false;}
        if(!plugin->init||!plugin->get_extension||!plugin->init(plugin))return false;
        return host.service(plugin);
    }
    bool activate(){
        if(!plugin->activate||!plugin->deactivate||!plugin->start_processing||!plugin->stop_processing||!plugin->process)return false;
        active=plugin->activate(plugin,48000,1,256);
        if(!active||!host.service(plugin))return false;
        host.audio=true;processing=plugin->start_processing(plugin);host.audio=false;
        return processing;
    }
};
struct Ports {
    std::vector<uint32_t> in,out;
    bool read(const clap_plugin_t* p){
        auto* ext=static_cast<const clap_plugin_audio_ports_t*>(p->get_extension(p,CLAP_EXT_AUDIO_PORTS));
        if(!ext)return true;
        if(!ext->count||!ext->get)return false;
        for(bool input:{true,false}){
            auto count=ext->count(p,input);if(count>128)return false;
            for(uint32_t i=0;i<count;++i){
                clap_audio_port_info_t info{};
                if(!ext->get(p,i,input,&info)||info.channel_count>256)return false;
                (input?in:out).push_back(info.channel_count);
            }
        }
        return true;
    }
    bool effect()const{return in.size()==1&&out.size()==1&&in[0]==out[0]&&in[0]>0&&in[0]<=8;}
};
bool read_params(const clap_plugin_t* p,std::vector<clap_param_info_t>& params){
    auto* ext=static_cast<const clap_plugin_params_t*>(p->get_extension(p,CLAP_EXT_PARAMS));
    if(!ext)return true;
    if(!ext->count||!ext->get_info)return false;
    const auto count=ext->count(p);if(count>4096)return false;
    for(uint32_t i=0;i<count;++i){
        clap_param_info_t info{};
        if(!ext->get_info(p,i,&info)||info.id==CLAP_INVALID_ID||!std::isfinite(info.min_value)||!std::isfinite(info.max_value)||
            !std::isfinite(info.default_value)||info.min_value>info.default_value||info.default_value>info.max_value||
            std::any_of(params.begin(),params.end(),[&](const auto& x){return x.id==info.id;}))return false;
        info.name[sizeof(info.name)-1]=0;info.module[sizeof(info.module)-1]=0;
        params.push_back(info);
    }
    return true;
}
json_t* port_json(const std::vector<uint32_t>& ports){auto* arr=json_array();for(auto n:ports)json_array_append_new(arr,json_integer(n));return arr;}
struct Events {
    clap_event_param_value_t value{};
    bool pending=false;
    clap_input_events_t in{this,
        [](const clap_input_events_t* e){return uint32_t(static_cast<Events*>(e->ctx)->pending);},
        [](const clap_input_events_t* e,uint32_t i)->const clap_event_header_t*{auto& s=*static_cast<Events*>(e->ctx);return i==0&&s.pending?&s.value.header:nullptr;}};
    clap_output_events_t out{nullptr,[](const clap_output_events_t*,const clap_event_header_t* e){return e&&e->size>=sizeof(clap_event_header_t);}};
};
int run(int argc,char** argv){
    if(argc<3)return fail("usage: hyperdsp-clap-probe list FILE | inspect FILE ID | check FILE ID [PARAM_ID VALUE]");
    const std::string mode=argv[1];
    if((mode=="list"&&argc!=3)||(mode=="inspect"&&argc!=4)||(mode=="check"&&argc!=4&&argc!=6)||(mode!="list"&&mode!="inspect"&&mode!="check"))return fail("invalid arguments");
    Library lib;
    std::error_code ec;
    const auto path=std::filesystem::absolute(native_path(argv[2]),ec);
    if(ec||!std::filesystem::is_regular_file(path,ec)||!lib.open(utf8_path(path)))return fail("cannot load CLAP library or factory");
    auto root=object();put(root.get(),"path",utf8_path(path).c_str());
    const uint32_t count=lib.factory->get_plugin_count(lib.factory);
    if(count>4096)return fail("descriptor count exceeds qualification limit");
    if(mode=="list"){
        auto* plugins=json_array();
        json_object_set_new(root.get(),"plugins",plugins);
        for(uint32_t i=0;i<count;++i){
            const auto* desc=lib.factory->get_plugin_descriptor(lib.factory,i);
            if(!desc||!clap_version_is_compatible(desc->clap_version)||!desc->id||!*desc->id||!desc->name||!*desc->name)return fail("invalid descriptor");
            auto* item=json_object();put(item,"id",desc->id);put(item,"name",desc->name);put(item,"vendor",desc->vendor);
            json_array_append_new(plugins,item);
        }
        return emit(root);
    }
    Instance inst;
    if(!inst.open(lib,argv[3]))return fail("plugin initialization failed or requested unsupported restart");
    auto* plugin=inst.plugin;
    Ports ports;std::vector<clap_param_info_t> params;
    if(!ports.read(plugin)||!read_params(plugin,params))return fail("invalid or unsupported metadata");
    put(root.get(),"id",argv[3]);
    json_object_set_new(root.get(),"inputs",port_json(ports.in));json_object_set_new(root.get(),"outputs",port_json(ports.out));
    json_object_set_new(root.get(),"effect_layout_supported",json_boolean(ports.effect()));
    bool instrument=false;
    if(ports.in.empty()&&ports.out.size()==1&&(ports.out[0]==1||ports.out[0]==2)){
        auto* notes=static_cast<const clap_plugin_note_ports_t*>(plugin->get_extension(plugin,CLAP_EXT_NOTE_PORTS));
        clap_note_port_info_t note{};
        instrument=notes&&notes->count&&notes->get&&notes->count(plugin,true)==1&&
            notes->get(plugin,0,true,&note)&&(note.supported_dialects&(CLAP_NOTE_DIALECT_CLAP|CLAP_NOTE_DIALECT_MIDI));
    }
    json_object_set_new(root.get(),"instrument_layout_supported",json_boolean(instrument));
    auto* parameters=json_array();json_object_set_new(root.get(),"parameters",parameters);
    for(auto& p:params){
        auto* item=json_object();integer(item,"id",p.id);integer(item,"flags",p.flags);
        put(item,"name",p.name);put(item,"module",p.module);put(item,"min",p.min_value);put(item,"max",p.max_value);put(item,"default",p.default_value);
        json_array_append_new(parameters,item);
    }
    if(mode=="inspect")return emit(root);
    if(!ports.effect())return fail("qualification requires one matching input/output bus of 1–8 channels");
    Events events;
    if(argc==6){
        char* end=nullptr;const auto id=std::strtoull(argv[4],&end,10);
        if(end==argv[4]||*end||id>=CLAP_INVALID_ID)return fail("invalid parameter ID");
        const auto value=std::strtod(argv[5],&end);
        auto it=std::find_if(params.begin(),params.end(),[&](auto& p){return p.id==id;});
        if(end==argv[5]||*end||it==params.end()||!std::isfinite(value)||value<it->min_value||value>it->max_value||
            (it->flags&(CLAP_PARAM_IS_READONLY|CLAP_PARAM_IS_HIDDEN))||((it->flags&CLAP_PARAM_IS_STEPPED)&&std::trunc(value)!=value))return fail("invalid parameter value");
        events.value.header={sizeof(clap_event_param_value_t),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_PARAM_VALUE,0};
        events.value.param_id=it->id;events.value.cookie=nullptr;events.value.note_id=-1;events.value.port_index=-1;events.value.channel=-1;events.value.key=-1;events.value.value=value;events.pending=true;
    }
    if(!inst.activate())return fail("activation or start-processing failed");
    auto* latency=static_cast<const clap_plugin_latency_t*>(plugin->get_extension(plugin,CLAP_EXT_LATENCY));
    integer(root.get(),"latency_samples",latency&&latency->get?latency->get(plugin):0);
    const uint32_t channels=ports.in[0];
    std::array<std::array<float,256>,8> input{},output{};
    std::array<float*,8> ip{},op{};
    for(unsigned c=0;c<channels;++c){ip[c]=input[c].data();op[c]=output[c].data();}
    double in_sq=0,out_sq=0,diff_sq=0;
    uint64_t n=0;
    constexpr unsigned blocks=64;
    for(unsigned block=0;block<blocks;++block){
        for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<256;++i){
            input[c][i]=float(.125*std::sin(6.283185307179586*(440.+110.*c)*(block*256+i)/48000.));
            output[c][i]=std::numeric_limits<float>::quiet_NaN();
        }
        clap_audio_buffer_t ib{ip.data(),nullptr,channels,0,0},ob{op.data(),nullptr,channels,0,0};
        clap_process_t process{int64_t(block)*256,256,nullptr,&ib,&ob,1,1,&events.in,&events.out};
        inst.host.audio=true;const auto status=plugin->process(plugin,&process);inst.host.audio=false;
        events.pending=false;
        if(status<CLAP_PROCESS_CONTINUE||status>CLAP_PROCESS_SLEEP||!inst.host.service(plugin))return fail("processing failed or plugin requested unsupported restart");
        for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<256;++i){
            const double x=input[c][i],y=output[c][i];
            if(!std::isfinite(y))return fail("plugin produced non-finite or unwritten output");
            in_sq+=x*x;out_sq+=y*y;diff_sq+=(x-y)*(x-y);++n;
        }
    }
    put(root.get(),"input_rms",std::sqrt(in_sq/n));put(root.get(),"output_rms",std::sqrt(out_sq/n));put(root.get(),"difference_rms",std::sqrt(diff_sq/n));
    integer(root.get(),"frames",blocks*256);return emit(root);
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    std::vector<std::string> args;std::vector<char*> raw;
    for(int i=0;i<argc;++i)args.push_back(utf8_path(std::filesystem::path(argv[i])));
    for(auto& a:args)raw.push_back(a.data());
    return run(argc,raw.data());
}
#else
int main(int argc,char** argv){return run(argc,argv);}
#endif
