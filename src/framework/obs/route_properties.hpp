#pragma once
#include "framework/dsp/modulation_matrix.hpp"
#include "interop/external_inputs.hpp"
#include <obs-module.h>
#include <string>
#include <string_view>
#include <initializer_list>
namespace hyperdsp::obs_routes {
inline std::string key(unsigned i,const char* field){return "route"+std::to_string(i+1)+"_"+field;}
inline void defaults(obs_data_t* s){
    for(unsigned i=0;i<modulation_slots;++i){
        for(auto f:{"source","target","shape"})obs_data_set_default_int(s,key(i,f).c_str(),0);
        for(auto f:{"amount","sensitivity"})obs_data_set_default_double(s,key(i,f).c_str(),0);
        obs_data_set_default_double(s,key(i,"rate").c_str(),1);
        obs_data_set_default_double(s,key(i,"attack").c_str(),10);
        obs_data_set_default_double(s,key(i,"release").c_str(),100);
        obs_data_set_default_string(s,key(i,"formula").c_str(),"sin(2*pi*p)");
    }
}
inline RouteConfig read(obs_data_t* s,unsigned i,int max_target){
    auto integer=[&](const char* f,int max){auto v=obs_data_get_int(s,key(i,f).c_str());return v>=0&&v<=max?int(v):0;};
    auto number=[&](const char* f){return obs_data_get_double(s,key(i,f).c_str());};
    RouteConfig c{integer("source",music_source_last),integer("target",max_target),integer("shape",formula_wave_shape),number("rate"),number("amount"),number("attack"),number("release"),number("sensitivity")};
    if(c.source==1&&c.shape==formula_wave_shape)
        c.curve=compile_formula_curve(obs_data_get_string(s,key(i,"formula").c_str()));
    return c;
}
inline void connect(ExternalInputs& external,obs_data_t* s,unsigned i,int source){
    external.configure(i,source,obs_data_get_string(s,key(i,source==11?"audio_source":source>=7?"sight_channel":"sound_channel").c_str()),
        obs_data_get_string(s,key(i,"sound_category").c_str()));
}
// The native OBS properties view renders an empty OBS_TEXT_INFO setting
// using its description. Keep this derived from current route settings.
inline std::string selected_name(obs_property_t* p,long long value){
    if(p)for(size_t n=0;n<obs_property_list_item_count(p);++n)
        if(obs_property_list_item_int(p,n)==value)return obs_property_list_item_name(p,n);
    return "Unavailable destination";
}
inline std::string selected_name(obs_property_t* p,const char* value){
    if(!value||!*value)return "Choose controlling audio";
    if(p)for(size_t n=0;n<obs_property_list_item_count(p);++n){
        auto* id=obs_property_list_item_string(p,n);
        if(id&&std::string_view(id)==value)return obs_property_list_item_name(p,n);
    }
    return "Unavailable saved audio source";
}
inline void add_flow(obs_properties_t* p,const std::string& key){
    auto* flow=obs_properties_add_text(p,key.c_str(),"Choose controlling audio → effect parameter",OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(flow,true);
}
inline void update_flow(obs_property_t* flow,bool active,const std::string& from,const std::string& to,double amount){
    if(!flow)return;
    obs_property_set_visible(flow,active);
    if(!active)return;
    auto text=from+" → "+to+"\n";
    if(!std::isfinite(amount)||amount==0)text+="No change (amount is zero).";
    else text+=amount<0?"Louder controlling audio decreases this parameter.":"Louder controlling audio increases this parameter.";
    // OBS QLabel auto-detects HTML. Names are user data, not markup.
    for(char& c:text)if(c=='<'||c=='>')c=' ';
    obs_property_set_description(flow,text.c_str());
}
inline void formula_visibility(obs_properties_t* p,obs_data_t* s,const std::string& field,const std::string& status_key,bool custom){
    auto* formula=obs_properties_get(p,field.c_str());
    auto* status=obs_properties_get(p,status_key.c_str());
    if(formula)obs_property_set_visible(formula,custom);
    if(status){
        obs_property_set_visible(status,custom);
        if(custom){
            const auto curve=compile_formula_curve(obs_data_get_string(s,field.c_str()));
            obs_property_set_description(status,curve.valid?"Formula ready · 256-point periodic curve":"Invalid formula or non-finite samples · this route is disabled");
        }
    }
}
inline void add_formula(obs_properties_t* p,const std::string& field,const std::string& status_key,const std::string& title,obs_property_modified_t callback){
    auto* formula=obs_properties_add_text(p,field.c_str(),title.c_str(),OBS_TEXT_DEFAULT);
    obs_property_set_long_description(formula,"One cycle: p is 0–1, pi is available. Try sin(2*pi*p), 1-4*abs(p-0.5), or sin(2*pi*p)^3. Values clamp to -1…1. Maximum 256 characters; sampled into 256 points, with a smoothed periodic seam. Invalid formula disables this route. No parser runs on the audio thread.");
    auto* status=obs_properties_add_text(p,status_key.c_str(),"Formula ready",OBS_TEXT_INFO);
    obs_property_set_visible(formula,false);obs_property_set_visible(status,false);
    obs_property_set_modified_callback(formula,callback);
}
inline bool visibility(obs_properties_t* p,obs_property_t*,obs_data_t* s){
    while(auto* parent=obs_properties_get_parent(p))p=parent;
    for(unsigned i=0;i<modulation_slots;++i){
        auto k=[&](const char* f){return key(i,f);};
        auto src=obs_data_get_int(s,k("source").c_str());
        auto show=[&](const char* f,bool v){if(auto* prop=obs_properties_get(p,k(f).c_str()))obs_property_set_visible(prop,v);};
        show("target",src!=0);show("amount",src!=0);
        show("shape",src==1);show("rate",src==1);
        const bool custom=src==1&&obs_data_get_int(s,k("shape").c_str())==formula_wave_shape;
        formula_visibility(p,s,k("formula"),k("formula_status"),custom);
        show("attack",(src>=2&&src<=5)||(src>=11&&src<=music_source_last));show("release",(src>=2&&src<=5)||(src>=11&&src<=music_source_last));show("sensitivity",src>=3&&src<=5);
        show("sound_channel",src==6);show("sound_category",src==6);show("sight_channel",src>=7&&src<=10);show("audio_source",src==11);
        if(src==6)sound_channel_choices(obs_properties_get(p,k("sound_channel").c_str()),obs_data_get_string(s,k("sound_channel").c_str()));
        if(src==11)audio_source_choices(obs_properties_get(p,k("audio_source").c_str()),obs_data_get_string(s,k("audio_source").c_str()));
        if(src>=7&&src<=10)sight_channel_choices(obs_properties_get(p,k("sight_channel").c_str()),obs_data_get_string(s,k("sight_channel").c_str()),int(src));
        update_flow(obs_properties_get(p,k("flow").c_str()),src==11,
            selected_name(obs_properties_get(p,k("audio_source").c_str()),obs_data_get_string(s,k("audio_source").c_str())),
            selected_name(obs_properties_get(p,k("target").c_str()),obs_data_get_int(s,k("target").c_str())),
            obs_data_get_double(s,k("amount").c_str()));
    }
    return true;
}
inline void add(obs_properties_t* root,std::initializer_list<const char*> targets,const char* amount_description){
    auto* p=obs_properties_create();
    obs_properties_add_group(root,"modulation_routes","Modulation & sidechain routes",OBS_GROUP_NORMAL,p);
    for(unsigned i=0;i<modulation_slots;++i){
        auto k=[&](const char* f){return key(i,f);};
        auto prefix="Route "+std::to_string(i+1)+" · ";
        auto list=[&](const char* f,const char* title,std::initializer_list<const char*> values){
            auto* prop=obs_properties_add_list(p,k(f).c_str(),(prefix+title).c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
            int n=0;for(auto value:values)obs_property_list_add_int(prop,value,n++);return prop;
        };
        auto slider=[&](const char* f,const char* title,double lo,double hi,double step){
            return obs_properties_add_float_slider(p,k(f).c_str(),(prefix+title).c_str(),lo,hi,step);
        };
        auto* source=list("source","Source",{"Off","LFO","Input envelope","Bass energy","Mid energy","Treble energy",
            "Sound category / pitch","Sight motion energy","Sight hand X","Sight hand Y","Sight pinch closeness","Sidechain audio peak","Audience participation (Synapse)","Music · beat","Music · accent","Music · vocal phrase","Music · lyric emphasis","Music · chorus power","Music · breakdown relief","Music · transition fill","Music · silence tension"});
        auto* target=list("target","Destination",targets);
        auto* amount=obs_properties_add_float(p,k("amount").c_str(),(prefix+"Amount").c_str(),-10000,10000,.01);
        obs_property_set_long_description(amount,amount_description);
        auto* shape=list("shape","Waveform",{"Sine","Triangle","Square","Saw","Custom formula"});
        add_formula(p,k("formula"),k("formula_status"),prefix+"Formula (p = phase)",visibility);
        obs_property_set_modified_callback(shape,visibility);
        slider("rate","Rate (Hz)",.05,20,.05);
        auto* attack=slider("attack","Detector attack (ms)",1,200,1);
        auto* release=slider("release","Detector release (ms)",10,2000,10);
        obs_property_set_long_description(attack,"Sidechain/audience/music: time to ramp to a higher signal. Input envelope/bands: detector time constant.");
        obs_property_set_long_description(release,"Sidechain/audience/music: time to ramp to a lower signal. Input envelope/bands: detector time constant.");
        slider("sensitivity","Band sensitivity (dB)",-24,24,.1);
        auto* sound=obs_properties_add_list(p,k("sound_channel").c_str(),(prefix+"Sound signal").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
        obs_property_list_add_string(sound,"Choose Sound signal","");
        obs_properties_add_text(p,k("sound_category").c_str(),(prefix+"Sound metric (exact label)").c_str(),OBS_TEXT_DEFAULT);
        auto* sight=obs_properties_add_list(p,k("sight_channel").c_str(),(prefix+"Sight input").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
        obs_property_list_add_string(sight,"Choose Sight input","");
        auto* audio=obs_properties_add_list(p,k("audio_source").c_str(),(prefix+"Sidechain source").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
        obs_property_list_add_string(audio,"Choose audio source","");
        obs_property_set_long_description(audio,"Post-filter audio peak, before source volume. Muted or stale audio contributes zero.");
        add_flow(p,k("flow"));
        for(auto* prop:{source,target,amount,audio})obs_property_set_modified_callback(prop,visibility);
    }
}
}
