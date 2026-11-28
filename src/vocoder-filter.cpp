#include <obs-module.h>
#include "framework/dsp/vocoder.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include <mutex>
namespace {
using namespace hyperdsp;
struct Source {
    std::mutex control;
    RealtimeHandoff<VocoderConfig> config;
    Vocoder engine;
    uint64_t published=0,applied=0;
};
struct Parameter {const char* key;const char* label;float VocoderSettings::*member;double min,max,step;const char* suffix;};
constexpr Parameter params[]={
    {"low","Analysis low frequency",&VocoderSettings::low,60,1000,10," Hz"},
    {"high","Analysis high frequency",&VocoderSettings::high,1500,12000,100," Hz"},
    {"width","Band width",&VocoderSettings::width,.5,2,.05," ×"},
    {"shift","Synthesis formant shift",&VocoderSettings::shift,-12,12,.5," st"},
    {"attack","Envelope attack",&VocoderSettings::attack,1,100,1," ms"},
    {"release","Envelope release",&VocoderSettings::release,5,1000,5," ms"},
    {"pitch","Carrier note frequency",&VocoderSettings::pitch,40,400,1," Hz"},
    {"tuning","Reference A4",&VocoderSettings::tuning,415,466,.1," Hz"},
    {"glide","Pitch transition time",&VocoderSettings::glide,0,200,1," ms"},
    {"correction","Note correction strength",&VocoderSettings::correction,0,1,.01,""},
    {"harmony1_interval","Harmony 1 interval",&VocoderSettings::harmony1_interval,-24,24,1," st"},
    {"harmony1_level","Harmony 1 level",&VocoderSettings::harmony1_level,0,1,.01,""},
    {"harmony2_interval","Harmony 2 interval",&VocoderSettings::harmony2_interval,-24,24,1," st"},
    {"harmony2_level","Harmony 2 level",&VocoderSettings::harmony2_level,0,1,.01,""},
    {"vibrato_rate","Vibrato rate",&VocoderSettings::vibrato_rate,.1,12,.1," Hz"},
    {"vibrato_depth","Vibrato depth",&VocoderSettings::vibrato_depth,0,200,1," cents"},
    {"noise","Carrier noise blend",&VocoderSettings::noise,0,1,.01,""},
    {"sensitivity","Envelope sensitivity",&VocoderSettings::sensitivity,.1,16,.1," ×"},
    {"wet","Vocoder mix",&VocoderSettings::wet,0,1,.01,""},
    {"output_db","Wet output gain",&VocoderSettings::output_db,-24,12,.5," dB"}
};
void defaults(obs_data_t* d){
    VocoderSettings s;obs_data_set_default_int(d,"bands",s.bands);obs_data_set_default_int(d,"carrier",s.carrier);
    obs_data_set_default_int(d,"pitch_mode",s.pitch_mode);obs_data_set_default_int(d,"root",s.root);obs_data_set_default_int(d,"scale",s.scale);
    obs_data_set_default_int(d,"harmony_mode",s.harmony_mode);
    obs_data_set_default_int(d,"harmony1_steps",s.harmony1_steps);obs_data_set_default_int(d,"harmony2_steps",s.harmony2_steps);
    for(auto& p:params)obs_data_set_default_double(d,p.key,s.*p.member);
}
void update(void* ptr,obs_data_t* d){
    auto& f=*static_cast<Source*>(ptr);obs_audio_info ai{};
    if(!obs_get_audio_info(&ai)||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    VocoderSettings s;
    s.bands=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"bands"),4,32));
    s.carrier=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"carrier"),0,3));
    s.pitch_mode=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"pitch_mode"),0,2));
    s.root=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"root"),0,11));
    s.scale=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"scale"),0,4));
    s.harmony_mode=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"harmony_mode"),0,1));
    s.harmony1_steps=int(std::clamp<int64_t>(obs_data_get_int(d,"harmony1_steps"),-14,14));
    s.harmony2_steps=int(std::clamp<int64_t>(obs_data_get_int(d,"harmony2_steps"),-14,14));
    for(auto& p:params)s.*p.member=float(obs_data_get_double(d,p.key));
    try{
        std::lock_guard lock(f.control);
        auto c=std::make_unique<VocoderConfig>(VocoderConfig::prepare(ai.samples_per_sec,s));
        c->revision=++f.published;f.config.publish(std::move(c));
    }catch(...){blog(LOG_WARNING,"[HyperDSP Vocoder] Configuration preparation failed");}
}
void* create(obs_data_t* d,obs_source_t*){
    try{auto f=std::make_unique<Source>();update(f.get(),d);return f.release();}catch(...){return nullptr;}
}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Vocoder";}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    auto* note=obs_properties_add_text(p,"flow","Voice (this source) → Analysis bands → Internal carrier → Vocoded voice",OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(note,true);
    auto* carrier=obs_properties_add_list(p,"carrier","Carrier sound",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    const char* names[]={"Saw — classic robot","Pulse — hollow","Triangle — soft","Noise — whisper"};
    for(unsigned j=0;j<4;++j)obs_property_list_add_int(carrier,names[j],j);
    auto list=[&](const char* key,const char* label,const char* const* names,unsigned count){
        auto* prop=obs_properties_add_list(p,key,label,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
        for(unsigned i=0;i<count;++i)obs_property_list_add_int(prop,names[i],i);
    };
    const char* modes[]={"Fixed carrier note","Follow voice pitch","Snap voice pitch to scale"};
    const char* roots[]={"C","C# / Db","D","D# / Eb","E","F","F# / Gb","G","G# / Ab","A","A# / Bb","B"};
    const char* scales[]={"Chromatic (all notes)","Major","Natural minor","Major pentatonic","Minor pentatonic"};
    list("pitch_mode","Carrier pitch mode",modes,3);
    list("root","Key / root note",roots,12);
    list("scale","Allowed notes",scales,5);
    const char* harmony_modes[]={"Fixed semitone intervals","Follow selected scale (steps)"};
    list("harmony_mode","Harmony tuning",harmony_modes,2);
    obs_properties_add_int_slider(p,"harmony1_steps","Harmony 1 scale steps",-14,14,1);
    obs_properties_add_int_slider(p,"harmony2_steps","Harmony 2 scale steps",-14,14,1);
    obs_properties_add_int_slider(p,"bands","Number of bands",4,32,1);
    for(auto& spec:params){
        auto* prop=obs_properties_add_float_slider(p,spec.key,spec.label,spec.min,spec.max,spec.step);
        if(*spec.suffix)obs_property_float_set_suffix(prop,spec.suffix);
    }
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    if(!ptr||!audio)return audio;
    auto& f=*static_cast<Source*>(ptr);auto* c=f.config.consume();obs_audio_info ai{};
    if(!c||!obs_get_audio_info(&ai)||ai.samples_per_sec!=c->rate)return audio;
    const auto channels=get_audio_channels(ai.speakers);if(!channels||channels>8)return audio;
    if(c->revision!=f.applied){f.engine.apply(*c);f.applied=c->revision;}
    std::array<float*,8> buffers{};
    for(unsigned j=0;j<channels;++j)buffers[j]=reinterpret_cast<float*>(audio->data[j]);
    f.engine.process(buffers.data(),channels,audio->frames);return audio;
}
}
extern "C" {
obs_source_info vocoder_filter={
    .id="hyperdsp_vocoder_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
