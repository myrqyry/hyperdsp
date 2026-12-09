#include <obs.h>
#include <obs-module.h>
#include <callback/calldata.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdio>
#include <string>
#ifdef TEST_ALSA
#include <alsa/asoundlib.h>
#endif
using namespace std::chrono_literals;
struct Capture{
    std::atomic<unsigned> frames{0};std::atomic<double> energy{0};
    static void receive(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);double e=0;
        for(unsigned ch=0;ch<2;++ch)if(auto* l=reinterpret_cast<const float*>(a->data[ch]))
            for(unsigned i=0;i<a->frames;++i)e+=l[i]*l[i];
        c.energy.fetch_add(e);c.frames.fetch_add(a->frames);
    }
};
int main(int argc,char** argv){
    if(argc<4||argc>6||!obs_startup("en-US",nullptr,nullptr))return 1;
    const std::string descriptor=argc>=5?argv[4]:"org.hyperdsp.test.mono";
    const bool fixture=descriptor=="org.hyperdsp.test.mono",native=descriptor=="org.hyperdsp.test.synth",alsa=argc==6&&std::string(argv[5])=="--alsa";
    const std::string id=std::string("clap:")+argv[3]+"\t"+descriptor;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    auto* s=obs_data_create();obs_data_set_int(s,"engine",1002);obs_data_set_string(s,"clap_id",id.c_str());obs_data_set_double(s,"gain",1);obs_data_set_bool(s,"alsa_midi",alsa);
    auto* source=obs_source_create("hyperdsp_midi_instrument","CLAP MIDI fixture",s,nullptr);if(!source)return 4;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    auto* proc=obs_source_get_proc_handler(source);
    auto midi=[&](int st,int a,int b){
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",st);calldata_set_int(&d,"data1",a);calldata_set_int(&d,"data2",b);
        bool ok=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;};
    auto action=[&](const char* id){calldata_t d;calldata_init(&d);calldata_set_string(&d,"id",id);bool ok=proc_handler_call(proc,"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;};
    int client=-1,port=-1;
    auto wait=[&](bool wanted){
        for(int i=0;i<200;++i){
            calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
            bool ready=calldata_bool(&d,"ready");std::string msg=calldata_string(&d,"status");
            client=int(calldata_int(&d,"midi_client"));port=int(calldata_int(&d,"midi_port"));calldata_free(&d);
            if(ready==wanted&&msg.find("Preparing")==std::string::npos){std::printf("MIDI_STATUS %s\n",msg.c_str());return true;}
            std::this_thread::sleep_for(10ms);
        }return false;
    };
    auto measure=[&]{
        std::this_thread::sleep_for(80ms);Capture c;
        obs_source_add_audio_capture_callback(source,Capture::receive,&c);std::this_thread::sleep_for(180ms);obs_source_remove_audio_capture_callback(source,Capture::receive,&c);
        return c.frames?std::sqrt(c.energy.load()/(2*c.frames.load())):0.;
    };
    auto* props=obs_source_properties(source);obs_properties_apply_settings(props,s);
    auto* picker=obs_properties_get(props,"clap_id");
    bool listed=false;if(picker)for(size_t i=0;i<obs_property_list_item_count(picker);++i)listed|=id==obs_property_list_item_string(picker,i);
    bool ok=picker&&obs_property_visible(picker)&&listed&&!obs_property_visible(obs_properties_get(props,"instrument_soundfont"));
    ok=wait(true)&&ok;
    // Actual OBS button dispatch, using the explicit callback context.
    auto* status=obs_properties_get(props,"status");
    auto* reload=obs_properties_get(props,"reload_clap");
    auto* scanStatus=obs_properties_get(props,"clap_scan_status");
    obs_property_set_description(status,"stale");
    obs_property_set_description(scanStatus,"stale");
    obs_property_list_clear(picker);
    obs_property_button_clicked(reload,nullptr);
    bool reloaded=false;for(size_t i=0;i<obs_property_list_item_count(picker);++i)reloaded|=id==obs_property_list_item_string(picker,i);
    obs_property_button_clicked(obs_properties_get(props,"refresh"),nullptr);
    bool refreshed=std::string(obs_property_description(status)).find("ready")!=std::string::npos;
    bool scanRefreshed=std::string(obs_property_description(scanStatus))!="stale";
    std::printf("CLAP_PROPERTY_REFRESH reload=%d status=%d scan=%d\n",reloaded,refreshed,scanRefreshed);
    ok=ok&&reloaded&&refreshed&&scanRefreshed;
    obs_properties_destroy(props);
    ok=midi(0x90,60,100)&&!midi(0x90,128,100)&&ok;double loud=measure();
    if(fixture){ok=midi(0xb0,7,32)&&ok;double quiet=measure();ok=ok&&std::abs(quiet/loud-32./127)<.02;std::printf("MIDI_CC loud=%g quiet=%g\n",loud,quiet);}
    if(native)ok=!midi(0xb0,7,32)&&ok;
    ok=midi(0x80,60,0)&&ok;action("panic");double silent=measure();
    ok=ok&&loud>.001&&silent<.0001;
#ifdef TEST_ALSA
    if(alsa){
        snd_seq_t* sender=nullptr;bool sent=false;
        if(client>=0&&port>=0&&snd_seq_open(&sender,"default",SND_SEQ_OPEN_OUTPUT,SND_SEQ_NONBLOCK)>=0){
            auto out=snd_seq_create_simple_port(sender,"HyperDSP CLAP test",SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ,SND_SEQ_PORT_TYPE_APPLICATION);
            if(out>=0&&snd_seq_connect_to(sender,out,client,port)>=0){
                snd_seq_event_t e;snd_seq_ev_clear(&e);snd_seq_ev_set_source(&e,out);snd_seq_ev_set_subs(&e);snd_seq_ev_set_direct(&e);snd_seq_ev_set_noteon(&e,0,67,100);
                sent=snd_seq_event_output_direct(sender,&e)>=0;
            }
            double pcm=measure();ok=ok&&sent&&pcm>.001;
            auto previous=std::pair{client,port};
            obs_data_set_double(s,"gain",.5);obs_source_update(source,s);ok=wait(true)&&ok&&previous==std::pair{client,port};
            std::printf("CLAP_ALSA_AUDIO %g preserved=%d\n",pcm,previous==std::pair{client,port});
            snd_seq_close(sender);
        }else ok=false;
    }
#else
    if(alsa)ok=false;
#endif
    ok=midi(0x90,72,100)&&ok;double beforeDisable=measure();obs_source_set_enabled(source,false);
    std::this_thread::sleep_for(100ms);ok=!midi(0x90,74,100)&&ok;
    obs_source_set_enabled(source,true);double resumed=measure();ok=ok&&beforeDisable>.001&&resumed<.0001;
    obs_data_set_string(s,"clap_id","clap:/missing.clap\tunapproved");obs_source_update(source,s);
    ok=wait(false)&&!midi(0x90,60,100)&&ok;
    obs_data_set_string(s,"clap_id",id.c_str());obs_source_update(source,s);
    ok=wait(true)&&action("audition")&&ok;double recovered=measure();ok=ok&&recovered>.001;
    action("panic");
    std::printf("CLAP_MIDI_OBS loud=%g silent=%g recovered=%g pass=%d\n",loud,silent,recovered,ok);
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_release(source);obs_data_release(s);obs_shutdown();return ok?0:5;
}
