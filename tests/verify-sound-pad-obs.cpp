#include <obs-module.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <cmath>
struct Capture {
    std::atomic<unsigned> frames{0}, audible{0};
    static void receive(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);
        const auto* x=reinterpret_cast<const float*>(a->data[0]);
        if(x)for(unsigned i=0;i<a->frames;++i)if(std::abs(x[i])>.05f)++c.audible;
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
    obs_source_remove_audio_capture_callback(source,Capture::receive,&c);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_release(source);obs_shutdown();
    std::printf("SOUND_PAD accepted=%d invalid=%d audible=%u pass=%d\n",accepted,invalid,heard,ok);return ok?0:1;
}
