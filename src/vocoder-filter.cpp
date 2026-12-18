#include <obs-module.h>
#include <callback/proc.h>
#include <callback/calldata.h>
#include <util/platform.h>
#include <cstdio>
#include <string>
#include "framework/dsp/realtime_snapshot.hpp"
#include "framework/dsp/vocoder.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include <mutex>
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/vocoder_pitch.hpp"
#endif
namespace {
using namespace hyperdsp;
struct PitchFrame {Vocoder::PitchStatus pitch{};uint64_t stamp=0;float consonant_mix=0;};
constexpr const char* note_keys[]={"note_c","note_cs","note_d","note_ds","note_e","note_f","note_fs","note_g","note_gs","note_a","note_as","note_b"};
constexpr const char* note_names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
struct Packet {VocoderConfig config;unsigned channels=0;};
struct Source {
    obs_source_t* source=nullptr;
    std::mutex control;
    RealtimeHandoff<Packet> config;
    Vocoder engine;
    RealtimeSnapshot<PitchFrame> telemetry;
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
    {"consonants","Automatic consonant excitation",&VocoderSettings::consonants,0,1,.01,""},
    {"consonant_threshold","Consonant high-frequency ratio",&VocoderSettings::consonant_threshold,.1,.8,.01,""},
    {"consonant_attack","Consonant attack",&VocoderSettings::consonant_attack,1,30,1," ms"},
    {"consonant_release","Consonant release",&VocoderSettings::consonant_release,5,200,1," ms"},
    {"noise","Carrier noise blend",&VocoderSettings::noise,0,1,.01,""},
    {"sensitivity","Envelope sensitivity",&VocoderSettings::sensitivity,.1,16,.1," ×"},
    {"wet","Wet / dry",&VocoderSettings::wet,0,1,.01,""},
    {"output_db","Wet output gain",&VocoderSettings::output_db,-24,12,.5," dB"}
};
void defaults(obs_data_t* d){
    VocoderSettings s;obs_data_set_default_int(d,"bands",s.bands);obs_data_set_default_int(d,"carrier",s.carrier);
    obs_data_set_default_int(d,"pitch_mode",s.pitch_mode);obs_data_set_default_int(d,"root",s.root);obs_data_set_default_int(d,"scale",s.scale);
    obs_data_set_default_int(d,"harmony_mode",s.harmony_mode);
    obs_data_set_default_int(d,"harmony1_steps",s.harmony1_steps);obs_data_set_default_int(d,"harmony2_steps",s.harmony2_steps);
    for(auto key:note_keys)obs_data_set_default_bool(d,key,true);
    for(auto& p:params)obs_data_set_default_double(d,p.key,s.*p.member);
}
void update(void* ptr,obs_data_t* d){
    auto& f=*static_cast<Source*>(ptr);obs_audio_info ai{};
    if(!obs_get_audio_info(&ai)||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    const auto channels=get_audio_channels(ai.speakers);if(!channels||channels>8)return;
    VocoderSettings s;
    s.bands=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"bands"),4,32));
    s.carrier=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"carrier"),0,3));
    s.pitch_mode=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"pitch_mode"),0,2));
    s.root=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"root"),0,11));
    s.scale=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"scale"),0,5));
    s.harmony_mode=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"harmony_mode"),0,1));
    s.harmony1_steps=int(std::clamp<int64_t>(obs_data_get_int(d,"harmony1_steps"),-14,14));
    s.harmony2_steps=int(std::clamp<int64_t>(obs_data_get_int(d,"harmony2_steps"),-14,14));
    s.note_mask=0;for(unsigned i=0;i<12;++i)if(obs_data_get_bool(d,note_keys[i]))s.note_mask|=1u<<i;
    for(auto& p:params)s.*p.member=float(obs_data_get_double(d,p.key));
    try{
        std::lock_guard lock(f.control);
        auto c=std::make_unique<Packet>(Packet{VocoderConfig::prepare(ai.samples_per_sec,s),channels});
        c->config.revision=++f.published;f.config.publish(std::move(c));
    }catch(...){blog(LOG_WARNING,"[HyperDSP Vocoder] Configuration preparation failed");}
}
bool read_pitch(Source* f,Vocoder::PitchStatus& out){
    if(!f||!obs_source_enabled(f->source))return false;
    return f->telemetry.visit([&](const PitchFrame& frame){
        const auto now=os_gettime_ns();
        if(now<frame.stamp||now-frame.stamp>250000000ULL)return false;
        out=frame.pitch;return true;
    });
}
void excitation_proc(void* p,calldata_t* d){
    auto* f=static_cast<Source*>(p);
    float mix=0;bool available=f&&obs_source_enabled(f->source)&&f->telemetry.visit([&](const PitchFrame& frame){
        const auto now=os_gettime_ns();
        if(!frame.stamp||now<frame.stamp||now-frame.stamp>250000000ULL)return false;
        mix=frame.consonant_mix;return true;
    });
    calldata_set_bool(d,"available",available);calldata_set_float(d,"consonant_mix",available?mix:0);
}
void pitch_proc(void* p,calldata_t* d){
    Vocoder::PitchStatus pitch;
    const bool available=read_pitch(static_cast<Source*>(p),pitch);
    calldata_set_bool(d,"available",available);
    calldata_set_bool(d,"voiced",available&&pitch.detected>0);
    calldata_set_bool(d,"pitched",available&&pitch.pitched);
    calldata_set_float(d,"detected_hz",available?pitch.detected:0);
    calldata_set_float(d,"target_hz",available?pitch.target:0);
    calldata_set_float(d,"carrier_hz",available?pitch.carrier:0);
}
std::string note_label(float hz,float tuning){
    if(hz<=0)return "unvoiced";
    const int n=int(std::round(69+12*std::log2(double(hz)/tuning)));
    char buf[64];std::snprintf(buf,sizeof(buf),"%s%d (%.1f Hz)",note_names[(n%12+12)%12],int(std::floor(n/12.))-1,double(hz));
    return buf;
}
std::string pitch_description(Source* f){
    Vocoder::PitchStatus pitch;
    if(!read_pitch(f,pitch))return "Pitch unavailable or stale — play audio and refresh.";
    if(!pitch.pitched)return "Noise carrier (unpitched).";
    return std::string(pitch.mode?"Detected: ":"Fixed mode: ")+(pitch.mode?note_label(pitch.detected,pitch.tuning):"no tracking")+
        " | Target: "+note_label(pitch.target,pitch.tuning)+" | Carrier before vibrato: "+note_label(pitch.carrier,pitch.tuning);
}
bool refresh_pitch(obs_properties_t* props,obs_property_t*,void* p){
    auto text=pitch_description(static_cast<Source*>(p));
    auto* status=props?obs_properties_get(props,"pitch_status"):nullptr;if(!status)return false;
    obs_property_set_description(status,text.c_str());return true;
}
void* create(obs_data_t* d,obs_source_t* source){
    try{
        auto f=std::make_unique<Source>();f->source=source;update(f.get(),d);
        proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_vocoder_pitch_v1(out bool available, out bool voiced, out bool pitched, out float detected_hz, out float target_hz, out float carrier_hz)",pitch_proc,f.get());
        proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_vocoder_excitation_v1(out bool available, out float consonant_mix)",excitation_proc,f.get());
        return f.release();
    }catch(...){return nullptr;}
}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Vocoder";}
#ifdef HYPERDSP_WITH_BUILDER
bool open_pitch(obs_properties_t*,obs_property_t*,void* ptr){
    if(auto* f=static_cast<Source*>(ptr))show_vocoder_pitch(f->source);
    return false;
}
#endif
bool mode_visibility(obs_properties_t* p,obs_property_t*,obs_data_t* d){
    const bool pitched=obs_data_get_int(d,"carrier")!=3;
    const auto mode=obs_data_get_int(d,"pitch_mode"),scale=obs_data_get_int(d,"scale");
    const bool steps=obs_data_get_int(d,"harmony_mode")==1,scaleUsed=pitched&&(mode==2||steps);
    auto show=[&](const char* key,bool visible){if(auto* v=obs_properties_get(p,key))obs_property_set_visible(v,visible);};
    for(auto key:{"pitch_mode","harmony_mode","harmony1_level","harmony2_level","vibrato_rate","vibrato_depth","pitch_status","refresh_pitch","open_pitch","noise"})show(key,pitched);
    show("pitch",pitched); // initial/fallback pitch also used by tracking modes
    show("glide",pitched&&mode!=0);show("correction",pitched&&mode==2);
    show("scale",scaleUsed);show("root",scaleUsed&&scale!=5);show("custom_notes",scaleUsed&&scale==5);
    show("tuning",scaleUsed);
    for(auto key:{"harmony1_steps","harmony2_steps"})show(key,pitched&&steps);
    for(auto key:{"harmony1_interval","harmony2_interval"})show(key,pitched&&!steps);
    return true;
}
obs_properties_t* properties(void* ptr){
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
    const char* scales[]={"Chromatic (all notes)","Major","Natural minor","Major pentatonic","Minor pentatonic","Custom notes (absolute)"};
    list("pitch_mode","Carrier pitch mode",modes,3);
    list("root","Key / root note",roots,12);
    list("scale","Allowed notes",scales,6);
    auto* custom=obs_properties_create();
    for(unsigned i=0;i<12;++i)obs_properties_add_bool(custom,note_keys[i],note_names[i]);
    obs_properties_add_group(p,"custom_notes","Custom notes (all off = chromatic)",OBS_GROUP_NORMAL,custom);
    auto description=pitch_description(static_cast<Source*>(ptr));
    auto* status=obs_properties_add_text(p,"pitch_status",description.c_str(),OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(status,true);
    obs_properties_add_button2(p,"refresh_pitch","Refresh current pitch",refresh_pitch,ptr);
#ifdef HYPERDSP_WITH_BUILDER
    if(ptr)obs_properties_add_button2(p,"open_pitch","Open live pitch keyboard",open_pitch,ptr);
#endif
    const char* harmony_modes[]={"Fixed semitone intervals","Follow selected scale (steps)"};
    list("harmony_mode","Harmony tuning",harmony_modes,2);
    obs_properties_add_int_slider(p,"harmony1_steps","Harmony 1 scale steps",-14,14,1);
    obs_properties_add_int_slider(p,"harmony2_steps","Harmony 2 scale steps",-14,14,1);
    obs_properties_add_int_slider(p,"bands","Number of bands",4,32,1);
    for(auto& spec:params){
        auto* prop=obs_properties_add_float_slider(p,spec.key,spec.label,spec.min,spec.max,spec.step);
        if(*spec.suffix)obs_property_float_set_suffix(prop,spec.suffix);
    }
    for(auto key:{"carrier","pitch_mode","scale","harmony_mode"})
        obs_property_set_modified_callback(obs_properties_get(p,key),mode_visibility);
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    if(!ptr||!audio)return audio;
    auto& f=*static_cast<Source*>(ptr);auto* c=f.config.consume();
    if(!c||!c->channels||c->channels>8||c->config.rate<8000||c->config.rate>192000)return audio;
    const auto channels=c->channels;
    if(c->config.revision!=f.applied){f.engine.apply(c->config);f.applied=c->config.revision;}
    std::array<float*,8> buffers{};
    for(unsigned j=0;j<channels;++j)buffers[j]=reinterpret_cast<float*>(audio->data[j]);
    f.engine.process(buffers.data(),channels,audio->frames);
    if(audio->frames)f.telemetry.publish({f.engine.pitch_status(),os_gettime_ns(),f.engine.consonant_mix()});
    return audio;
}
}
extern "C" {
obs_source_info vocoder_filter={
    .id="hyperdsp_vocoder_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
