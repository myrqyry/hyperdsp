#include <obs-module.h>
#include <util/platform.h>
#include "framework/dsp/surround.hpp"
#include "framework/dsp/realtime_snapshot.hpp"
#include "framework/obs/realtime_settings.hpp"
#include <cstdio>
#include <memory>
namespace {
using namespace hyperdsp;
constexpr const char* gain_keys[]={"gain_fl","gain_fr","gain_c","gain_lfe","gain_rl","gain_rr","gain_sl","gain_sr"};
constexpr const char* peak_keys[]={"peak_fl","peak_fr","peak_c","peak_lfe","peak_rl","peak_rr","peak_sl","peak_sr"};
constexpr const char* rms_keys[]={"rms_fl","rms_fr","rms_c","rms_lfe","rms_rl","rms_rr","rms_sl","rms_sr"};
constexpr const char* labels[]={"Front left","Front right","Center","LFE","Rear left","Rear right","Side left","Side right"};
struct Parameter {const char* key;const char* label;float SurroundSettings::*member;double lo,hi,step;const char* suffix;};
constexpr Parameter controls[]={
    {"center","Center extraction",&SurroundSettings::center,0,1,.01,""},
    {"spread","Surround ambience",&SurroundSettings::spread,0,1,.01,""},
    {"lfe","LFE send",&SurroundSettings::lfe,0,1,.01,""},
    {"lfe_hz","LFE cutoff",&SurroundSettings::lfe_hz,40,250,1," Hz"},
    {"pan_x","Position left / right",&SurroundSettings::pan_x,-1,1,.01,""},
    {"pan_y","Position rear / front",&SurroundSettings::pan_y,-1,1,.01,""},
    {"output_db","Output trim",&SurroundSettings::output_db,-60,12,.1," dB"}};
struct Frame {
    SurroundMeter meter;
    uint64_t generation=0,stamp=0;
    unsigned channels=0;
};
struct Source {
    RealtimeSettings<SurroundSettings> params;
    RealtimeSnapshot<Frame> status;
    Surround engine;
    obs_source_t* source=nullptr;
    unsigned rate=0,channels=0;
    uint64_t generation=0;
    bool read(Frame& frame){
        if(!source||!obs_source_enabled(source)||obs_source_removed(source))return false;
        obs_audio_info ai{};
        if(!obs_get_audio_info(&ai))return false;
        const unsigned n=ai.speakers==SPEAKERS_5POINT1?6:ai.speakers==SPEAKERS_7POINT1?8:0;
        return status.visit([&](const Frame& f){
            const auto now=os_gettime_ns();
            if(!f.channels||f.channels!=n||f.generation!=params.latest_generation()||!f.stamp||now<f.stamp||now-f.stamp>=500000000ULL)return false;
            frame=f;return true;
        });
    }
};
void defaults(obs_data_t* d){
    const SurroundSettings s;
    obs_data_set_default_int(d,"mode",0);
    for(auto& p:controls)obs_data_set_default_double(d,p.key,s.*p.member);
    for(auto* key:gain_keys)obs_data_set_default_double(d,key,0);
}
void update(void* ptr,obs_data_t* d){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    SurroundSettings s;
    auto m=obs_data_get_int(d,"mode");s.mode=m>=0&&m<=3?SurroundMode(m):SurroundMode::Bypass;
    for(auto& p:controls)s.*p.member=float(obs_data_get_double(d,p.key));
    for(unsigned i=0;i<8;++i)s.gain_db[i]=float(obs_data_get_double(d,gain_keys[i]));
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    unsigned n=ai.speakers==SPEAKERS_5POINT1?6:ai.speakers==SPEAKERS_7POINT1?8:0;
    try{f->params.publish(s,d,ai.samples_per_sec,n);}
    catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Surround] Settings preparation failed: %s",e.what());}
}
void status(void* ptr,calldata_t* d){
    auto* f=static_cast<Source*>(ptr);Frame frame;
    bool ok=f&&f->read(frame);calldata_set_bool(d,"available",ok);calldata_set_int(d,"channels",ok?frame.channels:0);
    for(unsigned i=0;i<8;++i){calldata_set_float(d,peak_keys[i],ok?frame.meter.peak[i]:0);calldata_set_float(d,rms_keys[i],ok?frame.meter.rms[i]:0);}
}
void* create(obs_data_t* d,obs_source_t* source){
    auto f=std::make_unique<Source>();f->source=source;update(f.get(),d);
    proc_handler_add(obs_source_get_proc_handler(source),
        "void hyperdsp_surround_status_v1(out bool available, out int channels, out float peak_fl, out float peak_fr, out float peak_c, out float peak_lfe, out float peak_rl, out float peak_rr, out float peak_sl, out float peak_sr, out float rms_fl, out float rms_fr, out float rms_c, out float rms_lfe, out float rms_rl, out float rms_rr, out float rms_sl, out float rms_sr)",status,f.get());
    return f.release();
}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Surround";}
bool visibility(obs_properties_t* p,obs_property_t*,obs_data_t* d){
    const auto m=obs_data_get_int(d,"mode");const bool upmix=m==1||m==2;
    for(unsigned i=0;i<4;++i)obs_property_set_visible(obs_properties_get(p,controls[i].key),upmix);
    for(unsigned i=4;i<6;++i)obs_property_set_visible(obs_properties_get(p,controls[i].key),m==2);
    return true;
}
std::string description(Source* f){
    Frame a;if(!f||!f->read(a))return "No fresh active surround audio. Select 5.1 or 7.1 in OBS Settings > Audio, play audio and refresh.";
    std::string line;
    for(unsigned i=0;i<a.channels;++i){
        char buf[90];const float db=20*std::log10(std::max(1e-6f,a.meter.peak[i]));
        std::snprintf(buf,sizeof(buf),"%s %+.1f dBFS%s",labels[i],db,a.meter.peak[i]>=1?" (CLIP)":"");
        if(i)line+=" | ";line+=buf;
    }return line;
}
bool refresh(obs_properties_t* p,obs_property_t*,void* ptr){
    auto text=description(static_cast<Source*>(ptr));obs_property_set_description(obs_properties_get(p,"meter"),text.c_str());return true;
}
obs_properties_t* properties(void* ptr){
    auto* p=obs_properties_create();
    auto* m=obs_properties_add_list(p,"mode","Processing mode",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(m,"Bypass",0);
    obs_property_list_add_int(m,"Stereo-safe upmix (FL/FR input)",1);
    obs_property_list_add_int(m,"Immersive upmix (FL/FR input)",2);
    obs_property_list_add_int(m,"Direct speaker trim (existing channels)",3);
    obs_property_set_modified_callback(m,visibility);
    obs_properties_add_text(p,"notice","Starts in Bypass to preserve existing surround channels. Choose Stereo-safe upmix for a stereo input, or Direct speaker trim for native surround. 5.1 / 7.1 master output only. Upmix explicitly replaces existing center, LFE and rear/side content from FL/FR; use Direct for native surround. Stereo-safe fold assumes -3 dB center/rear/side and excludes LFE; unity trims required. No limiter. Default output trim is -3 dB.",OBS_TEXT_INFO);
    for(auto& c:controls){auto* v=obs_properties_add_float_slider(p,c.key,c.label,c.lo,c.hi,c.step);if(*c.suffix)obs_property_float_set_suffix(v,c.suffix);}
    for(unsigned i=0;i<8;++i){auto* g=obs_properties_add_float_slider(p,gain_keys[i],labels[i],-60,12,.1);obs_property_float_set_suffix(g," dB");}
    auto text=description(static_cast<Source*>(ptr));obs_properties_add_text(p,"meter",text.c_str(),OBS_TEXT_INFO);
    obs_properties_add_button2(p,"refresh_meter","Refresh channel peaks",refresh,ptr);
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* a){
    auto* f=static_cast<Source*>(ptr);if(!f||!a||!a->frames)return a;
    auto* packet=f->params.consume();obs_audio_info ai{};
    unsigned n=0;
    if(obs_get_audio_info(&ai))n=ai.speakers==SPEAKERS_5POINT1?6:ai.speakers==SPEAKERS_7POINT1?8:0;
    if(!packet||!n||packet->channels!=n||packet->rate!=ai.samples_per_sec||packet->rate<8000||packet->rate>192000){f->status.publish({});return a;}
    if(packet->generation!=f->generation){
        if(f->rate!=packet->rate||f->channels!=n){f->rate=packet->rate;f->channels=n;f->engine.reset(f->rate,n,packet->settings);}
        else f->engine.set(packet->settings);
        f->generation=packet->generation;
    }
    float* planes[8]{};for(unsigned i=0;i<n;++i)planes[i]=reinterpret_cast<float*>(a->data[i]);
    if(f->engine.process(planes,n,a->frames))f->status.publish({f->engine.meter(),packet->generation,os_gettime_ns(),n});
    else f->status.publish({});
    return a;
}
}
extern "C" {
struct obs_source_info surround_filter={.id="hyperdsp_surround_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,.get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process};
}
