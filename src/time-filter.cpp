#include "effect-library.hpp"
#include "framework/obs/parameter_properties.hpp"
#include <obs-module.h>
#include "framework/dsp/time_effect.hpp"
#include "framework/obs/route_properties.hpp"
#include "framework/obs/realtime_settings.hpp"
#include "interop/timeline_tempo.hpp"
namespace {
using namespace hyperdsp;
struct Source {
    RealtimeSettings<TimeSettings,TimeEffect> parameters;
    uint64_t generation=0;
    TimelineTempoInterest tempo;
};
TimeSettings read(obs_data_t* s){
    TimeSettings f;
    auto mode=obs_data_get_int(s,"mode");f.mode=mode>=0&&mode<=7?TimeMode(mode):TimeMode::Bypass;
    obs_parameters::read(s,f,time_parameters);
    auto retime=obs_data_get_int(s,"retime_mode");f.retime_mode=retime>=0&&retime<=2?unsigned(retime):0;
    auto division=obs_data_get_int(s,"tempo_division");f.tempo_division=division>=1&&division<=6?unsigned(division):0;
    for(unsigned i=0;i<modulation_slots;++i)f.routes[i]=obs_routes::read(s,i,5);
    return f;
}
void defaults(obs_data_t* s){
    TimeSettings f;
    obs_data_set_default_int(s,"mode",1);
    obs_data_set_default_int(s,"tempo_division",0);
    obs_data_set_default_int(s,"retime_mode",0);
    obs_parameters::defaults(s,f,time_parameters);
    obs_routes::defaults(s);
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    auto settings=read(s);obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    const auto channels=get_audio_channels(ai.speakers);
    if(ai.samples_per_sec<8000||ai.samples_per_sec>192000||!channels||channels>MAX_AUDIO_CHANNELS)return;
    try{
        f->parameters.publish(settings,s,ai.samples_per_sec,channels,[](TimeEffect& engine,unsigned rate,unsigned channels,const TimeSettings& settings){
            engine.reset(rate,channels,settings);
        });
        f->tempo.configure(settings.tempo_division>0&&(settings.mode==TimeMode::Echo||settings.mode==TimeMode::PingPong||settings.mode==TimeMode::BeatRepeat));
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Time] Settings preparation failed: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){auto f=std::make_unique<Source>();update(f.get(),s);return f.release();}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Time (Delay / Chorus / Pitch)";}
bool visibility(obs_properties_t* p,obs_property_t* prop,obs_data_t* s){
    while(auto* parent=obs_properties_get_parent(p))p=parent;
    auto mode=obs_data_get_int(s,"mode");
    auto show=[&](const char* key,bool visible){obs_property_set_visible(obs_properties_get(p,key),visible);};
    const bool moving=mode>=3&&mode<=5;
    const bool feedback=mode==1||mode==2||mode==4;
    show("tempo_division",mode==1||mode==2||mode==7);show("retime_mode",mode==1||mode==2);
    show("delay_ms",mode!=0&&mode!=6);show("pitch",mode==6);show("pitch_window_ms",mode==6);show("feedback",feedback);show("damping",feedback);
    show("repeat_trigger",mode==7);show("repeat_count",mode==7);show("repeat_fade_ms",mode==7);
    show("depth_ms",moving);show("rate_hz",moving);show("stereo",moving);
    auto* delay=obs_properties_get(p,"delay_ms");
    if(delay){
        const double maximum=moving?short_delay_max(mode):2000;
        obs_property_float_set_limits(delay,moving?.1:.001,maximum,moving?.1:.001);
        if(moving&&obs_data_get_double(s,"delay_ms")>maximum)
            obs_data_set_double(s,"delay_ms",short_delay_default(mode));
    }
    return obs_routes::visibility(p,prop,s);
}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    auto* mode=obs_properties_add_list(p,"mode","Time effect",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    hyperdsp::add_native_modes(mode,hyperdsp::time_modes);
    obs_parameters::add(p,time_parameters[0]);
    auto* tempo=obs_properties_add_list(p,"tempo_division","Delay timing",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(unsigned i=0;i<std::size(time_tempo_labels);++i)obs_property_list_add_int(tempo,time_tempo_labels[i],i);
    obs_property_set_long_description(tempo,"Optional Timeline BPM; pause does not change tempo. Missing/stale clock or note duration over 2 seconds uses the manual Delay value. Echo, Ping-pong and Beat repeat.");
    auto* retime=obs_properties_add_list(p,"retime_mode","Delay changes",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(unsigned i=0;i<std::size(time_retime_labels);++i)obs_property_list_add_int(retime,time_retime_labels[i],i);
    obs_property_set_long_description(retime,"Automatic crossfades synchronized note changes, while manual delay edits glide. Crossfade taps blends two fixed delay positions over 10 ms; tape-style glide moves one tap. Reactive delay modulation still moves the taps.");
    obs_parameters::add(p,time_parameters[1]);
    obs_parameters::add(p,time_parameters[2]);
    obs_parameters::add(p,time_parameters[3]);
    obs_parameters::add(p,time_parameters[4]);
    obs_parameters::add(p,time_parameters[5]);
    obs_parameters::add(p,time_parameters[6]);
    obs_parameters::add(p,time_parameters[7]);
    obs_parameters::add(p,time_parameters[8]);
    obs_parameters::add(p,time_parameters[9]);
    obs_parameters::add(p,time_parameters[10]);
    obs_property_set_long_description(obs_properties_get(p,"pitch_window_ms"),"Short windows give faster, more granular color; long windows reduce modulation spacing but use more audio history. Changes crossfade over 10 ms.");
    for(unsigned i=11;i<std::size(time_parameters);++i)obs_parameters::add(p,time_parameters[i]);
    obs_property_set_long_description(obs_properties_get(p,"repeat_trigger"),"Raise to 1 to capture the next slice and repeat it. Return to 0 to rearm. Length and repeat count latch on the rising edge.");
    obs_routes::add(p,{"Delay (ms)","Feedback","Depth (ms)","Rate (Hz)","Wet / dry","Output amplitude"},
        "Signed amount in destination units. Delay ±2000 ms, feedback ±0.95, depth ±30 ms, rate ±10 Hz, mix/output ±1. Short-delay modes clamp center and excursion.");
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
    if(state->settings.tempo_division)engine.set_transport_bpm(timeline_tempo_bpm());
    else engine.set_transport_bpm(0);
    engine.external_values(state->external.snapshot());engine.process(buffers.data(),state->channels,audio->frames);
    return audio;
}
}
extern "C" {
struct obs_source_info time_filter={
    .id="hyperdsp_time_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
