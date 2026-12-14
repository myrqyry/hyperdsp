#include <obs.h>
#include <obs-module.h>
#include <callback/calldata.h>
#include <atomic>
#include <cmath>
#include <chrono>
#include <thread>
#include <cstdio>
#include <string>
#ifdef HYPERDSP_VERIFY_BASS_ALSA
#include <alsa/asoundlib.h>
#endif
using namespace std::chrono_literals;
struct Capture{
    std::atomic<unsigned> frames{0},invalid{0};std::atomic<double> energy{0};
    static void callback(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);double sum=0;
        for(unsigned ch=0;ch<2;++ch){auto* x=reinterpret_cast<const float*>(a->data[ch]);if(!x)continue;for(unsigned i=0;i<a->frames;++i){if(!std::isfinite(x[i]))++c.invalid;else sum+=x[i]*x[i];}}
        c.energy.fetch_add(sum);c.frames.fetch_add(a->frames);
    }
};
int main(int argc,char**argv){
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 1;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    auto* s=obs_data_create();obs_data_set_double(s,"gain",.6);
    auto* source=obs_source_create("hyperdsp_midi_instrument","Bass Finger test",s,nullptr);if(!source)return 4;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    auto* proc=obs_source_get_proc_handler(source);
    auto* props=obs_source_properties(source);auto* engines=props?obs_properties_get(props,"engine"):nullptr;
    // Keep the platform-specific selector contract in sync with Chip Lab:
    // SoundFont, 36 chips, Bass Finger, Impulse exciter, and the Linux-only CLAP entry.
    auto* actual=obs_source_get_settings(source);
    bool ok=obs_data_get_int(actual,"engine")==1000&&engines&&obs_property_list_item_int(engines,0)==1000&&obs_property_list_item_count(engines)==39
#ifdef __linux__
        +1
#endif
        &&obs_properties_get(props,"chip_preset");if(props)obs_properties_destroy(props);obs_data_release(actual);
    auto midi=[&](int st,int a,int b){calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",st);calldata_set_int(&d,"data1",a);calldata_set_int(&d,"data2",b);bool result=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto action=[&](const char* id){calldata_t d;calldata_init(&d);calldata_set_string(&d,"id",id);bool result=proc_handler_call(proc,"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto measure=[&](unsigned ms){Capture c;obs_source_add_audio_capture_callback(source,Capture::callback,&c);std::this_thread::sleep_for(std::chrono::milliseconds(ms));obs_source_remove_audio_capture_callback(source,Capture::callback,&c);if(c.invalid||c.frames==0)ok=false;return std::sqrt(c.energy.load()/std::max(1u,2*c.frames.load()));};
    obs_data_set_int(s,"engine",1000);
    props=obs_source_properties(source);obs_properties_apply_settings(props,s);
    auto* presets=obs_properties_get(props,"bass_preset");
    auto* tone=obs_properties_get(props,"bass_tone");auto* chip=obs_properties_get(props,"chip_preset");
    auto* mono=obs_properties_get(props,"chip_mono");
    ok=ok&&mono&&!obs_property_visible(mono)&&presets&&obs_property_visible(presets)&&obs_property_list_item_count(presets)==9&&tone&&!obs_property_visible(tone)&&chip&&!obs_property_visible(chip);
    obs_data_set_bool(s,"show_register_overrides",true);obs_properties_apply_settings(props,s);
    ok=ok&&obs_property_visible(tone)&&std::string(obs_property_description(tone)).find("0.38")!=std::string::npos;
    obs_data_set_int(s,"bass_preset",1);
    obs_property_modified(presets,s);
    ok=ok&&std::string(obs_property_description(tone)).find("0.12")!=std::string::npos;
    obs_data_set_int(s,"bass_preset",0);
    obs_data_set_bool(s,"show_register_overrides",false);obs_data_set_double(s,"bass_tone",0.25);
    obs_properties_apply_settings(props,s);
    ok=ok&&!obs_property_visible(tone)&&obs_data_get_double(s,"bass_tone")==.25;
    obs_data_unset_user_value(s,"show_register_overrides");obs_properties_apply_settings(props,s);
    ok=ok&&obs_property_visible(tone)&&obs_data_get_double(s,"bass_tone")==.25;
    obs_data_unset_user_value(s,"bass_tone");
    obs_properties_destroy(props);
    auto wait_ready=[&](){
        for(unsigned i=0;i<200;++i){calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
            const char* desc=calldata_string(&d,"status");bool ready=calldata_bool(&d,"ready")&&desc&&std::string(desc).find("Bass Finger")!=std::string::npos;
            calldata_free(&d);if(ready)return true;std::this_thread::sleep_for(10ms);}
        return false;
    };
    std::atomic<unsigned> refreshes{0};
    auto refresh=[](void* p,calldata_t*){++*static_cast<std::atomic<unsigned>*>(p);};
    auto* signals=obs_source_get_signal_handler(source);
    signal_handler_connect(signals,"update_properties",refresh,&refreshes);
    ok=wait_ready()&&action("retry")&&wait_ready()&&ok;
    for(unsigned i=0;i<100&&!refreshes;++i)std::this_thread::sleep_for(10ms);
    ok=ok&&refreshes>0;
    signal_handler_disconnect(signals,"update_properties",refresh,&refreshes);
    for(unsigned p=0;p<9;++p){
        obs_data_set_int(s,"bass_preset",p);obs_source_update(source,s);
        bool ready=wait_ready();bool admitted=ready&&midi(0x90,45,110);
        double energy=measure(350);
        bool stopped=action("panic");std::this_thread::sleep_for(200ms);double quiet=measure(150);
        bool pass=admitted&&stopped&&energy>.002&&quiet<.001;
        std::printf("BASS_OBS program=%u rms=%g panic=%g pass=%d\n",p,energy,quiet,pass);ok=ok&&pass;
    }
    ok=midi(0xc0,1,0)&&midi(0x90,45,100)&&ok;double sub=measure(350);
    ok=action("panic")&&ok;std::this_thread::sleep_for(100ms);
    ok=midi(0xc0,0,0)&&midi(0x90,45,100)&&ok;double clean=measure(350);
    ok=ok&&sub>.001&&clean>.001&&std::abs(sub-clean)>.01;
    std::printf("BASS_OBS_PC clean=%g sub=%g\n",clean,sub);
    obs_data_set_double(s,"bass_tone",0);obs_data_set_double(s,"gain",.3);obs_source_update(source,s);
    ok=wait_ready()&&action("audition")&&ok;double audition=measure(300);
    std::printf("BASS_OBS_AUDITION %g\n",audition);ok=ok&&audition>.001;
#ifdef HYPERDSP_VERIFY_BASS_ALSA
    obs_data_set_bool(s,"alsa_midi",true);
    obs_source_update(source,s);ok=wait_ready()&&ok;
    auto endpoint=[&](){
        calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
        std::pair<int,int> addr{int(calldata_int(&d,"midi_client")),int(calldata_int(&d,"midi_port"))};
        calldata_free(&d);return addr;
    };
    auto before=endpoint();snd_seq_t* seq=nullptr;
    if(snd_seq_open(&seq,"default",SND_SEQ_OPEN_OUTPUT,SND_SEQ_NONBLOCK)>=0){
        int port=snd_seq_create_simple_port(seq,"Bass Finger test sender",SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ,SND_SEQ_PORT_TYPE_APPLICATION);
        bool linked=port>=0&&before.first>=0&&before.second>=0&&snd_seq_connect_to(seq,port,before.first,before.second)>=0;
        auto send=[&](int note){
            snd_seq_event_t e;snd_seq_ev_clear(&e);snd_seq_ev_set_source(&e,port);snd_seq_ev_set_subs(&e);snd_seq_ev_set_direct(&e);snd_seq_ev_set_noteon(&e,0,note,110);
            return snd_seq_event_output_direct(seq,&e)>=0;
        };
        ok=linked&&send(45)&&ok;double first=measure(350);
        obs_data_set_double(s,"bass_drive",.9);obs_source_update(source,s);
        ok=wait_ready()&&ok;auto after=endpoint();
        ok=after==before&&send(48)&&ok;double second=measure(350);
        std::printf("BASS_ALSA preserved=%d before=%g after=%g\n",after==before,first,second);
        ok=ok&&first>.001&&second>.001;
        // Switch to an existing chip and back without opening another endpoint.
        obs_data_set_int(s,"engine",1);obs_source_update(source,s);
        bool chip_ready=false;
        for(unsigned i=0;i<200&&!chip_ready;++i){calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);chip_ready=calldata_bool(&d,"ready");calldata_free(&d);if(!chip_ready)std::this_thread::sleep_for(10ms);}
        ok=chip_ready&&endpoint()==before&&send(69)&&ok;double chip_audio=measure(350);
        obs_data_set_int(s,"engine",1000);obs_source_update(source,s);
        ok=wait_ready()&&endpoint()==before&&send(45)&&ok;double back=measure(350);
        std::printf("BASS_ALSA_SWITCH chip=%g bass=%g preserved=%d\n",chip_audio,back,endpoint()==before);
        ok=ok&&chip_audio>.001&&back>.001;
        snd_seq_close(seq);
    }else ok=false;
#endif
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_release(source);obs_data_release(s);obs_shutdown();return ok?0:5;
}
