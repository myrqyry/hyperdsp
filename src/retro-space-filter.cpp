#include <obs-module.h>
#include "framework/dsp/retro_space.hpp"
#include "framework/obs/realtime_settings.hpp"
namespace {
using namespace hyperdsp;
struct Source {RealtimeSettings<RetroSpaceSettings,RetroSpace> parameters;uint64_t generation=0;};
struct IntParam{const char* key;const char* name;unsigned RetroSpaceSettings::*member;unsigned max;};
constexpr IntParam integers[]={
    {"reverb_time","Reverb time",&RetroSpaceSettings::reverb_time,127},
    {"reverb_feedback","Delay feedback",&RetroSpaceSettings::reverb_feedback,127},
    {"reverb_level","Reverb level",&RetroSpaceSettings::reverb_level,127},
    {"reverb_lpf","Reverb pre-LPF",&RetroSpaceSettings::reverb_lpf,4},
    {"chorus_rate","Chorus rate",&RetroSpaceSettings::chorus_rate,127},
    {"chorus_depth","Chorus depth",&RetroSpaceSettings::chorus_depth,127},
    {"chorus_delay","Chorus delay",&RetroSpaceSettings::chorus_delay,127},
    {"chorus_feedback","Chorus feedback",&RetroSpaceSettings::chorus_feedback,127},
    {"chorus_level","Chorus level",&RetroSpaceSettings::chorus_level,127},
    {"chorus_lpf","Chorus pre-LPF",&RetroSpaceSettings::chorus_lpf,4},
    {"chorus_to_reverb","Chorus to reverb",&RetroSpaceSettings::chorus_to_reverb,127}};
struct FloatParam{const char* key;const char* name;float RetroSpaceSettings::*member;float lo,hi,step;};
constexpr FloatParam floats[]={
    {"reverb_send","Reverb input send",&RetroSpaceSettings::reverb_send,0,1,.01f},
    {"chorus_send","Chorus input send",&RetroSpaceSettings::chorus_send,0,1,.01f},
    {"mix","Wet return mix",&RetroSpaceSettings::mix,0,1,.01f},
    {"input_db","Input gain (dB)",&RetroSpaceSettings::input_db,-24,24,.1f},
    {"output_db","Output gain (dB)",&RetroSpaceSettings::output_db,-24,24,.1f}};
RetroSpaceSettings read(obs_data_t* s){
    RetroSpaceSettings f;f.character=unsigned(std::clamp<int64_t>(obs_data_get_int(s,"character"),0,7));
    for(auto& p:integers)f.*p.member=unsigned(std::clamp<int64_t>(obs_data_get_int(s,p.key),0,p.max));
    for(auto& p:floats)f.*p.member=MixSettings::bounded(obs_data_get_double(s,p.key),p.lo,p.hi,f.*p.member);
    return f;
}
void defaults(obs_data_t* s){
    RetroSpaceSettings f;obs_data_set_default_int(s,"character",f.character);
    for(auto& p:integers)obs_data_set_default_int(s,p.key,f.*p.member);
    for(auto& p:floats)obs_data_set_default_double(s,p.key,f.*p.member);
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    unsigned channels=get_audio_channels(ai.speakers);
    if(channels<1||channels>2||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    try{f->parameters.publish(read(s),s,ai.samples_per_sec,channels,[](RetroSpace& e,unsigned rate,unsigned count,const RetroSpaceSettings& settings){e.reset(rate,count,settings);});}
    catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Retro Space] %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){auto f=std::make_unique<Source>();update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Retro Space (SC-55)";}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    obs_properties_add_text(p,"description","EmuSC hardware-effect model. Mono send / stereo returns at native 32 kHz. Mono and stereo only; unsupported layouts pass dry.",OBS_TEXT_INFO);
    auto* modes=obs_properties_add_list(p,"character","Reverb character",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    const char* names[]={"Room 1","Room 2","Room 3","Hall 1","Hall 2","Plate","Delay","Panning delay"};
    for(unsigned i=0;i<8;++i)obs_property_list_add_int(modes,names[i],i);
    obs_property_set_long_description(modes,"Changing character fades the reverb return out over 8 ms, resets the tail, then fades in over 8 ms. Chorus and dry signal are unaffected.");
    for(auto& f:integers)obs_properties_add_int_slider(p,f.key,f.name,0,f.max,1);
    for(auto& f:floats)obs_properties_add_float_slider(p,f.key,f.name,f.lo,f.hi,f.step);
    return p;
}
obs_audio_data* process(void* p,obs_audio_data* audio){
    auto* f=static_cast<Source*>(p);if(!f||!audio)return audio;
    const auto* state=f->parameters.consume();obs_audio_info ai{};
    if(!state||!obs_get_audio_info(&ai)||ai.samples_per_sec!=state->rate||get_audio_channels(ai.speakers)!=state->channels)return audio;
    auto& engine=*state->engine;
    if(state->generation!=f->generation){engine.set(state->settings);f->generation=state->generation;}
    std::array<float*,2> planes{};
    for(unsigned c=0;c<state->channels;++c)planes[c]=reinterpret_cast<float*>(audio->data[c]);
    engine.process(planes.data(),state->channels,audio->frames);return audio;
}
}
extern "C" {
struct obs_source_info retro_space_filter={
    .id="hyperdsp_retro_space_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
