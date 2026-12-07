#include "effect-library.hpp"
#include "framework/obs/parameter_properties.hpp"
#include "framework/obs/realtime_settings.hpp"
namespace {
using namespace hyperdsp;
struct Source{RealtimeSettings<AmpSettings,Amp> settings;uint64_t generation=0;};
void defaults(obs_data_t* s){obs_data_set_default_int(s,"mode",1);obs_parameters::defaults(s,AmpSettings{},amp_parameters);}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);obs_audio_info ai{};
    if(!f||!obs_get_audio_info(&ai))return;
    auto channels=get_audio_channels(ai.speakers);
    if(!channels||channels>8||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    AmpSettings settings;settings.mode=unsigned(obs_data_get_int(s,"mode"));obs_parameters::read(s,settings,amp_parameters);
    try{f->settings.publish(settings,s,ai.samples_per_sec,channels,[](Amp& e,unsigned rate,unsigned ch,const AmpSettings& s){e.reset(rate,ch,s);});}
    catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Amplifier] %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){auto f=std::make_unique<Source>();update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Amplifier";}
bool visibility(obs_properties_t* p,obs_property_t*,obs_data_t* s){
    auto m=obs_data_get_int(s,"mode");
    for(auto& spec:amp_parameters){
        std::string_view k=spec.key;
        bool visible=m!=0;
        const bool pre=(m>=1&&m<=4)||m==9,power=(m>=1&&m<=4)||(m>=10&&m<=13);
        const bool tone=m>=1&&m<=8;
        if(k=="drive"||k=="bias"||k=="plate")visible=pre;
        if(k=="bass"||k=="mid"||k=="treble")visible=tone;
        if(k=="presence")visible=tone&&m!=1&&m!=5;
        if(k=="power_drive")visible=power;
        obs_property_set_visible(obs_properties_get(p,spec.key),visible);
    }return true;
}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();auto* mode=obs_properties_add_list(p,"mode","Amplifier",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_set_long_description(mode,"Procedural tube and tone-stack models. For measured speaker responses, add HyperDSP Convolution after the amplifier.");
    add_native_modes(mode,amp_modes);obs_property_set_modified_callback(mode,visibility);
    for(auto& spec:amp_parameters)obs_parameters::add(p,spec);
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
extern "C" {obs_source_info amp_filter={.id="hyperdsp_amp_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
.get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process};}
