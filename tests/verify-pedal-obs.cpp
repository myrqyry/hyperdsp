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
#include <algorithm>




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
            l[i]=hz==0?.4f:.4f*std::sin(phase);
            r[i]=hz==0?.16f:.16f*std::sin(phase);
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
    if(!obs_get_source_output_flags("hyperdsp_pedal_filter")){obs_shutdown();return 5;}
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    obs_data_set_int(settings,"mode",3);obs_data_set_double(settings,"amount",.5);
    auto* filter=obs_source_create("hyperdsp_pedal_filter","color",settings,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool controls=props&&obs_property_list_item_count(obs_properties_get(props,"mode"))==9&&
        obs_properties_get(props,"amount")&&obs_properties_get(props,"expression");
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
    for(unsigned mode=1;mode<=8;++mode){
        obs_data_set_int(settings,"mode",mode);obs_source_update(filter,settings);
        auto wet=measure(12);
        bool pass=std::isfinite(wet[0])&&std::isfinite(wet[1])&&wet[0]>.001&&wet[1]>.001&&
            (std::abs(wet[0]-.4/std::sqrt(2.))>.002||std::abs(wet[1]-.16/std::sqrt(2.))>.002);
        std::printf("PEDAL_OBS mode=%u rms=%g,%g pass=%d\n",mode,wet[0],wet[1],pass);ok=ok&&pass;
    }
    obs_data_set_int(settings,"mode",7);obs_data_set_double(settings,"expression",0.);obs_source_update(filter,settings);
    auto low=measure();obs_data_set_double(settings,"expression",1.);obs_source_update(filter,settings);auto high=measure();
    bool wah=std::abs(low[0]-high[0])>.005;
    std::printf("PEDAL_WAH low=%g high=%g pass=%d\n",low[0],high[0],wah);ok=ok&&wah;
    obs_data_set_double(settings,"mix",0);obs_source_update(filter,settings);auto dry=measure();
    bool dry_ok=std::abs(dry[0]-.4/std::sqrt(2.))<.003&&std::abs(dry[1]-.16/std::sqrt(2.))<.003;
    std::printf("PEDAL_DRY rms=%g,%g pass=%d\n",dry[0],dry[1],dry_ok);ok=ok&&dry_ok;
    // Warm the dry path with DC, then capture the first samples of a
    // numeric-only gain edit through the real native OBS filter.
    stream(source,10,0);
    struct RampCapture {
        std::array<float,4800> l{},r{};unsigned count=0;
        static void receive(void* ptr,obs_source_t*,const audio_data* data,bool){
            auto& c=*static_cast<RampCapture*>(ptr);
            auto* l=reinterpret_cast<const float*>(data->data[0]);
            auto* r=reinterpret_cast<const float*>(data->data[1]);
            if(!l||!r)return;
            for(unsigned i=0;i<data->frames&&c.count<c.l.size();++i){c.l[c.count]=l[i];c.r[c.count++]=r[i];}
        }
    } ramp;
    obs_data_set_double(settings,"output_db",-12.041199826559248);obs_source_update(filter,settings);
    obs_source_add_audio_capture_callback(source,RampCapture::receive,&ramp);
    stream(source,10,0);
    obs_source_remove_audio_capture_callback(source,RampCapture::receive,&ramp);
    double error=0;
    for(unsigned i=0;i<ramp.count;++i){
        float gain=1-.75f*std::min(1.f,float(i+1)/480);
        error=std::max({error,double(std::abs(ramp.l[i]-.4f*gain)),double(std::abs(ramp.r[i]-.16f*gain))});
    }
    const bool smooth=ramp.count==ramp.l.size()&&error<1e-5;
    std::printf("PEDAL_OBS_RAMP samples=%u error=%g pass=%d\n",ramp.count,error,smooth);
    ok=ok&&smooth;
    obs_source_filter_remove(source,filter);obs_set_output_source(1,nullptr);
    obs_source_dec_active(source);obs_source_release(filter);obs_source_release(source);obs_data_release(settings);
    obs_shutdown();return ok?0:1;
}
