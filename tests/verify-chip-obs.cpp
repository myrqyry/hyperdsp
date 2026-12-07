#include <obs.h>
#include <obs-module.h>
#include <callback/calldata.h>
#include <atomic>
#include <array>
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
    bool ok=engines&&obs_property_list_item_count(engines)==38&&obs_properties_get(props,"chip_preset");if(props)obs_properties_destroy(props);
    auto midi=[&](int st,int a,int b){calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",st);calldata_set_int(&d,"data1",a);calldata_set_int(&d,"data2",b);bool result=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto action=[&](const char* id){calldata_t d;calldata_init(&d);calldata_set_string(&d,"id",id);bool result=proc_handler_call(proc,"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto measure=[&](unsigned ms){Capture c;obs_source_add_audio_capture_callback(source,Capture::callback,&c);std::this_thread::sleep_for(std::chrono::milliseconds(ms));obs_source_remove_audio_capture_callback(source,Capture::callback,&c);if(c.invalid||c.frames==0)ok=false;return std::sqrt(c.energy.load()/std::max(1u,2*c.frames.load()));};
    const char* names[]={"YM2612","YM2151","YMF262","YM3438","YMF276","YM2164","YM3526","YM3812","Y8950","YMF289B","YM2203","YM2608","YM2610","YM2610B","YMF288","YM2149","SN76489","NES (2A03","Game Boy","PC Engine","SID 6581 (PAL)","SID 8580 (PAL)","SID 6581 (NTSC)","SID 8580 (NTSC)","Konami SCC","Konami SCC+","YM2413","YM2423","YMF281","Konami VRC7","YM2414","Konami VRC6","Atari POKEY","Namco 163","Sunsoft 5B","Atari TIA"};
    // Each model exposes only applicable hardware controls and the
    // appropriate range (OPL versus four-operator rates).
    struct Expected{unsigned engine;const char* key;int max;};
    const Expected settings_checks[]={{1,"chip_fmfeedback",7},{1,"chip_op4attack",31},{3,"chip_op2attack",15},{16,"chip_ssgnoise",31},{17,"chip_snnoise",7},{18,"chip_duty",3},{19,"chip_gbnoiseshift",15},{20,"chip_wave",3},{21,"chip_sidpulse",4095},{22,"chip_sidcutoff",2047},{25,"chip_wave",3},{27,"chip_op2multiple",15},{31,"chip_op4release",15},{32,"chip_vrcsaw",63},{33,"chip_pokeydistortion",15},{34,"chip_wave",3},{35,"chip_fmelevel",15},{36,"chip_tiamode",15}};
    auto check_properties=[&](unsigned engine){
        obs_data_set_int(s,"engine",engine);
        auto* p=obs_source_properties(source);obs_properties_apply_settings(p,s);
        auto* bank=obs_properties_get(p,"chip_preset");
        unsigned expected=engine==0?0:engine>=27&&engine<=30?16:
            engine<=15||engine>=21&&engine<=24||engine==31?12:engine==20?10:8;
        auto* mono=obs_properties_get(p,"chip_mono");
        bool passed=bank&&obs_property_list_item_count(bank)==expected&&mono&&obs_property_visible(mono)==(engine>0);
        for(const auto &e:settings_checks)if(e.engine==engine){
            auto* prop=obs_properties_get(p,e.key);
            passed=passed&&prop&&obs_property_visible(prop)&&obs_property_int_max(prop)==e.max;
        }
        if(engine==0||engine==21||engine==27){
            auto* op4=obs_properties_get(p,"chip_op4attack");
            passed=passed&&op4&&!obs_property_visible(op4);
        }
        if(engine==0||engine==1){
            auto* sid=obs_properties_get(p,"chip_sidpulse");
            passed=passed&&sid&&!obs_property_visible(sid);
        }
        obs_properties_destroy(p);return passed;
    };
    ok=check_properties(0)&&ok;
    for(unsigned engine=1;engine<=36;++engine){
        ok=check_properties(engine)&&ok;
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
    // An actual OBS setting change must reach the hardware engine.
    obs_data_set_int(s,"engine",1);obs_data_set_int(s,"chip_preset",0);
    auto wait_ready=[&](){
        for(unsigned i=0;i<200;++i){calldata_t d;calldata_init(&d);proc_handler_call(proc,"hyperdsp_instrument_status_v1",&d);
            bool ready=calldata_bool(&d,"ready");calldata_free(&d);if(ready)return true;std::this_thread::sleep_for(10ms);}
        return false;
    };
    obs_source_update(source,s);ok=wait_ready()&&midi(0x90,69,110)&&ok;
    double original=measure(300);
    obs_data_set_int(s,"chip_op4level",48);obs_source_update(source,s);
    ok=wait_ready()&&midi(0x90,69,110)&&ok;
    double edited=measure(300);
    std::printf("CHIP_OBS_SETTINGS original=%g edited=%g pass=%d\n",original,edited,edited<original*.25&&edited>.0001);
    ok=ok&&original>.005&&edited<original*.25&&edited>.0001;
    obs_data_set_int(s,"chip_op4level",-1);
    obs_data_set_int(s,"chip_preset",8);obs_source_update(source,s);
    ok=wait_ready()&&midi(0x90,69,110)&&ok;
    double organ=measure(300);
    ok=action("panic")&&ok;std::this_thread::sleep_for(100ms);
    ok=midi(0xc0,5,0)&&midi(0x90,69,110)&&ok;
    double glass=measure(300);
    std::printf("CHIP_OBS_BANK organ=%g glass=%g pass=%d\n",organ,glass,organ>.005&&glass>.001&&std::abs(organ-glass)>.0005);
    ok=ok&&organ>.005&&glass>.001&&std::abs(organ-glass)>.0005;
    // Real poly versus mono capture: two non-harmonically-related notes,
    // followed by last-note restoration. Project both pitches from actual
    // output frames rather than interpreting loudness as polyphony.
    struct PitchCapture {
        unsigned n=0;double s[2]{},c[2]{};
        static void receive(void* p,obs_source_t*,const audio_data* audio,bool){
            auto& self=*static_cast<PitchCapture*>(p);
            auto* x=reinterpret_cast<const float*>(audio->data[0]);if(!x)return;
            constexpr double hz[]={261.625565,391.995436};
            for(unsigned i=0;i<audio->frames;++i,++self.n)for(unsigned j=0;j<2;++j){
                double phase=6.283185307179586*hz[j]*self.n/48000;
                self.s[j]+=x[i]*std::sin(phase);self.c[j]+=x[i]*std::cos(phase);
            }
        }
    };
    auto pitches=[&](){
        std::this_thread::sleep_for(200ms);PitchCapture c;
        obs_source_add_audio_capture_callback(source,PitchCapture::receive,&c);
        std::this_thread::sleep_for(400ms);
        obs_source_remove_audio_capture_callback(source,PitchCapture::receive,&c);
        return std::array<double,2>{std::hypot(c.s[0],c.c[0])/std::max(1u,c.n),std::hypot(c.s[1],c.c[1])/std::max(1u,c.n)};
    };
    obs_data_set_int(s,"chip_preset",0);obs_source_update(source,s);
    ok=wait_ready()&&midi(0x90,60,110)&&midi(0x90,67,110)&&ok;
    auto poly=pitches();
    obs_data_set_bool(s,"chip_mono",true);obs_source_update(source,s);
    ok=wait_ready()&&midi(0x90,60,110)&&midi(0x90,67,110)&&ok;
    auto mono=pitches();
    ok=midi(0x80,67,0)&&ok;
    auto restored=pitches();
    bool single=poly[0]>.002&&poly[1]>.002&&mono[1]>.002&&mono[0]<mono[1]*.1&&restored[0]>.002&&restored[1]<restored[0]*.1;
    std::printf("CHIP_OBS_MONO poly=%g,%g mono=%g,%g restored=%g,%g pass=%d\n",poly[0],poly[1],mono[0],mono[1],restored[0],restored[1],single);
    ok=ok&&single;
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_release(source);obs_data_release(s);obs_shutdown();return ok?0:5;
}
