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
static const char* name(void*) { return "VAD interop fixture"; }
static void* create(obs_data_t*,obs_source_t*) { return reinterpret_cast<void*>(1); }
static void destroy(void*) {}
int main(int argc,char** argv) {
    if(argc!=4||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    obs_source_info info{};info.id="hyperdsp_micro_vad_fixture";info.type=OBS_SOURCE_TYPE_INPUT;
    info.output_flags=OBS_SOURCE_AUDIO;info.get_name=name;info.create=create;info.destroy=destroy;
    obs_register_source(&info);
    auto* mic=obs_source_create(info.id,"Fixture microphone",nullptr,nullptr);
    auto* filter=obs_source_create("lll.sound.micro_vad","Micro VAD",nullptr,nullptr);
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
    routes.configure(0,6,channel.c_str(),"Voice activity");
    routes.configure(1,6,channel.c_str(),"Speech");
    other.configure(0,6,channel.c_str(),"Voice activity");
    std::ifstream file(argv[3],std::ios::binary);
    std::vector<int16_t> pcm(48000);
    file.read(reinterpret_cast<char*>(pcm.data()),96000);
    if(file.gcount()!=96000)return 6;
    auto send=[&](bool speech){
        auto start=os_gettime_ns();auto deadline=std::chrono::steady_clock::now();
        std::array<float,480> audio{};
        float peak=0;
        for(int block=0;block<(speech?300:100);++block){
            for(size_t i=0;i<audio.size();++i)audio[i]=speech?pcm[(block*480+i)/3]/32768.f:0.f;
            obs_source_audio a{};a.data[0]=a.data[1]=reinterpret_cast<uint8_t*>(audio.data());
            a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;
            a.samples_per_sec=48000;a.timestamp=start+uint64_t(block)*10000000;
            obs_source_output_audio(mic,&a);
            std::this_thread::sleep_until(deadline+10ms*(block+1));
            auto v=routes.snapshot();
            peak=std::max(peak,v[0]);
        }
        return peak;
    };
    float silence=send(false),speech=send(true);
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
    bool ok=discovered&&silence<.1f&&speech>.8f&&wrong&&shared&&disabled&&recovered>.8f&&expired&&removed;
    printf("HYPERDSP_REAL_MICRO_VAD picker=%d silence=%g speech=%g shared=%d unknown=%d disabled=%d recovered=%g expired=%d removed=%d pass=%d\n",
        discovered,silence,speech,shared,wrong,disabled,recovered,expired,removed,ok);
    return ok?0:1;
}
