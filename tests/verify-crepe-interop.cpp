#include "interop/external_inputs.hpp"
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>
#include <vector>
#include <string>
using namespace std::chrono_literals;
namespace hyperdsp {
struct ExternalInputsTestAccess {
    static bool shared(const ExternalInputs& a,const ExternalInputs& b) {
        return a.slots_[0]&&a.slots_[0]==b.slots_[0];
    }
};
}
static const char* name(void*) { return "Pitch interop fixture"; }
static void* create(obs_data_t*,obs_source_t*) { return reinterpret_cast<void*>(1); }
static void destroy(void*) {}
int main(int argc,char** argv) {
    if(argc!=5||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    obs_source_info info{};info.id="hyperdsp_crepe_fixture";info.type=OBS_SOURCE_TYPE_INPUT;
    info.output_flags=OBS_SOURCE_AUDIO;info.get_name=name;info.create=create;info.destroy=destroy;
    obs_register_source(&info);
    auto* mic=obs_source_create(info.id,"Fixture microphone",nullptr,nullptr);
    auto* cfg=obs_data_create();obs_data_set_string(cfg,"helper",argv[3]);obs_data_set_string(cfg,"model",argv[4]);obs_data_set_string(cfg,"device","cpu");
    auto* filter=obs_source_create("lll.sound.crepe_pitch","CREPE",cfg,nullptr);obs_data_release(cfg);
    if(!mic||!filter)return 5;
    obs_source_filter_add(mic,filter);obs_set_output_source(1,mic);
    obs_source_inc_active(mic);obs_source_set_audio_active(mic,true);obs_source_set_async_unbuffered(mic,true);
    std::string channel=std::string(obs_source_get_uuid(mic))+"/"+obs_source_get_uuid(filter);
    auto* props=obs_properties_create();
    auto* list=obs_properties_add_list(props,"channel","Channel",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    hyperdsp::sound_channel_choices(list,channel.c_str());
    bool discovered=false;
    for(size_t i=0;i<obs_property_list_item_count(list);++i)
        if(channel==obs_property_list_item_string(list,i))
            discovered=std::string(obs_property_list_item_name(list,i)).find("Unavailable")==std::string::npos;
    obs_properties_destroy(props);
    hyperdsp::start_external_polling();
    hyperdsp::ExternalInputs routes,other;
    routes.configure(0,6,channel.c_str(),"Pitch confidence");
    routes.configure(1,6,channel.c_str(),"Not a pitch metric");
    other.configure(0,6,channel.c_str(),"Pitch confidence");
    routes.configure(2,6,channel.c_str(),"Pitch height");
    routes.configure(3,6,channel.c_str(),"Pitch voiced");
    auto send=[&](bool speech){
        auto start=os_gettime_ns();auto deadline=std::chrono::steady_clock::now();
        std::array<float,480> audio{};
        float peak=0;
        for(int block=0;block<(speech?200:100);++block){
            for(size_t i=0;i<audio.size();++i)audio[i]=speech?.25f*std::sin(6.283185307*440*(block*480+i)/48000):0.f;
            obs_source_audio a{};a.data[0]=a.data[1]=reinterpret_cast<uint8_t*>(audio.data());
            a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;
            a.samples_per_sec=48000;a.timestamp=start+uint64_t(block)*10000000;
            obs_source_output_audio(mic,&a);
            std::this_thread::sleep_until(deadline+10ms*(block+1));
            auto v=routes.snapshot();peak=std::max(peak,v[0]);
        }
        return peak;
    };
    float silence=send(false),speech=send(true);
    auto v=routes.snapshot();bool metrics=std::abs(v[2]-std::log(440./32.7)/std::log(2000./32.7))<.02&&v[3]>.99;
    bool wrong=routes.snapshot()[1]==0;
    bool shared=hyperdsp::ExternalInputsTestAccess::shared(routes,other);
    obs_source_set_enabled(filter,false);std::this_thread::sleep_for(250ms);
    bool disabled=routes.snapshot()[0]==0&&other.snapshot()[0]==0;
    obs_source_set_enabled(filter,true);float recovered=send(true);
    std::this_thread::sleep_for(800ms);
    bool expired=routes.snapshot()[0]==0;
    obs_source_filter_remove(mic,filter);
    std::this_thread::sleep_for(200ms);
    bool removed=routes.snapshot()[0]==0;
    routes=hyperdsp::ExternalInputs{};other=hyperdsp::ExternalInputs{};
    hyperdsp::stop_external_polling();
    obs_set_output_source(1,nullptr);obs_source_dec_active(mic);
    obs_source_release(filter);obs_source_release(mic);obs_wait_for_destroy_queue();obs_shutdown();
    bool ok=metrics&&discovered&&silence<.1f&&speech>.8f&&wrong&&shared&&disabled&&recovered>.8f&&expired&&removed;
    printf("HYPERDSP_REAL_CREPE picker=%d silence=%g speech=%g shared=%d unknown=%d disabled=%d recovered=%g expired=%d removed=%d pass=%d\n",
        discovered,silence,speech,shared,wrong,disabled,recovered,expired,removed,ok);
    printf("PITCH_METRICS normalized=%g voiced=%g valid=%d\n",v[2],v[3],metrics);
    return ok?0:1;
}
