#include <obs.h>
#include <obs-module.h>
#include <callback/calldata.h>
#include <alsa/asoundlib.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdio>
#include <string>
using namespace std::chrono_literals;
struct Capture{
    std::atomic<unsigned> frames{0};std::atomic<double> power{0};
    static void receive(void* p,obs_source_t*,const audio_data* a,bool){
        auto& s=*static_cast<Capture*>(p);
        auto* l=reinterpret_cast<const float*>(a->data[0]);auto* r=reinterpret_cast<const float*>(a->data[1]);if(!l||!r)return;
        double sum=0;for(unsigned i=0;i<a->frames;++i)sum+=l[i]*l[i]+r[i]*r[i];s.power.fetch_add(sum);s.frames.fetch_add(a->frames);
    }
};
int main(int argc,char**argv){
    if(argc!=4||!obs_startup("en-US",nullptr,nullptr))return 1;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    if(!obs_get_source_output_flags("hyperdsp_midi_instrument"))return 4;
    auto* settings=obs_data_create();obs_data_set_string(settings,"soundfont",argv[3]);obs_data_set_bool(settings,"alsa_midi",true);
    auto* source=obs_source_create("hyperdsp_midi_instrument","MIDI test",settings,nullptr);if(!source)return 5;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    auto* proc=obs_source_get_proc_handler(source);
    int client=-1,port=-1;bool ready=false;
    for(unsigned i=0;i<300&&!ready;++i){
        calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
        ready=calldata_bool(&d,"ready");client=int(calldata_int(&d,"midi_client"));port=int(calldata_int(&d,"midi_port"));calldata_free(&d);
        if(!ready)std::this_thread::sleep_for(10ms);
    }
    auto midi=[&](int status,int a,int b){
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",status);calldata_set_int(&d,"data1",a);calldata_set_int(&d,"data2",b);
        bool ok=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;
    };
    auto action=[&](const char* id){calldata_t d;calldata_init(&d);calldata_set_string(&d,"id",id);bool ok=proc_handler_call(proc,"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;};
    auto measure=[&](unsigned ms){Capture c;obs_source_add_audio_capture_callback(source,Capture::receive,&c);std::this_thread::sleep_for(std::chrono::milliseconds(ms));obs_source_remove_audio_capture_callback(source,Capture::receive,&c);return std::sqrt(c.power.load()/std::max(1u,c.frames.load()*2));};
    bool ok=ready&&client>=0&&port>=0&&!midi(0x90,128,90)&&midi(0xc0,80,0)&&midi(0x90,60,100);
    double proc_audio=measure(400);ok=action("panic")&&ok;std::this_thread::sleep_for(1000ms);double silent=measure(150);
    snd_seq_t* seq=nullptr;
    if(snd_seq_open(&seq,"default",SND_SEQ_OPEN_OUTPUT,SND_SEQ_NONBLOCK)>=0){
        int out=snd_seq_create_simple_port(seq,"HyperDSP test sender",SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ,SND_SEQ_PORT_TYPE_APPLICATION);
        snd_seq_event_t e;snd_seq_ev_clear(&e);snd_seq_ev_set_source(&e,out);snd_seq_ev_set_dest(&e,client,port);snd_seq_ev_set_direct(&e);snd_seq_ev_set_noteon(&e,0,67,100);
        ok=out>=0&&snd_seq_event_output_direct(seq,&e)>=0&&ok;
        snd_seq_close(seq);
    }else ok=false;
    double alsa_audio=measure(400);ok=action("panic")&&ok;
    std::this_thread::sleep_for(1000ms);
    ok=action("audition")&&ok;double audition=measure(400);
    std::printf("INSTRUMENT_OBS ready=%d client=%d port=%d proc=%g ALSA=%g audition=%g silence=%g\n",ready,client,port,proc_audio,alsa_audio,audition,silent);
    ok=ok&&proc_audio>.005&&alsa_audio>.005&&audition>.005&&silent<.001;
    // Disable while sounding, reject incoming notes, and ensure no stuck
    // voice returns after the source is enabled again.
    obs_source_set_enabled(source,false);
    std::this_thread::sleep_for(100ms);
    ok=!midi(0x90,72,100)&&!action("audition")&&ok;
    obs_source_set_enabled(source,true);
    std::this_thread::sleep_for(1000ms);
    double resumed_silence=measure(150);
    ok=ok&&resumed_silence<.001&&action("audition");
    double resumed_audio=measure(400);
    // A failed replacement must not accept notes or continue the old
    // synth. Recovery opens a fresh, explicitly configured port.
    auto wait_status=[&](bool expected){
        for(unsigned i=0;i<300;++i){
            calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
            const char* msg=calldata_string(&d,"status");std::string status=msg?msg:"";
            bool match=calldata_bool(&d,"ready")==expected&&status!="Loading SoundFont";
            calldata_free(&d);if(match)return true;std::this_thread::sleep_for(10ms);
        }return false;
    };
    obs_data_set_string(settings,"soundfont","/does-not-exist.sf2");obs_source_update(source,settings);
    ok=wait_status(false)&&!midi(0x90,60,100)&&ok;
    std::this_thread::sleep_for(150ms);
    double failed=measure(150);
    obs_data_set_string(settings,"soundfont",argv[3]);obs_source_update(source,settings);
    ok=wait_status(true)&&action("audition")&&ok;
    double recovered=measure(400);
    std::printf("INSTRUMENT_LIFECYCLE resumed_silence=%g resumed_audio=%g failed=%g recovered=%g\n",resumed_silence,resumed_audio,failed,recovered);
    ok=ok&&resumed_audio>.005&&failed<.001&&recovered>.005;
    // Real ALSA subscription survives edits to a chip's hardware patch.
    obs_data_set_int(settings,"engine",1);obs_data_set_int(settings,"chip_preset",0);
    obs_source_update(source,settings);ok=wait_status(true)&&ok;
    auto endpoint=[&](){
        calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
        std::pair<int,int> address{int(calldata_int(&d,"midi_client")),int(calldata_int(&d,"midi_port"))};
        calldata_free(&d);return address;
    };
    const auto before=endpoint();snd_seq_t* sender=nullptr;
    if(snd_seq_open(&sender,"default",SND_SEQ_OPEN_OUTPUT,SND_SEQ_NONBLOCK)>=0){
        int out=snd_seq_create_simple_port(sender,"Chip patch subscription test",SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ,SND_SEQ_PORT_TYPE_APPLICATION);
        bool linked=out>=0&&before.first>=0&&before.second>=0&&snd_seq_connect_to(sender,out,before.first,before.second)>=0;
        auto send=[&](int note){
            snd_seq_event_t e;snd_seq_ev_clear(&e);snd_seq_ev_set_source(&e,out);snd_seq_ev_set_subs(&e);snd_seq_ev_set_direct(&e);snd_seq_ev_set_noteon(&e,0,note,100);
            return snd_seq_event_output_direct(sender,&e)>=0;
        };
        ok=linked&&send(69)&&ok;double before_audio=measure(300);
        obs_data_set_int(settings,"chip_op4level",32);obs_source_update(source,settings);
        ok=wait_status(true)&&ok;auto after=endpoint();
        bool preserved=after==before;
        ok=preserved&&send(72)&&ok;double after_audio=measure(300);
        std::printf("CHIP_ALSA_EDIT endpoint=%d:%d preserved=%d before=%g after=%g\n",after.first,after.second,preserved,before_audio,after_audio);
        ok=ok&&before_audio>.005&&after_audio>.0005&&after_audio<before_audio;
        obs_data_set_int(settings,"chip_op4level",-1);
        obs_data_set_bool(settings,"chip_mono",true);obs_source_update(source,settings);
        ok=wait_status(true)&&ok;
        bool mono_preserved=endpoint()==before;
        ok=mono_preserved&&send(69)&&ok;double mono_audio=measure(350);
        std::printf("CHIP_ALSA_MONO preserved=%d audio=%g\n",mono_preserved,mono_audio);
        ok=ok&&mono_audio>.005;
        snd_seq_close(sender);
    }else ok=false;
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);
    obs_source_release(source);obs_data_release(settings);obs_shutdown();return ok?0:6;
}
