#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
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
    for(auto key:{"bands","low","high","width","shift","attack","release","carrier","pitch","noise","sensitivity","wet","output_db","pitch_mode","root","scale","tuning","glide","correction","harmony1_interval","harmony2_interval","harmony1_level","harmony2_level","vibrato_rate","vibrato_depth","harmony_mode","harmony1_steps","harmony2_steps"})
        ok=ok&&obs_properties_get(props,key);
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
    std::printf("VOCODER_OBS_TUNING snapped=%g fixed=%g\n",snapped,fixed);
    std::printf("VOCODER_OBS wet_energy=%g difference=%g right=%g dry_diff=%g frames=%u pass=%d\n",wet.energy,wet.difference,wet.right,dry.difference,wet.frames,ok);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(data);obs_wait_for_destroy_queue();obs_shutdown();return ok?0:1;
}
