#include "framework/obs/deferred_properties.hpp"
#include <obs-module.h>
#include "framework/obs/runtime_properties.hpp"
#include "framework/dsp/faust_effect.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include "platform/native_library.hpp"
#include <fstream>
namespace {
using namespace hyperdsp;
struct Packet {
    std::shared_ptr<FaustEffect> engine;
    std::array<float,FaustEffect::max_controls> values{};
    unsigned rate=0,channels=0;
};
struct Source {
    std::mutex control;
    obs_source_t* source=nullptr;
    std::string accepted_path,accepted_include,accepted_code,error;
    Packet accepted;
    RealtimeHandoff<Packet> handoff;
};
std::string read_code(const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto size=f.tellg();
    if(!f||size<=0||size>256*1024)throw std::runtime_error("Missing or oversized Faust file (256 KiB limit)");
    std::string code(static_cast<size_t>(size),'\0');f.seekg(0);
    if(!f.read(code.data(),size))throw std::runtime_error("Failed to read Faust file");
    return code;
}
std::string key(const std::string& code,unsigned i){
    uint64_t hash=14695981039346656037ULL;
    for(unsigned char c:code){hash^=c;hash*=1099511628211ULL;}
    return "faust_"+std::to_string(hash)+"_"+std::to_string(i);
}
const char* name(void*){return "HyperDSP Faust (trusted DSP)";}
void defaults(obs_data_t* s){obs_data_set_default_bool(s,"trusted",false);obs_data_set_default_string(s,"path","");obs_data_set_default_string(s,"include_dir","");}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    std::unique_lock lock(f->control);
    bool refresh=false;
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    unsigned channels=get_audio_channels(ai.speakers);
    if(!channels||channels>MAX_AUDIO_CHANNELS||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    try{
        std::string path=obs_data_get_string(s,"path"),include=obs_data_get_string(s,"include_dir");
        Packet next=f->accepted;std::string code=f->accepted_code;
        if(!obs_data_get_bool(s,"trusted")||path.empty()){refresh=bool(next.engine);next.engine.reset();code.clear();path.clear();include.clear();}
        else{
            auto native=platform::native_path(path);
            if(!native.is_absolute()||native.extension()!=".dsp")throw std::runtime_error("Choose an absolute .dsp file");
            if(!include.empty()&&!platform::native_path(include).is_absolute())throw std::runtime_error("Include directory must be absolute");
            // Reading and compilation stay on the serialized control path.
            // Only compile when the source, directory or stream format changes.
            auto incoming=read_code(native);
            if(!next.engine||path!=f->accepted_path||include!=f->accepted_include||incoming!=code||next.rate!=ai.samples_per_sec||next.channels!=channels){
                auto directory=include.empty()?platform::utf8_path(native.parent_path()):include;
                next.engine=FaustEffect::compile(incoming,directory,ai.samples_per_sec,channels);
                code=std::move(incoming);refresh=true;
            }
        }
        next.rate=ai.samples_per_sec;next.channels=channels;
        if(next.engine)for(unsigned i=0;i<next.engine->controls().size();++i){
            const auto& c=next.engine->controls()[i];auto k=key(code,i);
            obs_data_set_default_double(s,k.c_str(),c.initial);
            next.values[i]=float(obs_data_get_double(s,k.c_str()));
        }
        auto packet=std::make_unique<Packet>(next);
        f->accepted=std::move(next);f->accepted_path=std::move(path);f->accepted_include=std::move(include);f->accepted_code=std::move(code);
        refresh=refresh||!f->error.empty();f->error.clear();
        f->handoff.publish(std::move(packet));
    }catch(const std::exception& e){
        refresh=f->error!=e.what();f->error=e.what();blog(LOG_WARNING,"[HyperDSP Faust] Rejected DSP: %s",e.what());
    }
    lock.unlock();
    if(refresh&&f->source)hyperdsp::request_properties_refresh(f->source);
}
void* create(obs_data_t* s,obs_source_t* source){
    auto f=std::make_unique<Source>();update(f.get(),s);f->source=source;return f.release();
}
void destroy(void* p){delete static_cast<Source*>(p);}
obs_properties_t* properties(void* ptr){
    auto* p=obs_properties_create();
    obs_runtime::add(p,obs_runtime::faust);
    auto* trust=obs_properties_add_bool(p,"trusted","Allow trusted local DSP code (not sandboxed)");
    obs_property_set_long_description(trust,"Only load your own or reviewed scripts. Compilation and script execution can consume resources or access local files through imports.");
    obs_properties_add_path(p,"path","Faust DSP file",OBS_PATH_FILE,"Faust (*.dsp)",nullptr);
    obs_properties_add_path(p,"include_dir","Optional Faust library directory",OBS_PATH_DIRECTORY,nullptr,nullptr);
    if(auto* f=static_cast<Source*>(ptr)){
        std::lock_guard lock(f->control);
        if(!f->error.empty()){
            auto detail=f->error.substr(0,512);
            for(auto& ch:detail)if(ch=='<'||ch=='>')ch=' ';
            if(f->error.size()>512)detail+=" … (full detail in OBS log)";
            const auto text="Rejected script; previous accepted processor retained (if available): "+detail;
            auto* message=obs_properties_add_text(p,"error",text.c_str(),OBS_TEXT_INFO);
            obs_property_text_set_info_word_wrap(message,true);
            obs_property_text_set_info_type(message,OBS_TEXT_INFO_WARNING);
            obs_property_set_long_description(message,f->error.c_str());
        }
        if(f->accepted.engine)for(unsigned i=0;i<f->accepted.engine->controls().size();++i){
            const auto& c=f->accepted.engine->controls()[i];auto k=key(f->accepted_code,i);
            obs_properties_add_float_slider(p,k.c_str(),c.label.c_str(),c.min,c.max,c.step>0?c.step:.001);
        }
    }
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<Source*>(ptr);if(!f||!audio)return audio;
    auto* state=f->handoff.consume();obs_audio_info ai{};
    if(!state||!state->engine||!obs_get_audio_info(&ai)||ai.samples_per_sec!=state->rate||get_audio_channels(ai.speakers)!=state->channels)return audio;
    std::array<float*,MAX_AUDIO_CHANNELS> p{};
    for(unsigned c=0;c<state->channels;++c)p[c]=reinterpret_cast<float*>(audio->data[c]);
    state->engine->process(p.data(),state->channels,audio->frames,state->values);return audio;
}
}
extern "C" {
struct obs_source_info faust_filter={
    .id="hyperdsp_faust_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
