#pragma once
#include "effect-library.hpp"
#include "../third_party/clap/include/clap/ext/params.h"
#include "framework/dsp/parameter_schema.hpp"
namespace hyperdsp {
inline void number_parameter(obs_data_array_t* items,const char* key,const char* name,double min,double max,double step,double initial,const char* unit,bool bindable=true){
    auto* item=obs_data_create();obs_data_set_string(item,"key",key);obs_data_set_string(item,"name",name);
    obs_data_set_string(item,"type","number");obs_data_set_bool(item,"bindable",bindable);obs_data_set_string(item,"unit",unit);
    obs_data_set_double(item,"min",min);obs_data_set_double(item,"max",max);
    obs_data_set_double(item,"step",step);obs_data_set_double(item,"default",initial);
    obs_data_array_push_back(items,item);obs_data_release(item);
}
template<class S,size_t N> inline void parameter_list(obs_data_array_t* items,const S& settings,const hyperdsp::FloatParameter<S>(&spec)[N]){
    for(auto& p:spec)number_parameter(items,p.key,p.name,p.min,p.max,p.step,p.get(settings),p.unit);
}
template<size_t N> inline void choice_parameter(obs_data_array_t* items,const char* key,const char* name,unsigned initial,const unsigned(&values)[N]){
    auto* p=obs_data_create();obs_data_set_string(p,"key",key);obs_data_set_string(p,"name",name);
    obs_data_set_string(p,"type","choice");obs_data_set_int(p,"default",initial);
    auto* choices=obs_data_array_create();
    for(auto v:values){
        auto* c=obs_data_create();obs_data_set_int(c,"value",v);
        obs_data_array_push_back(choices,c);obs_data_release(c);
    }
    obs_data_set_array(p,"choices",choices);obs_data_array_release(choices);
    obs_data_array_push_back(items,p);obs_data_release(p);
}
inline void graph_metadata(obs_data_t* item,const hyperdsp::EffectEntry& e,unsigned rate){
    using namespace hyperdsp;
    const bool supported=e.format=="native"||e.format=="ladspa"||e.format=="clap"||e.format=="lv2"||e.format=="faust"||e.format=="csound";
    obs_data_set_bool(item,"latency_known",e.format=="native");
    obs_data_set_bool(item,"graph_supported",supported);
    if(!supported)return;
    auto* params=obs_data_array_create();
    auto labeled=[&](const char* key,const char* name,unsigned initial,const auto& labels){
        auto* p=obs_data_create();obs_data_set_string(p,"key",key);obs_data_set_string(p,"name",name);
        obs_data_set_string(p,"type","choice");obs_data_set_int(p,"default",initial);
        auto* choices=obs_data_array_create();
        for(unsigned i=0;i<std::size(labels);++i){
            auto* c=obs_data_create();obs_data_set_int(c,"value",i);obs_data_set_string(c,"label",labels[i]);
            obs_data_array_push_back(choices,c);obs_data_release(c);
        }
        obs_data_set_array(p,"choices",choices);obs_data_array_release(choices);
        obs_data_array_push_back(params,p);obs_data_release(p);
    };
    if(e.format=="clap"){
        for(auto& p:e.clap_parameters){
            if(p.flags&(CLAP_PARAM_IS_HIDDEN|CLAP_PARAM_IS_READONLY))continue;
            const auto k="param_"+std::to_string(p.id);
            const bool stepped=p.flags&CLAP_PARAM_IS_STEPPED;
            number_parameter(params,k.c_str(),p.name.c_str(),p.min,p.max,stepped?1:std::max(.000001,(p.max-p.min)/1000),p.initial,"",
                             !stepped&&(p.flags&CLAP_PARAM_IS_AUTOMATABLE));
        }
    }else if(e.format=="lv2"){
        obs_data_set_bool(item,"state_interface",e.lv2_state_interface);
        for(auto& p:e.lv2_parameters){
            auto label=p.name+(p.cv?" (CV)":"");
            if(!p.choices.empty()){
                auto* item=obs_data_create();
                obs_data_set_string(item,"key",p.key.c_str());obs_data_set_string(item,"name",label.c_str());
                obs_data_set_string(item,"type","choice");obs_data_set_double(item,"default",p.initial);
                auto* choices=obs_data_array_create();
                for(auto& [value,label]:p.choices){
                    auto* c=obs_data_create();obs_data_set_double(c,"value",value);obs_data_set_string(c,"label",label.c_str());
                    obs_data_array_push_back(choices,c);obs_data_release(c);
                }
                obs_data_set_array(item,"choices",choices);obs_data_array_release(choices);
                obs_data_array_push_back(params,item);obs_data_release(item);
            }else{
                number_parameter(params,p.key.c_str(),label.c_str(),p.min,p.max,p.stepped?1:std::max(.000001,(p.max-p.min)/1000),p.initial,"",!p.stepped);
                if(p.sample_scaled){
                    auto* item=obs_data_array_item(params,obs_data_array_count(params)-1);
                    obs_data_set_double(item,"display_scale",rate);
                    obs_data_set_string(item,"unit"," (scaled)");
                    obs_data_release(item);
                }
            }
        }
    }else if(e.format=="ladspa"){
        obs_data_set_bool(item,"controls_complete",e.controls_complete);
        number_parameter(params,"mix","Wet / dry",0,1,.01,1,"");
        number_parameter(params,"input_db","Input gain",-24,24,.1,0," dB");
        number_parameter(params,"output_db","Output gain",-24,24,.1,0," dB");
        for(auto& h:e.controls){
            const auto c=control_from_hint(h.port,h.name,h.hint,rate);
            auto initial=c.integer||c.toggle?std::clamp(std::round(c.initial),c.min,c.max):c.initial;
            auto k=key(c.port);
            if(c.toggle){const unsigned choices[]={0,1};choice_parameter(params,k.c_str(),c.name.c_str(),unsigned(initial),choices);}
            else number_parameter(params,k.c_str(),c.name.c_str(),c.min,c.max,c.integer?1:.001,initial,"",!c.integer);
        }
    }else if(e.source=="hyperdsp_neural_filter"){
        parameter_list(params,NeuralSettings{},neural_parameters);
        if(rate!=48000)obs_data_set_bool(item,"compatible",false);
    }else if(e.source=="hyperdsp_amp_filter"){
        parameter_list(params,AmpSettings{},amp_parameters);
    }else if(e.source=="hyperdsp_pedal_filter"){
        parameter_list(params,PedalSettings{},pedal_parameters);
    }else if(e.source=="hyperdsp_color_filter"){
        parameter_list(params,ColorSettings{},color_parameters);
        choice_parameter(params,"oversample","Oversampling",1,oversampling_choices);
    }else if(e.source=="hyperdsp_spectral_filter"){
        parameter_list(params,SpectralSettings{},spectral_parameters);
    }else if(e.source=="hyperdsp_mic_filter"){
        parameter_list(params,MicSettings{},mic_parameters);
    }else if(e.source=="hyperdsp_native_filter"){
        parameter_list(params,FilterSettings{},native_parameters);
        choice_parameter(params,"stages","Slope",1,filter_stages);
        choice_parameter(params,"alignment","Response",0,alignment_choices);
    }else if(e.source=="hyperdsp_dynamics_filter"){
        parameter_list(params,DynamicsSettings{},dynamics_parameters);
    }else if(e.source=="hyperdsp_dynamic_eq_filter"){
        parameter_list(params,DynamicEqSettings{},dynamic_eq_parameters);
    }else if(e.source=="hyperdsp_transient_filter"){
        if(e.mode==2){
            BandTransientSettings settings;
            for(auto& p:band_transient_crossovers)number_parameter(params,p.key,p.name,p.min,p.max,p.step,p.get(settings),p.unit,false);
            parameter_list(params,settings,band_transient_parameters);
        }else parameter_list(params,TransientSettings{},transient_parameters);
    }else if(e.source=="hyperdsp_stereo_filter"){
        parameter_list(params,StereoSettings{},stereo_parameters);
    }else if(e.source=="hyperdsp_multiband_filter"){
        MultibandSettings settings;
        for(auto& p:multiband_crossovers)number_parameter(params,p.key,p.name,p.min,p.max,p.step,p.get(settings),p.unit,false);
        parameter_list(params,settings,multiband_parameters);
    }else if(e.source=="hyperdsp_time_filter"){
        TimeSettings settings;
        if(e.mode==1||e.mode==2||e.mode==7){
            labeled("tempo_division","Delay timing",0,time_tempo_labels);
            if(e.mode!=7)labeled("retime_mode","Delay changes",0,time_retime_labels);
        }
        for(auto& p:time_parameters){
            const auto key=std::string_view(p.key);
            if(e.mode==7&&key!="delay_ms"&&!key.starts_with("repeat_")&&key!="input_db"&&key!="mix"&&key!="output_db")continue;
            if(e.mode!=7&&key.starts_with("repeat_"))continue;
            if(e.mode==6&&key!="pitch"&&key!="pitch_window_ms"&&key!="input_db"&&key!="mix"&&key!="output_db")continue;
            if(e.mode!=6&&(key=="pitch"||key=="pitch_window_ms"))continue;
            if(key=="delay_ms"&&e.mode>=3&&e.mode<=5)
                number_parameter(params,p.key,p.name,.1,short_delay_max(e.mode),.1,short_delay_default(e.mode),p.unit);
            else number_parameter(params,p.key,p.name,p.min,p.max,p.step,p.get(settings),p.unit);
        }
    }else if(e.source=="hyperdsp_space_filter"){
        parameter_list(params,SpaceSettings{},space_parameters);
        choice_parameter(params,"stages","All-pass stages",6,space_stages);
    }else if(e.source=="hyperdsp_formant_filter"){
        parameter_list(params,FormantSettings{},formant_parameters);
        choice_parameter(params,"from","From vowel",0,vowel_choices);
        choice_parameter(params,"to","To vowel",2,vowel_choices);
    }else if(e.source=="hyperdsp_vocoder_filter"){
        static constexpr const char* carrier_labels[]={"Saw — classic robot","Pulse — hollow","Triangle — soft","Noise — whisper"};
        static constexpr const char* pitch_mode_labels[]={"Fixed carrier note","Follow voice pitch","Snap voice pitch to scale"};
        VocoderSettings settings;
        number_parameter(params,"bands","Number of bands",4,32,1,settings.bands,"",false);
        labeled("carrier","Carrier sound",settings.carrier,carrier_labels);
        labeled("pitch_mode","Carrier pitch mode",settings.pitch_mode,pitch_mode_labels);
        parameter_list(params,settings,vocoder_parameters);
#ifdef HYPERDSP_RETRO_SPACE_GRAPH
    }else if(e.source=="hyperdsp_retro_space_filter"){
        static constexpr const char* character_labels[]={"Room 1","Room 2","Room 3","Hall 1","Hall 2","Plate","Delay","Panning delay"};
        labeled("character","Reverb character",4,character_labels);
        number_parameter(params,"reverb_time","Reverb time",0,127,1,64,"",false);
        number_parameter(params,"reverb_feedback","Delay feedback",0,127,1,0,"",false);
        number_parameter(params,"reverb_level","Reverb level",0,127,1,64,"",false);
        number_parameter(params,"reverb_lpf","Reverb pre-LPF",0,4,1,0,"",false);
        number_parameter(params,"chorus_rate","Chorus rate",0,127,1,3,"",false);
        number_parameter(params,"chorus_depth","Chorus depth",0,127,1,19,"",false);
        number_parameter(params,"chorus_delay","Chorus delay",0,127,1,80,"",false);
        number_parameter(params,"chorus_feedback","Chorus feedback",0,127,1,8,"",false);
        number_parameter(params,"chorus_level","Chorus level",0,127,1,64,"",false);
        number_parameter(params,"chorus_lpf","Chorus pre-LPF",0,4,1,0,"",false);
        number_parameter(params,"chorus_to_reverb","Chorus to reverb",0,127,1,0,"",false);
        number_parameter(params,"reverb_send","Reverb input send",0,1,.01,1,"",true);
        number_parameter(params,"chorus_send","Chorus input send",0,1,.01,0,"",true);
        number_parameter(params,"mix","Wet / dry",0,1,.01,.35,"",true);
        number_parameter(params,"input_db","Input gain",-24,24,.1,0," dB",true);
        number_parameter(params,"output_db","Output gain",-24,24,.1,0," dB",true);
#endif
#ifdef HYPERDSP_CONVOLUTION_GRAPH
    }else if(e.source=="hyperdsp_convolution_filter"){
        number_parameter(params,"decay_ms","Decay",20,3000,1,250," ms",false);
        number_parameter(params,"predelay_ms","Pre-delay",0,200,1,0," ms",false);
        number_parameter(params,"damping","Damping",0,1,.01,.5,"",false);
        parameter_list(params,ConvolutionGraphSettings{},convolution_parameters);
#endif
#ifdef HYPERDSP_FAUST_GRAPH
    }else if(e.format=="faust"){
        // Faust script controls are discovered on Apply/Validate.
#endif
#ifdef HYPERDSP_CSOUND_GRAPH
    }else if(e.format=="csound"){
        // Csound script controls are discovered on Apply/Validate.
#endif
    }
    obs_data_set_array(item,"parameters",params);obs_data_array_release(params);
}
}
