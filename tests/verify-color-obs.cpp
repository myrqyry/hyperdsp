// Actual OBS audio routing test: load the built module, instantiate its
// production native filter, attach it to a synthetic stereo source, and capture
// source output after real filter execution. No fake filter callbacks.
#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <chrono>
#include <thread>
#include <array>
#include "sound-signal-fixture.hpp"
#include "latency-contention-fixture.hpp"


struct Stats {
    std::atomic<uint64_t> samples{0};
    std::atomic<double> sum_l{0}, sum_r{0};
};
static void add(std::atomic<double>& val, double x) {
    double old = val.load();
    while (!val.compare_exchange_weak(old, old+x)) {}
}
static void capture(void* param, obs_source_t*, const struct audio_data* data, bool) {
    auto& s = *static_cast<Stats*>(param);
    auto* l = reinterpret_cast<float*>(data->data[0]);
    auto* r = reinterpret_cast<float*>(data->data[1]);
    if (!l || !r) return;
    double sl = 0, sr = 0;
    for (unsigned i=0;i<data->frames;++i) {
        sl += l[i]*l[i];
        sr += r[i]*r[i];
    }
    add(s.sum_l, sl); add(s.sum_r, sr);
    s.samples += data->frames;
}
static const char* fixture_name(void*) { return "Verification stereo generator"; }
static void* fixture_create(obs_data_t*,obs_source_t*) { return reinterpret_cast<void*>(1); }
static void fixture_destroy(void*) {}
static obs_source_info fixture_source = {
    .id="test_mic_audio_generator",
    .type=OBS_SOURCE_TYPE_INPUT,
    .output_flags=OBS_SOURCE_AUDIO,
    .get_name=fixture_name,
    .create=fixture_create,
    .destroy=fixture_destroy,
};
static void stream(obs_source_t* source, int rounds, double hz) {
    static constexpr uint32_t FRAMES=480;
    std::array<float, FRAMES> l{},r{};
    const auto release=std::chrono::steady_clock::now();
    uint64_t start=os_gettime_ns();
    for (int k=0;k<rounds;++k) {
        for (unsigned i=0;i<FRAMES;++i) {
            const float phase=float((uint64_t(k)*FRAMES+i)*6.283185307179586*hz/48000.0);
            l[i]=.4f*std::sin(phase);
            r[i]=.16f*std::sin(phase);
        }
        obs_source_audio audio{};
        audio.data[0]=reinterpret_cast<uint8_t*>(l.data());
        audio.data[1]=reinterpret_cast<uint8_t*>(r.data());
        audio.frames=FRAMES;
        audio.speakers=SPEAKERS_STEREO;
        audio.format=AUDIO_FORMAT_FLOAT_PLANAR;
        audio.samples_per_sec=48000;
        audio.timestamp=start+uint64_t(k)*10000000ULL;
        obs_source_output_audio(source,&audio);
        std::this_thread::sleep_until(release+std::chrono::milliseconds(10*(k+1)));
    }
}
int main(int argc,char**argv){
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    if(!obs_get_source_output_flags("hyperdsp_color_filter")){obs_shutdown();return 5;}
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    obs_data_set_int(settings,"mode",3);obs_data_set_double(settings,"drive",20);
    auto* filter=obs_source_create("hyperdsp_color_filter","color",settings,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool controls=std::string(obs_source_get_display_name("hyperdsp_color_filter")).find("Distortion / Bitcrusher")!=std::string::npos&&props&&obs_property_list_item_count(obs_properties_get(props,"mode"))==7&&
        obs_properties_get(props,"oversample")&&obs_properties_get(props,"route4_source")&&obs_properties_get(props,"modulation_routes");
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](unsigned warmup=20){
        stream(source,warmup,1000);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,40,1000);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load())),std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()))};
    };
    auto clip=measure();
    obs_data_set_int(settings,"oversample",4);obs_source_update(filter,settings);auto os=measure();
    obs_data_set_double(settings,"mix",0);obs_source_update(filter,settings);auto dry=measure();
    obs_data_set_double(settings,"mix",1);obs_data_set_int(settings,"mode",5);obs_data_set_double(settings,"drive",0);
    obs_data_set_int(settings,"bits",2);obs_data_set_double(settings,"reduce",4);obs_source_update(filter,settings);auto crush=measure();
    obs_data_set_int(settings,"mode",0);obs_source_update(filter,settings);auto bypass=measure();
    obs_data_set_int(settings,"mode",6);obs_data_set_int(settings,"oversample",1);
    obs_data_set_double(settings,"drive",20);obs_source_update(filter,settings);auto damped=measure();
    double fold_ref[2]{};
    for(unsigned i=0;i<48;++i)for(unsigned c=0;c<2;++c){
        const double x=(c==0?4.:1.6)*std::sin(2*3.141592653589793*i/48);
        const double y=std::abs(x)<=1?x:std::copysign(1.,x)*(1.-.5*(std::abs(x)-1.));
        fold_ref[c]+=y*y/48;
    }
    const bool damped_ok=std::abs(damped[0]-std::sqrt(fold_ref[0]))<.003&&std::abs(damped[1]-std::sqrt(fold_ref[1]))<.003;
    std::printf("DAMPED_FOLD_OBS rms=%g,%g expected=%g,%g pass=%d\n",damped[0],damped[1],std::sqrt(fold_ref[0]),std::sqrt(fold_ref[1]),damped_ok);
    obs_register_source(&sound_fixture::info);
    auto* producer=obs_source_create_private("lll.sound.yamnet_classifier_source","classifier",nullptr);
    obs_source_filter_add(source,producer);
    auto channel=std::string(obs_source_get_uuid(source))+"/"+obs_source_get_uuid(producer);
    obs_data_set_int(settings,"mode",3);obs_data_set_int(settings,"oversample",1);obs_data_set_double(settings,"drive",0);
    obs_data_set_int(settings,"route1_source",6);obs_data_set_int(settings,"route1_target",0);
    obs_data_set_double(settings,"route1_amount",24);
    obs_data_set_string(settings,"route1_sound_channel",channel.c_str());
    obs_data_set_string(settings,"route1_sound_category","Speech");obs_source_update(filter,settings);
    // Allow the 100 ms asynchronous poll to establish a live signal.
    auto reactive=measure(60);
    // Exercise fallback when the worker cannot promptly complete its next read.
    sound_fixture::delay_ms=350;
    sound_fixture::available=false;
    // Expire the last valid 500 ms snapshot even if the worker is delayed,
    // then advance the 10 ms ramps with a separate paced warmup. The
    // original 40-packet measurement and amplitude assertions are unchanged.
    stream(source,60,1000);
    auto fallback=measure();
    sound_fixture::delay_ms=0;
    obs_source_filter_remove(source,producer);obs_source_release(producer);
    bool ok=damped_ok&&controls&&clip[0]>.9&&clip[1]>.8&&os[0]>.85&&os[0]<1.05&&
        std::abs(dry[0]-.282843)<.003&&std::abs(dry[1]-.113137)<.003&&
        crush[0]>.2&&crush[0]<.5&&crush[1]<.001&&
        std::abs(bypass[0]-.282843)<.003&&std::abs(fallback[0]-bypass[0])<.004&&reactive[0]>.5;
    std::printf("COLOR_OBS clip=%g os=%g dry=%g crush=%g,%g bypass=%g reactive=%g fallback=%g pass=%d\n",clip[0],os[0],dry[0],crush[0],crush[1],bypass[0],reactive[0],fallback[0],ok);
    // Formula LFO controls and real production audio modulation.
    obs_data_set_int(settings,"mode",3);obs_data_set_double(settings,"drive",0);obs_data_set_double(settings,"mix",1);
    obs_data_set_int(settings,"route1_source",1);obs_data_set_int(settings,"route1_target",4);
    obs_data_set_int(settings,"route1_shape",4);obs_data_set_double(settings,"route1_amount",.5);
    obs_data_set_string(settings,"route1_formula","0.5");obs_source_update(filter,settings);
    auto* fp=obs_source_properties(filter);
    auto* shape=obs_properties_get(fp,"route1_shape");
    auto* formula=obs_properties_get(fp,"route1_formula");
    bool formula_controls=shape&&formula&&obs_property_list_item_count(shape)==5;
    if(formula_controls){
        obs_property_modified(shape,settings);
        formula_controls=obs_property_visible(formula)&&obs_property_long_description(formula)&&*obs_property_long_description(formula);
    }
    obs_properties_destroy(fp);
    auto custom=measure();
    obs_data_set_string(settings,"route1_formula","sqrt(-1)");obs_source_update(filter,settings);
    auto invalid=measure();
    bool custom_ok=formula_controls&&std::abs(custom[0]-bypass[0]*1.25)<.005&&std::abs(invalid[0]-bypass[0])<.005;
    std::printf("FORMULA_OBS rms=%g invalid=%g controls=%d pass=%d\n",custom[0],invalid[0],formula_controls,custom_ok);
    ok=ok&&custom_ok;
    obs_data_set_int(settings,"mode",3);obs_data_set_int(settings,"route1_source",0);
    obs_data_set_double(settings,"mix",0);obs_data_set_double(settings,"input_db",0);obs_data_set_double(settings,"output_db",0);
    obs_data_set_int(settings,"oversample",4);
    obs_source_update(filter,settings);
    bool continuous=latency_contention::verify(source,filter,settings,24,"drive",0,12);
    ok=ok&&continuous;
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();return ok?0:1;
}
