#include <obs-module.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <cmath>
struct Capture {
    std::atomic<unsigned> frames{0}, audible{0};
    std::atomic<float> peak{0};
    static void receive(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);
        const auto* x=reinterpret_cast<const float*>(a->data[0]);
        if(x)for(unsigned i=0;i<a->frames;++i){float v=std::abs(x[i]);if(v>.05f)++c.audible;if(v>c.peak.load())c.peak.store(v);}
        c.frames+=a->frames;
    }
};
int main(int argc,char** argv){
    if(argc!=4||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    auto* settings=obs_data_create();obs_data_set_string(settings,"pad_0",argv[3]);
    auto* source=obs_source_create("hyperdsp_sound_pad","Pad fixture",settings,nullptr);
    obs_data_release(settings);
    if(!source){std::puts("SOUND_PAD missing source");obs_shutdown();return 5;}
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto* proc=obs_source_get_proc_handler(source);
    auto trigger=[&](int pad){calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",pad);calldata_set_int(&d,"velocity",127);
        bool ok=proc_handler_call(proc,"hyperdsp_pad_trigger_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;};
    using namespace std::chrono_literals;
    Capture c;obs_source_add_audio_capture_callback(source,Capture::receive,&c);
    bool accepted=false;
    for(int i=0;i<100&&!accepted;++i){accepted=trigger(0);if(!accepted)std::this_thread::sleep_for(20ms);}
    bool invalid=!trigger(-1)&&!trigger(16)&&!trigger(1);
    std::this_thread::sleep_for(350ms);
    unsigned heard=c.audible.load();
    std::this_thread::sleep_for(200ms);
    bool ok=accepted&&invalid&&heard>100&&c.audible.load()==heard;
    auto midi=[&](int status,int note,int velocity){calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",status);calldata_set_int(&d,"data1",note);calldata_set_int(&d,"data2",velocity);
        bool result=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto learn=[&](int pad){calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",pad);bool result=proc_handler_call(proc,"hyperdsp_pad_learn_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    c.peak=0;auto before=c.audible.load();bool soft=midi(0x99,36,64);std::this_thread::sleep_for(15ms);midi(0x89,36,0);std::this_thread::sleep_for(200ms);
    const auto softPeak=c.peak.load();bool velocity=soft&&std::abs(softPeak-.25f*64/127)<.001f&&c.audible.load()-before>=4700;
    before=c.audible.load();bool learned=learn(0)&&midi(0x92,61,110);std::this_thread::sleep_for(200ms);learned=learned&&c.audible.load()==before;
    auto* saved=obs_source_get_settings(source);learned=learned&&obs_data_get_int(saved,"midi_note_0")==61&&obs_data_get_int(saved,"midi_channel_0")==3;obs_data_release(saved);
    bool reject=!midi(0x90,36,127)&&!midi(0x91,61,127)&&!midi(0x92,61,0)&&!midi(0x92,61,128)&&!learn(16);
    c.peak=0;bool mapped=midi(0x92,61,127);std::this_thread::sleep_for(200ms);mapped=mapped&&std::abs(c.peak.load()-.25f)<.001f;
    ok=ok&&velocity&&learned&&reject&&mapped;
    std::printf("PAD_MIDI velocity=%d peak=%.6f learned=%d reject=%d mapped=%d\n",velocity,softPeak,learned,reject,mapped);
    auto* bank=obs_data_create();
    obs_data_set_string(bank,"pad_16",argv[3]);obs_data_set_string(bank,"pad_17",argv[3]);
    obs_data_set_int(bank,"pad_bank",1);
    obs_data_set_double(bank,"pad_gain_16",.5);
    obs_data_set_int(bank,"pad_start_16",250);obs_data_set_int(bank,"pad_end_16",750);
    obs_data_set_int(bank,"pad_choke_16",1);obs_data_set_int(bank,"pad_choke_17",1);
    obs_source_update(source,bank);obs_data_release(bank);
    auto ready=[&](int pad){calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",pad);
        bool result=proc_handler_call(proc,"hyperdsp_pad_status_v1",&d)&&calldata_bool(&d,"ready");calldata_free(&d);return result;};
    for(int i=0;i<100&&(!ready(0)||!ready(1));++i)std::this_thread::sleep_for(20ms);
    c.peak=0;before=c.audible.load();bool bankB=midi(0x90,36,127);
    std::this_thread::sleep_for(250ms);
    auto trimmed=c.audible.load()-before;auto trimPeak=c.peak.load();
    bankB=bankB&&trimmed==2400&&std::abs(trimPeak-.125f)<.001f;
    c.peak=0;bool choke=trigger(1);std::this_thread::sleep_for(20ms);choke=trigger(0)&&choke;
    // The earlier full-volume sample must be cut; after the new sample
    // finishes, the original 100 ms sample must not resume.
    std::this_thread::sleep_for(20ms);c.peak=0;
    std::this_thread::sleep_for(140ms);choke=choke&&c.peak.load()<=.126f;
    auto changeBank=[&](int b){auto* data=obs_data_create();obs_data_set_int(data,"pad_bank",b);obs_source_update(source,data);obs_data_release(data);};
    before=c.audible.load();bool tail=trigger(1)&&learn(0);changeBank(0);
    std::this_thread::sleep_for(200ms);
    tail=tail&&c.audible.load()-before==4800;
    // Switching banks cancels a pending learn, not an already accepted voice.
    bool canceled=!midi(0x90,65,127);
    changeBank(2);bool empty=!ready(0)&&!trigger(0)&&!midi(0x90,36,127);
    changeBank(3);empty=empty&&!ready(0)&&!trigger(0);changeBank(0);
    c.peak=0;bool preserved=!midi(0x90,36,127)&&midi(0x92,61,127);std::this_thread::sleep_for(200ms);
    preserved=preserved&&std::abs(c.peak.load()-.25f)<.001f;
    ok=ok&&bankB&&choke&&preserved&&tail&&canceled&&empty;
    std::printf("PAD_BANK trim=%d frames=%u peak=%.6f choke=%d preserved=%d tail=%d canceled=%d empty=%d\n",bankB,trimmed,trimPeak,choke,preserved,tail,canceled,empty);
    obs_source_remove_audio_capture_callback(source,Capture::receive,&c);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_release(source);obs_shutdown();
    std::printf("SOUND_PAD accepted=%d invalid=%d audible=%u pass=%d\n",accepted,invalid,heard,ok);return ok?0:1;
}
