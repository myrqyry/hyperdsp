#include "effect-library.hpp"
#include <obs-module.h>
#include "framework/dsp/spectral.hpp"
#include "framework/obs/route_properties.hpp"
#include "framework/obs/parameter_properties.hpp"
#include "framework/obs/realtime_settings.hpp"
namespace {
using namespace hyperdsp;
struct Source {
    RealtimeSettings<SpectralSettings,Spectral> parameters;
    uint64_t generation=0;
};
SpectralSettings read(obs_data_t* s){
    SpectralSettings f;
    auto mode=obs_data_get_int(s,"mode");f.mode=mode>=0&&mode<=5?SpectralMode(mode):SpectralMode::Bypass;
    obs_parameters::read(s,f,spectral_parameters);
    for(unsigned i=0;i<modulation_slots;++i)f.routes[i]=obs_routes::read(s,i,7);
    return f;
}
void defaults(obs_data_t* s){
    SpectralSettings f;
    obs_data_set_default_int(s,"mode",1);
    obs_parameters::defaults(s,f,spectral_parameters);
    obs_routes::defaults(s);
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    auto settings=read(s);obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    const auto channels=get_audio_channels(ai.speakers);
    if(ai.samples_per_sec<8000||ai.samples_per_sec>192000||!channels||channels>MAX_AUDIO_CHANNELS)return;
    try{
        f->parameters.publish(settings,s,ai.samples_per_sec,channels,[](Spectral& engine,unsigned rate,unsigned channels,const SpectralSettings& settings){
            engine.reset(rate,channels,settings);
        });
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Spectral] Settings preparation failed: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){auto f=std::make_unique<Source>();update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Spectral";}
bool visibility(obs_properties_t* p,obs_property_t* prop,obs_data_t* s){
    while(auto* parent=obs_properties_get_parent(p))p=parent;
    auto mode=obs_data_get_int(s,"mode");
    auto show=[&](const char* key,bool visible){obs_property_set_visible(obs_properties_get(p,key),visible);};
    for(auto k:{"threshold","range","attack","release"})show(k,mode==1);
    show("hold",mode==2);show("smear_ms",mode==3);show("pitch",mode==4);show("shift_hz",mode==5);
    return obs_routes::visibility(p,prop,s);
}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    auto* mode=obs_properties_add_list(p,"mode","Spectral effect",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    hyperdsp::add_native_modes(mode,hyperdsp::spectral_modes);
    obs_property_set_long_description(mode,"1024-sample analysis/synthesis delay when active, with internal dry alignment. Bypass is undelayed.");
    for(auto& spec:spectral_parameters){
        auto* property=obs_parameters::add(p,spec);
        if(std::string_view(spec.key)=="hold")
            obs_property_set_long_description(property,"Captures the next analysis frame on crossing 0.5 and continues its measured bin phase advance until released.");
    }
    obs_routes::add(p,{"Threshold (dB)","Range (dB)","Freeze hold","Memory time (ms)","Wet / dry","Output amplitude","Pitch (semitones)","Frequency shift (Hz)"},
        "Signed amounts in destination units. Freeze is triggered when summed hold crosses 0.5. Spectral destinations are sampled at analysis hops.");
    obs_property_set_modified_callback(mode,visibility);return p;
}
obs_audio_data* process(void* p,obs_audio_data* audio){
    auto* f=static_cast<Source*>(p);if(!f||!audio)return audio;
    auto* state=f->parameters.consume();
    obs_audio_info ai{};if(!state||!obs_get_audio_info(&ai)||ai.samples_per_sec!=state->rate||
        get_audio_channels(ai.speakers)!=state->channels)return audio;
    auto& engine=*state->engine;
    if(state->generation!=f->generation){engine.set(state->settings);f->generation=state->generation;}
    std::array<float*,MAX_AUDIO_CHANNELS> buffers{};
    for(unsigned c=0;c<state->channels;++c)buffers[c]=reinterpret_cast<float*>(audio->data[c]);
    engine.external_values(state->external.snapshot());engine.process(buffers.data(),state->channels,audio->frames);
    return audio;
}
}
extern "C" {
struct obs_source_info spectral_filter={
    .id="hyperdsp_spectral_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
