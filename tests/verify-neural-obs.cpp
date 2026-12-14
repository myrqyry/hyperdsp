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
#include <filesystem>
#include <fstream>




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
    if(!obs_get_source_output_flags("hyperdsp_neural_filter")){obs_shutdown();return 5;}
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    obs_data_set_int(settings,"mode",1);obs_data_set_double(settings,"output_db",0);
    auto* filter=obs_source_create("hyperdsp_neural_filter","color",settings,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool controls=props&&obs_property_list_item_count(obs_properties_get(props,"mode"))==4&&
        obs_properties_get(props,"model_path")&&obs_properties_get(props,"status")&&obs_properties_get(props,"refresh_status")&&
        obs_property_modified(obs_properties_get(props,"mode"),settings)&&
        obs_property_modified(obs_properties_get(props,"model_path"),settings);
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](unsigned warmup=20){
        stream(source,warmup,1000);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,40,1000);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load())),std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()))};
    };
    bool ok=controls;
    // OBS 32's properties view may synchronously rebuild itself on this
    // signal while a dropdown callback is still using the old widget.
    unsigned synchronous_refreshes=0;
    auto refresh_signal=[](void* ptr,calldata_t*){++*static_cast<unsigned*>(ptr);};
    signal_handler_connect(obs_source_get_signal_handler(filter),"update_properties",refresh_signal,&synchronous_refreshes);
    for(unsigned mode=1;mode<=3;++mode){
        obs_data_set_int(settings,"mode",mode);obs_source_update(filter,settings);
        auto wet=measure(12);
        bool pass=std::isfinite(wet[0])&&std::isfinite(wet[1])&&wet[0]>.001&&wet[1]>.001&&
            (std::abs(wet[0]-.4/std::sqrt(2.))>.002||std::abs(wet[1]-.16/std::sqrt(2.))>.002);
        std::printf("NEURAL_OBS mode=%u rms=%g,%g pass=%d\n",mode,wet[0],wet[1],pass);ok&=pass;
    }
    const auto model=std::filesystem::temp_directory_path()/("hyperdsp-test-"+std::to_string(os_gettime_ns())+".hnn");
    {std::ofstream out(model);out<<"HNN1 rnn 48000 1 1\n1 0 0 0 1 0\n";}
    obs_data_set_string(settings,"model_path",model.string().c_str());obs_source_update(filter,settings);
    const auto custom=measure(12);
    double expected[2]{};
    for(unsigned i=0;i<480;++i){
        double phase=i*6.283185307179586*1000/48000;
        for(unsigned c=0;c<2;++c){double y=std::tanh(std::tanh((c?.16:.4)*std::sin(phase)));expected[c]+=y*y/480;}
    }
    bool custom_ok=std::abs(custom[0]-std::sqrt(expected[0]))<.003&&std::abs(custom[1]-std::sqrt(expected[1]))<.003;
    calldata_t cd;calldata_init(&cd);
    bool telemetry=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_neural_status_v1",&cd)&&calldata_bool(&cd,"available")&&
        calldata_float(&cd,"activity_left")>0&&calldata_float(&cd,"activity_right")>0;
    calldata_free(&cd);
    std::printf("NEURAL_CUSTOM rms=%g,%g PASS=%d telemetry=%d\n",custom[0],custom[1],custom_ok,telemetry);ok&=custom_ok&&telemetry;
    std::filesystem::remove(model);
    auto before=measure(12);
    obs_data_set_string(settings,"model_path","/nonexistent-hyperdsp-neural.hnn");obs_source_update(filter,settings);
    auto rejected=measure(12);
    ok&=std::abs(before[0]-rejected[0])<.003&&std::abs(before[1]-rejected[1])<.003;
    obs_data_set_string(settings,"model_path","");
    obs_data_set_double(settings,"mix",0);obs_source_update(filter,settings);auto dry=measure();
    bool dry_ok=std::abs(dry[0]-.4/std::sqrt(2.))<.003&&std::abs(dry[1]-.16/std::sqrt(2.))<.003;
    std::printf("NEURAL_DRY rms=%g,%g pass=%d\n",dry[0],dry[1],dry_ok);ok&=dry_ok;
    signal_handler_disconnect(obs_source_get_signal_handler(filter),"update_properties",refresh_signal,&synchronous_refreshes);
    const bool safe_refresh=synchronous_refreshes==0;
    std::printf("NEURAL_PROPERTIES_REENTRANCY count=%u pass=%d\n",synchronous_refreshes,safe_refresh);ok&=safe_refresh;
    obs_source_filter_remove(source,filter);obs_set_output_source(1,nullptr);
    obs_source_dec_active(source);obs_source_release(filter);obs_source_release(source);obs_data_release(settings);
    obs_shutdown();return ok?0:1;
}
