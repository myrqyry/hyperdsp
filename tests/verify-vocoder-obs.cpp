#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <callback/proc.h>
#include <callback/calldata.h>
#include <thread>
#include <chrono>
#include <string>
static const char* name(void*){return "Vocoder test input";}
static void* create(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
static void destroy(void*){}
struct Stats{double energy=0,difference=0,right=0,a220=0,b220=0,a200=0,b200=0;unsigned frames=0,invalid=0;};
static void capture(void* p,obs_source_t*,const audio_data* audio,bool){
    auto& s=*static_cast<Stats*>(p);
    auto* l=reinterpret_cast<const float*>(audio->data[0]);auto* r=reinterpret_cast<const float*>(audio->data[1]);
    if(!l||!r)return;
    for(unsigned i=0;i<audio->frames;++i){
        const double expected=.4*std::sin(2*std::numbers::pi*500*(s.frames+i)/48000.);
        s.energy+=l[i]*l[i];s.difference+=std::abs(l[i]-expected);s.right+=r[i]*r[i];
        s.invalid+=!std::isfinite(l[i])||!std::isfinite(r[i]);
        if(s.frames+i>=24000){
            double phase=2*std::numbers::pi*(s.frames+i)/48000.;
            s.a220+=l[i]*std::cos(220*phase);s.b220+=l[i]*std::sin(220*phase);
            s.a200+=l[i]*std::cos(200*phase);s.b200+=l[i]*std::sin(200*phase);
        }
    }
    s.frames+=audio->frames;
}
int main(int argc,char** argv){
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    if(!(obs_get_source_output_flags("hyperdsp_vocoder_filter")&OBS_SOURCE_AUDIO)){std::puts("VOCODER_MISSING");obs_shutdown();return 5;}
    obs_source_info info{};info.id="vocoder_test_input";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_AUDIO;
    info.get_name=name;info.create=create;info.destroy=destroy;obs_register_source(&info);
    auto* source=obs_source_create(info.id,"Voice",nullptr,nullptr);
    auto* data=obs_data_create();obs_data_set_double(data,"pitch",100);obs_data_set_double(data,"noise",0);
    auto* filter=obs_source_create("hyperdsp_vocoder_filter","Vocoder",data,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool ok=props;
    for(auto key:{"bands","low","high","width","shift","attack","release","carrier","pitch","noise","sensitivity","wet","output_db","pitch_mode","root","scale","tuning","glide","correction","harmony1_interval","harmony2_interval","harmony1_level","harmony2_level","vibrato_rate","vibrato_depth","harmony_mode","harmony1_steps","harmony2_steps","consonants","consonant_threshold","consonant_attack","consonant_release"})
        ok=ok&&obs_properties_get(props,key);
    auto* defaults=obs_get_source_defaults("hyperdsp_vocoder_filter");
    auto visible=[&](const char* key){auto* prop=obs_properties_get(props,key);return prop&&obs_property_visible(prop);};
    obs_properties_apply_settings(props,defaults);
    ok=ok&&!visible("root")&&!visible("custom_notes")&&visible("pitch")&&!visible("harmony1_steps");
    obs_data_set_int(defaults,"harmony_mode",1);obs_properties_apply_settings(props,defaults);
    ok=ok&&visible("root")&&visible("harmony1_steps")&&!visible("harmony1_interval");
    obs_data_set_int(defaults,"pitch_mode",2);obs_data_set_int(defaults,"scale",5);obs_properties_apply_settings(props,defaults);
    ok=ok&&visible("custom_notes")&&!visible("root")&&visible("correction");
    obs_data_set_int(defaults,"carrier",3);obs_properties_apply_settings(props,defaults);
    ok=ok&&!visible("pitch_mode")&&!visible("custom_notes")&&!visible("harmony1_level");
    obs_data_release(defaults);
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](bool signal,double hz=500.){
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        std::array<float,480> l{},r{};
        auto start=os_gettime_ns();
        for(unsigned k=0;k<100;++k){
            for(unsigned i=0;i<480;++i)l[i]=signal?.4f*std::sin(2*std::numbers::pi*hz*(k*480+i)/48000.):0;
            obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
            a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;a.timestamp=start+k*10000000ULL;
            obs_source_output_audio(source,&a);
        }
        obs_source_remove_audio_capture_callback(source,capture,&stats);return stats;
    };
    auto wet=measure(true);
    obs_data_set_double(data,"wet",0);obs_source_update(filter,data);measure(true);auto dry=measure(true);
    ok=ok&&wet.frames==48000&&wet.energy>1&&wet.difference>100&&wet.invalid==0&&wet.right<1e-8&&dry.frames==48000&&dry.difference<.05;
    obs_data_set_double(data,"wet",1);obs_data_set_int(data,"pitch_mode",2);
    obs_data_set_double(data,"glide",0);obs_source_update(filter,data);
    auto tuned=measure(true,224);
    const double snapped=std::hypot(tuned.a220,tuned.b220),fixed=std::hypot(tuned.a200,tuned.b200);
    ok=ok&&tuned.frames==48000&&tuned.invalid==0&&snapped>5*fixed&&snapped>10;
    auto pitch_status=[&](bool available,float expected){
        calldata_t d;calldata_init(&d);
        bool called=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_vocoder_pitch_v1",&d);
        bool valid=called&&calldata_bool(&d,"available")==available;
        if(available)valid=valid&&calldata_bool(&d,"voiced")&&std::abs(calldata_float(&d,"target_hz")-expected)<.2;
        calldata_free(&d);return valid;
    };
    bool diagnostic=pitch_status(true,220);
    obs_data_set_int(data,"scale",5);
    const char* keys[]={"note_c","note_cs","note_d","note_ds","note_e","note_f","note_fs","note_g","note_gs","note_a","note_as","note_b"};
    props=obs_source_properties(filter);
    for(unsigned j=0;j<12;++j){
        diagnostic=diagnostic&&obs_properties_get(props,keys[j]);
        obs_data_set_bool(data,keys[j],j==9);
    }
    diagnostic=diagnostic&&obs_properties_get(props,"refresh_pitch");obs_properties_destroy(props);
    obs_source_update(filter,data);measure(true,235);
    diagnostic=diagnostic&&pitch_status(true,220);
    props=obs_source_properties(filter);
    if(auto* b=obs_properties_get(props,"refresh_pitch")){
        obs_property_set_description(obs_properties_get(props,"pitch_status"),"stale");
        obs_property_button_clicked(b,nullptr);
        diagnostic=diagnostic&&std::string(obs_property_description(obs_properties_get(props,"pitch_status"))).find("A3")!=std::string::npos;
    }else diagnostic=false;
    obs_properties_destroy(props);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    diagnostic=diagnostic&&pitch_status(false,0);
    ok=ok&&diagnostic;
    std::printf("VOCODER_PITCH_DIAGNOSTIC pass=%d\n",diagnostic);
    obs_data_set_int(data,"pitch_mode",0);obs_data_set_double(data,"pitch",200);
    obs_data_set_double(data,"consonants",1);obs_source_update(filter,data);
    measure(true,5000);
    auto excitation=[&](){
        calldata_t d;calldata_init(&d);
        bool called=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_vocoder_excitation_v1",&d);
        double amount=called&&calldata_bool(&d,"available")?calldata_float(&d,"consonant_mix"):-1;
        calldata_free(&d);return amount;
    };
    double hiss=excitation();
    measure(true,200);double vowel=excitation();
    measure(false);double silent=excitation();
    bool consonants=hiss>.7&&vowel<.05&&silent<.05;
    ok=ok&&consonants;
    std::printf("VOCODER_OBS_CONSONANTS high=%g vowel=%g silence=%g pass=%d\n",hiss,vowel,silent,consonants);
    std::printf("VOCODER_OBS_TUNING snapped=%g fixed=%g\n",snapped,fixed);
    std::printf("VOCODER_OBS wet_energy=%g difference=%g right=%g dry_diff=%g frames=%u pass=%d\n",wet.energy,wet.difference,wet.right,dry.difference,wet.frames,ok);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(data);obs_wait_for_destroy_queue();obs_shutdown();return ok?0:1;
}
