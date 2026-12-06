#include <obs.h>
#include <obs-module.h>
#include <callback/calldata.h>
#include <atomic>
#include <cmath>
#include <chrono>
#include <thread>
#include <cstdio>
#include <string>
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
    auto* s=obs_data_create();obs_data_set_int(s,"engine",1);obs_data_set_double(s,"gain",.6);
    auto* source=obs_source_create("hyperdsp_midi_instrument","Chip Lab test",s,nullptr);if(!source)return 4;
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);obs_source_set_audio_mixers(source,1);
    auto* proc=obs_source_get_proc_handler(source);
    auto* props=obs_source_properties(source);auto* engines=props?obs_properties_get(props,"engine"):nullptr;
    bool ok=engines&&obs_property_list_item_count(engines)==37&&obs_properties_get(props,"chip_preset");if(props)obs_properties_destroy(props);
    auto midi=[&](int st,int a,int b){calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",st);calldata_set_int(&d,"data1",a);calldata_set_int(&d,"data2",b);bool result=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto action=[&](const char* id){calldata_t d;calldata_init(&d);calldata_set_string(&d,"id",id);bool result=proc_handler_call(proc,"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto measure=[&](unsigned ms){Capture c;obs_source_add_audio_capture_callback(source,Capture::callback,&c);std::this_thread::sleep_for(std::chrono::milliseconds(ms));obs_source_remove_audio_capture_callback(source,Capture::callback,&c);if(c.invalid||c.frames==0)ok=false;return std::sqrt(c.energy.load()/std::max(1u,2*c.frames.load()));};
    const char* names[]={"YM2612","YM2151","YMF262","YM3438","YMF276","YM2164","YM3526","YM3812","Y8950","YMF289B","YM2203","YM2608","YM2610","YM2610B","YMF288","YM2149","SN76489","NES (2A03","Game Boy","PC Engine","SID 6581 (PAL)","SID 8580 (PAL)","SID 6581 (NTSC)","SID 8580 (NTSC)","Konami SCC","Konami SCC+","YM2413","YM2423","YMF281","Konami VRC7","YM2414","Konami VRC6","Atari POKEY","Namco 163","Sunsoft 5B","Atari TIA"};
    for(unsigned engine=1;engine<=36;++engine){
        obs_data_set_int(s,"engine",engine);obs_data_set_int(s,"chip_preset",0);obs_source_update(source,s);
        bool ready=false;
        for(unsigned i=0;i<200&&!ready;++i){calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);const char* desc=calldata_string(&d,"status");ready=calldata_bool(&d,"ready")&&desc&&std::string(desc).find(names[engine-1])!=std::string::npos;calldata_free(&d);if(!ready)std::this_thread::sleep_for(10ms);}
        bool admitted=ready&&midi(0x90,69,110);
        double tone=measure(350);
        ok=action("panic")&&ok;std::this_thread::sleep_for(200ms);double quiet=measure(150);
        ok=action("audition")&&ok;double audition=measure(300);
        ok=ok&&admitted&&tone>.005&&quiet<.001&&audition>.005;
        std::printf("CHIP_OBS engine=%s ready=%d rms=%g panic=%g audition=%g pass=%d\n",names[engine-1],ready,tone,quiet,audition,ok);
    }
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_release(source);obs_data_release(s);obs_shutdown();return ok?0:5;
}
