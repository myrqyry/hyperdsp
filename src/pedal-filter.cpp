#include "effect-library.hpp"
#include "framework/obs/parameter_properties.hpp"
#include "framework/obs/realtime_settings.hpp"
namespace {
using namespace hyperdsp;
struct Source{RealtimeSettings<PedalSettings,Pedal> settings;uint64_t generation=0;};
void defaults(obs_data_t* s){obs_data_set_default_int(s,"mode",1);obs_parameters::defaults(s,PedalSettings{},pedal_parameters);}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);obs_audio_info ai{};
    if(!f||!obs_get_audio_info(&ai))return;
    auto channels=get_audio_channels(ai.speakers);
    if(!channels||channels>8||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    PedalSettings settings;settings.mode=unsigned(obs_data_get_int(s,"mode"));obs_parameters::read(s,settings,pedal_parameters);
    try{f->settings.publish(settings,s,ai.samples_per_sec,channels,[](Pedal& e,unsigned rate,unsigned ch,const PedalSettings& s){e.reset(rate,ch,s);});}
    catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Pedals] %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){auto f=std::make_unique<Source>();update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Pedals";}
bool visibility(obs_properties_t* p,obs_property_t*,obs_data_t* s){
    auto m=obs_data_get_int(s,"mode");
    for(auto& spec:pedal_parameters){
        std::string_view k=spec.key;
        bool visible=m!=0;
        if(k=="tone")visible=m!=0&&m!=5;
        if(k=="rate_hz")visible=m==6;
        if(k=="expression")visible=m==7||m==8;
        if(k=="bpm")visible=m==8;
        obs_property_set_visible(obs_properties_get(p,spec.key),visible);
    }return true;
}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();auto* mode=obs_properties_add_list(p,"mode","Pedal",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_set_long_description(mode,"Native-rate pedal models; no oversampling or fixed buffering latency. High gain can clip downstream; adjust output gain.");
    add_native_modes(mode,pedal_modes);obs_property_set_modified_callback(mode,visibility);
    for(auto& spec:pedal_parameters)obs_parameters::add(p,spec);
    obs_property_set_long_description(obs_properties_get(p,"amount"),"Drive, sustain or phaser depth; wah uses drive and performance sensitivity.");
    obs_property_set_long_description(obs_properties_get(p,"tone"),"Tone for drive/fuzz, fizz cutoff for metal, feedback for phaser, resonance for wah.");
    obs_property_set_long_description(obs_properties_get(p,"bpm"),"Local expression clock; not synchronized to OBS Timeline.");
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<Source*>(ptr);if(!f||!audio)return audio;
    auto* s=f->settings.consume();obs_audio_info ai{};
    if(!s||!obs_get_audio_info(&ai)||ai.samples_per_sec!=s->rate||get_audio_channels(ai.speakers)!=s->channels)return audio;
    if(f->generation!=s->generation){s->engine->set(s->settings);f->generation=s->generation;}
    std::array<float*,8> p{};for(unsigned c=0;c<s->channels;++c)p[c]=reinterpret_cast<float*>(audio->data[c]);
    s->engine->process(p.data(),s->channels,audio->frames);return audio;
}
}
extern "C" {obs_source_info pedal_filter={.id="hyperdsp_pedal_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
.get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process};}
