#include "effect-library.hpp"
#include "framework/obs/filter_telemetry.hpp"
#include "framework/obs/parameter_properties.hpp"
#include <obs-module.h>
#include "framework/obs/realtime_settings.hpp"
namespace {
using namespace hyperdsp;
struct Source{
    RealtimeSettings<DynamicEqSettings> parameters;
    DynamicEq engine;FilterTelemetry telemetry;
    obs_source_t* source=nullptr;
    unsigned rate=0,channels=0;uint64_t generation=0;
};
void defaults(obs_data_t* s){
    DynamicEqSettings f;
    obs_data_set_default_int(s,"mode",1);
    obs_data_set_default_string(s,"sidechain_source","");
    obs_parameters::defaults(s,f,dynamic_eq_parameters);
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    DynamicEqSettings settings;settings.enabled=obs_data_get_int(s,"mode")==1;
    obs_parameters::read(s,settings,dynamic_eq_parameters);
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    try{
        f->parameters.publish_with_routes(settings,s,ai.samples_per_sec,get_audio_channels(ai.speakers),[](ExternalInputs& external,obs_data_t* data,const DynamicEqSettings&){
            external.configure_sidechain(obs_data_get_string(data,"sidechain_source"));
        });
        f->telemetry.invalidate();
    }
    catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP DynamicEq] Settings preparation failed: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t* source){auto f=std::make_unique<Source>();f->source=source;f->telemetry.attach(source);update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Dynamic EQ";}
obs_properties_t* properties(void* ptr){
    auto* p=obs_properties_create();
    auto* mode=obs_properties_add_list(p,"mode","Dynamic EQ type",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    add_native_modes(mode,dynamic_eq_modes);
    for(auto& parameter:dynamic_eq_parameters)obs_parameters::add(p,parameter);
    auto* sc=obs_properties_add_list(p,"sidechain_source","Sidechain audio source",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    auto* f=static_cast<Source*>(ptr);
    if(f&&f->source){
        auto* settings=obs_source_get_settings(f->source);
        audio_source_choices(sc,settings?obs_data_get_string(settings,"sidechain_source"):nullptr);
        if(settings)obs_data_release(settings);
    }else audio_source_choices(sc,nullptr);
    obs_property_set_long_description(sc,"Optional audio-rate sidechain detector input. Empty uses the main input signal.");
    obs_properties_add_text(p,"notice","Frequency-selective linked peak detector. Negative dynamic gain cuts loud bands; positive gain boosts them. Set center near 5–8 kHz for de-essing. No lookahead or peak limiter.",OBS_TEXT_INFO);
    if(ptr)static_cast<Source*>(ptr)->telemetry.add_button(p);
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* a){
    auto* f=static_cast<Source*>(ptr);if(!f||!a)return a;
    auto* state=f->parameters.consume();
    if(!state||state->rate<8000||state->rate>192000||!state->channels||state->channels>MAX_AUDIO_CHANNELS){f->telemetry.invalidate();return a;}
    if(state->generation!=f->generation){
        if(f->rate!=state->rate||f->channels!=state->channels){
            f->rate=state->rate;f->channels=state->channels;f->engine.reset(f->rate,state->settings);
        }else f->engine.set(state->settings);
        f->generation=state->generation;f->telemetry.invalidate();
    }
    const auto epoch=f->telemetry.epoch();
    std::array<float*,MAX_AUDIO_CHANNELS> p{};
    for(unsigned c=0;c<f->channels;++c)p[c]=reinterpret_cast<float*>(a->data[c]);
    if(state->external.has_sidechain()&&a->frames){
        float sc[512];bool sc_available[512];
        unsigned pos=0;
        while(pos<a->frames){
            const unsigned n=std::min(512u,a->frames-pos);
            const auto chunk_timestamp=a->timestamp+(f->rate?std::uint64_t(pos)*1'000'000'000ULL/f->rate:0);
            state->external.read_sidechain(sc,sc_available,n,chunk_timestamp,f->rate);
            std::array<float*,MAX_AUDIO_CHANNELS> slice{};
            for(unsigned c=0;c<f->channels;++c)if(p[c])slice[c]=p[c]+pos;
            f->engine.process(slice.data(),f->channels,n,sc,n,sc_available);
            pos+=n;
        }
    }else f->engine.process(p.data(),f->channels,a->frames);
    if(state->settings.enabled&&a->frames&&state->generation==f->parameters.latest_generation())
        f->telemetry.publish(f->rate,[&]{return dynamic_eq_telemetry(f->engine);},epoch);
    return a;
}
}
extern "C" {
struct obs_source_info dynamic_eq_filter={
    .id="hyperdsp_dynamic_eq_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
