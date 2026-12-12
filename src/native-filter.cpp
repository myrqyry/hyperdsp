#include "effect-library.hpp"
#include "framework/obs/parameter_properties.hpp"
#include "framework/obs/route_properties.hpp"
#include <obs-module.h>
#include "framework/dsp/native_filter.hpp"
#include "interop/external_inputs.hpp"
#include <array>
#include <memory>
#include "framework/obs/realtime_settings.hpp"
#include <string>
#include <initializer_list>
namespace {
using namespace hyperdsp;
struct NativeSource {
    RealtimeSettings<FilterSettings> parameters;
    NativeFilter filter;
    unsigned rate=0;uint64_t generation=0;
};
std::string extra_key(unsigned slot,const char* field){
    return "mod"+std::to_string(slot+1)+"_"+field;
}
FilterSettings read(obs_data_t* s){
    FilterSettings f;
    auto enumeration=[&](const char* key,int max,int fallback){
        const auto i=obs_data_get_int(s,key);return i>=0&&i<=max?int(i):fallback;
    };
    auto number=[&](const char* key){return float(obs_data_get_double(s,key));};
    f.mode=FilterMode(enumeration("mode",9,0));
    obs_parameters::read(s,f,native_parameters);
    f.alignment=FilterAlignment(enumeration("alignment",1,0));
    f.stages=unsigned(std::clamp(obs_data_get_int(s,"stages"),1LL,4LL));
    f.source=ModSource(enumeration("mod_source",music_source_last,0));f.target=ModTarget(enumeration("mod_target",4,0));
    f.shape=WaveShape(enumeration("wave_shape",formula_wave_shape,0));
    if(f.source==ModSource::Lfo&&f.shape==WaveShape::Formula)f.curve=compile_formula_curve(obs_data_get_string(s,"mod_formula"));
    f.hz=number("lfo_rate");f.depth=number("mod_depth");
    f.attack_ms=number("attack_ms");f.release_ms=number("release_ms");f.band_sensitivity=number("band_sensitivity");
    for(unsigned slot=1;slot<modulation_slots;++slot){
        auto key=[&](const char* field){return extra_key(slot,field);};
        f.extra_routes[slot-1]={enumeration(key("source").c_str(),music_source_last,0),enumeration(key("target").c_str(),4,0),
            enumeration(key("shape").c_str(),formula_wave_shape,0),number(key("rate").c_str()),number(key("depth").c_str()),
            number(key("attack").c_str()),number(key("release").c_str()),number(key("sensitivity").c_str())};
        auto& route=f.extra_routes[slot-1];
        if(route.source==1&&route.shape==formula_wave_shape)route.curve=compile_formula_curve(obs_data_get_string(s,key("formula").c_str()));
    }
    return f;
}
void defaults(obs_data_t* s){
    obs_data_set_default_int(s,"mode",1);obs_data_set_default_int(s,"stages",1);obs_data_set_default_int(s,"alignment",0);
    obs_parameters::defaults(s,FilterSettings{},native_parameters);
    obs_data_set_default_int(s,"mod_source",0);obs_data_set_default_int(s,"mod_target",0);
    obs_data_set_default_string(s,"mod_formula","sin(2*pi*p)");
    obs_data_set_default_int(s,"wave_shape",0);obs_data_set_default_double(s,"lfo_rate",1);
    obs_data_set_default_double(s,"mod_depth",0);obs_data_set_default_double(s,"attack_ms",10);
    obs_data_set_default_double(s,"release_ms",100);obs_data_set_default_double(s,"band_sensitivity",0);
    for(unsigned slot=1;slot<modulation_slots;++slot){
        auto key=[&](const char* field){return extra_key(slot,field);};
        for(auto field:{"source","target","shape"})obs_data_set_default_int(s,key(field).c_str(),0);
        obs_data_set_default_string(s,key("formula").c_str(),"sin(2*pi*p)");
        obs_data_set_default_double(s,key("rate").c_str(),1);
        obs_data_set_default_double(s,key("depth").c_str(),0);
        obs_data_set_default_double(s,key("attack").c_str(),10);
        obs_data_set_default_double(s,key("release").c_str(),100);
        obs_data_set_default_double(s,key("sensitivity").c_str(),0);
    }
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<NativeSource*>(ptr);if(!f)return;
    auto settings=read(s);
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    try{
        f->parameters.publish_with_routes(settings,s,ai.samples_per_sec,get_audio_channels(ai.speakers),
            [](ExternalInputs& external,obs_data_t* s,const FilterSettings& settings){
                for(unsigned slot=0;slot<modulation_slots;++slot){
                    const int source=slot?settings.extra_routes[slot-1].source:int(settings.source);
                    const char* channel_field=source==11?"audio_source":source>=7?"sight_channel":"sound_channel";
                    auto channel=slot?extra_key(slot,channel_field):channel_field;
                    auto category=slot?extra_key(slot,"sound_category"):"sound_category";
                    external.configure(slot,source,obs_data_get_string(s,channel.c_str()),obs_data_get_string(s,category.c_str()));
                }
            });
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Filter] Settings preparation failed: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t*){
    auto f=std::make_unique<NativeSource>();update(f.get(),s);return f.release();
}
void destroy(void* ptr){delete static_cast<NativeSource*>(ptr);}
const char* name(void*){return "HyperDSP Filter";}
bool visibility(obs_properties_t* p,obs_property_t*,obs_data_t* s){
    while(auto* parent=obs_properties_get_parent(p))p=parent;
    const auto mode=obs_data_get_int(s,"mode");
    const auto source=obs_data_get_int(s,"mod_source");
    auto show=[&](const char* k,bool yes){if(auto* prop=obs_properties_get(p,k))obs_property_set_visible(prop,yes);};
    const bool cascade=mode==1||mode==2;
    const bool butterworth=cascade&&obs_data_get_int(s,"alignment")==1;
    show("q",!butterworth&&((mode>=1&&mode<=5)||mode==9));
    show("alignment",cascade);
    show("stages",mode==1||mode==2);
    show("gain_db",mode>=5&&mode<=7);show("comb_depth",mode==8);
    show("frequency",mode!=0);
    show("mod_target",source!=0);show("mod_depth",source!=0);
    show("wave_shape",source==1);show("lfo_rate",source==1);
    obs_routes::formula_visibility(p,s,"mod_formula","mod_formula_status",source==1&&obs_data_get_int(s,"wave_shape")==formula_wave_shape);
    show("attack_ms",(source>=2&&source<=5)||(source>=11&&source<=music_source_last));show("release_ms",(source>=2&&source<=5)||(source>=11&&source<=music_source_last));show("band_sensitivity",source>=3&&source<=5);
    show("sound_channel",source==6);show("sound_category",source==6);
    show("sight_channel",source>=7&&source<=10);show("audio_source",source==11);
    if(source>=7&&source<=10)sight_channel_choices(obs_properties_get(p,"sight_channel"),obs_data_get_string(s,"sight_channel"),source);
    if(source==6)sound_channel_choices(obs_properties_get(p,"sound_channel"),obs_data_get_string(s,"sound_channel"));
    if(source==11)audio_source_choices(obs_properties_get(p,"audio_source"),obs_data_get_string(s,"audio_source"));
    obs_routes::update_flow(obs_properties_get(p,"flow"),source==11,
        obs_routes::selected_name(obs_properties_get(p,"audio_source"),obs_data_get_string(s,"audio_source")),
        obs_routes::selected_name(obs_properties_get(p,"mod_target"),obs_data_get_int(s,"mod_target")),obs_data_get_double(s,"mod_depth"));
    for(unsigned slot=1;slot<modulation_slots;++slot){
        auto key=[&](const char* field){return extra_key(slot,field);};
        const auto src=obs_data_get_int(s,key("source").c_str());
        show(key("target").c_str(),src!=0);show(key("depth").c_str(),src!=0);
        show(key("shape").c_str(),src==1);show(key("rate").c_str(),src==1);
        obs_routes::formula_visibility(p,s,key("formula"),key("formula_status"),src==1&&obs_data_get_int(s,key("shape").c_str())==formula_wave_shape);
        show(key("attack").c_str(),(src>=2&&src<=5)||(src>=11&&src<=music_source_last));show(key("release").c_str(),(src>=2&&src<=5)||(src>=11&&src<=music_source_last));
        show(key("sensitivity").c_str(),src>=3&&src<=5);
        show(key("sound_channel").c_str(),src==6);show(key("sound_category").c_str(),src==6);
        show(key("sight_channel").c_str(),src>=7&&src<=10);show(key("audio_source").c_str(),src==11);
        if(src==6)sound_channel_choices(obs_properties_get(p,key("sound_channel").c_str()),obs_data_get_string(s,key("sound_channel").c_str()));
        if(src>=7&&src<=10)sight_channel_choices(obs_properties_get(p,key("sight_channel").c_str()),obs_data_get_string(s,key("sight_channel").c_str()),src);
        if(src==11)audio_source_choices(obs_properties_get(p,key("audio_source").c_str()),obs_data_get_string(s,key("audio_source").c_str()));
        obs_routes::update_flow(obs_properties_get(p,key("flow").c_str()),src==11,
            obs_routes::selected_name(obs_properties_get(p,key("audio_source").c_str()),obs_data_get_string(s,key("audio_source").c_str())),
            obs_routes::selected_name(obs_properties_get(p,key("target").c_str()),obs_data_get_int(s,key("target").c_str())),obs_data_get_double(s,key("depth").c_str()));
    }
    return true;
}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    auto list=[&](const char* key,const char* label,std::initializer_list<const char*> names){
        auto* prop=obs_properties_add_list(p,key,label,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
        int i=0;for(auto n:names)obs_property_list_add_int(prop,n,i++);
        return prop;
    };
    auto slider=[&](const char* key,const char* label,double lo,double hi,double step,const char* suffix=nullptr){
        auto* prop=obs_properties_add_float_slider(p,key,label,lo,hi,step);
        if(suffix)obs_property_float_set_suffix(prop,suffix);
        return prop;
    };
    auto* mode=obs_properties_add_list(p,"mode","Filter type",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    hyperdsp::add_native_modes(mode,hyperdsp::filter_modes);
    auto* freq=obs_parameters::add(p,native_parameters[0]);
    obs_property_set_long_description(freq,"Cutoff or center frequency; in comb mode, spacing between notches. Limited to 45% of sample rate.");
    obs_parameters::add(p,native_parameters[1]);
    auto* stages=obs_properties_add_list(p,"stages","Slope",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(auto i:filter_stages){auto text=std::to_string(i*12)+" dB/oct";obs_property_list_add_int(stages,text.c_str(),i);}
    auto* alignment=list("alignment","Response",{"Resonant cascade","Butterworth (flat passband)"});
    obs_property_set_long_description(alignment,"Butterworth keeps the cutoff at -3.01 dB for every slope, with fixed per-stage Q. Resonant cascade uses the adjustable Q for each section.");
    obs_property_set_long_description(stages,"Choose slope in either alignment.");
    obs_property_set_modified_callback(alignment,visibility);
    obs_parameters::add(p,native_parameters[2]);
    obs_parameters::add(p,native_parameters[3]);
    obs_parameters::add(p,native_parameters[4]);
    obs_parameters::add(p,native_parameters[5]);
    obs_parameters::add(p,native_parameters[6]);
    auto* root=p;p=obs_properties_create();
    obs_properties_add_group(root,"modulation_routes","Modulation & sidechain routes",OBS_GROUP_NORMAL,p);
    auto* source=list("mod_source","Modulation source",{"Off","LFO","Input envelope","Bass energy (<250 Hz)","Mid energy (250–2500 Hz)","Treble energy (>2500 Hz)","Sound category / pitch","Sight motion energy","Sight hand X","Sight hand Y","Sight pinch closeness","Sidechain audio peak","Audience participation (Synapse)","Music · beat","Music · accent","Music · vocal phrase","Music · lyric emphasis","Music · chorus power","Music · breakdown relief","Music · transition fill","Music · silence tension"});
    list("mod_target","Modulation target",{"Cutoff","Resonance (Q)","EQ gain","Wet / dry","Output amplitude"});
    auto* waveform=list("wave_shape","Waveform",{"Sine","Triangle","Square","Saw","Custom formula"});
    obs_routes::add_formula(p,"mod_formula","mod_formula_status","Formula (p = phase)",visibility);
    obs_property_set_modified_callback(waveform,visibility);
    slider("lfo_rate","LFO rate",.05,20,.05," Hz");
    auto* depth=slider("mod_depth","Modulation depth",-1,1,.01);
    obs_property_set_long_description(depth,"At full depth: cutoff ±4 octaves, Q ±2 octaves (not in Butterworth), EQ gain ±12 dB, wet/dry ±1, or output amplitude ×(1 + modulation). Envelope is positive-only.");
    slider("attack_ms","Envelope attack",1,200,1," ms");
    slider("release_ms","Envelope release",10,2000,10," ms");
    slider("band_sensitivity","Band sensitivity",-24,24,.1," dB");
    auto* channel=obs_properties_add_list(p,"sound_channel","Sound signal",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(channel,"Choose Sound signal","");
    obs_properties_add_text(p,"sound_category","Sound metric (exact label)",OBS_TEXT_DEFAULT);
    obs_properties_add_list(p,"sight_channel","Sight input",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    auto* audio=obs_properties_add_list(p,"audio_source","Sidechain source",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(audio,"Choose audio source","");
    obs_routes::add_flow(p,"flow");
    for(auto* prop:{obs_properties_get(p,"mod_target"),depth,audio})obs_property_set_modified_callback(prop,visibility);
    for(unsigned slot=1;slot<modulation_slots;++slot){
        auto key=[&](const char* field){return extra_key(slot,field);};
        const auto prefix="Route "+std::to_string(slot+1)+" · ";
        auto* src=list(key("source").c_str(),(prefix+"Source").c_str(),{"Off","LFO","Input envelope","Bass energy","Mid energy","Treble energy","Sound category / pitch","Sight motion energy","Sight hand X","Sight hand Y","Sight pinch closeness","Sidechain audio peak","Audience participation (Synapse)","Music · beat","Music · accent","Music · vocal phrase","Music · lyric emphasis","Music · chorus power","Music · breakdown relief","Music · transition fill","Music · silence tension"});
        list(key("target").c_str(),(prefix+"Destination").c_str(),{"Cutoff","Resonance (Q)","EQ gain","Wet / dry","Output amplitude"});
        auto* wave=list(key("shape").c_str(),(prefix+"Waveform").c_str(),{"Sine","Triangle","Square","Saw","Custom formula"});
        obs_routes::add_formula(p,key("formula"),key("formula_status"),prefix+"Formula (p = phase)",visibility);
        obs_property_set_modified_callback(wave,visibility);
        slider(key("rate").c_str(),(prefix+"Rate").c_str(),.05,20,.05," Hz");
        slider(key("depth").c_str(),(prefix+"Depth").c_str(),-1,1,.01);
        slider(key("attack").c_str(),(prefix+"Attack").c_str(),1,200,1," ms");
        slider(key("release").c_str(),(prefix+"Release").c_str(),10,2000,10," ms");
        slider(key("sensitivity").c_str(),(prefix+"Sensitivity").c_str(),-24,24,.1," dB");
        auto* ch=obs_properties_add_list(p,key("sound_channel").c_str(),(prefix+"Sound signal").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
        obs_property_list_add_string(ch,"Choose Sound signal","");
        obs_properties_add_text(p,key("sound_category").c_str(),(prefix+"Sound metric (exact label)").c_str(),OBS_TEXT_DEFAULT);
        obs_properties_add_list(p,key("sight_channel").c_str(),(prefix+"Sight input").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
        auto* audio=obs_properties_add_list(p,key("audio_source").c_str(),(prefix+"Sidechain source").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
        obs_property_list_add_string(audio,"Choose audio source","");
        obs_routes::add_flow(p,key("flow"));
        for(auto* prop:{src,obs_properties_get(p,key("target").c_str()),obs_properties_get(p,key("depth").c_str()),audio})obs_property_set_modified_callback(prop,visibility);
    }
    obs_property_set_modified_callback(mode,visibility);
    obs_property_set_modified_callback(source,visibility);
    return root;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<NativeSource*>(ptr);
    if(!f||!audio)return audio;
    auto* state=f->parameters.consume();
    obs_audio_info ai{};
    if(!state||!obs_get_audio_info(&ai)||ai.samples_per_sec!=state->rate||state->rate<8000||state->rate>192000)return audio;
    const auto ch=get_audio_channels(ai.speakers);
    if(!ch||ch>MAX_AUDIO_CHANNELS||ch!=state->channels)return audio;
    if(state->generation!=f->generation){
        if(f->rate!=state->rate){f->rate=state->rate;f->filter.reset(f->rate,state->settings);}
        else f->filter.set(state->settings);
        f->generation=state->generation;
    }
    std::array<float*,MAX_AUDIO_CHANNELS> buffers{};
    for(unsigned i=0;i<ch;++i)buffers[i]=reinterpret_cast<float*>(audio->data[i]);
    f->filter.external_values(state->external.snapshot());
    f->filter.process(buffers.data(),ch,audio->frames);
    return audio;
}
}
extern "C" {
struct obs_source_info native_filter={
    .id="hyperdsp_native_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process,
};
}
