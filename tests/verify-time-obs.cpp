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
#include "sound-signal-fixture.hpp"
#include "history-contention-fixture.hpp"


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
    if(!obs_get_source_output_flags("hyperdsp_time_filter")){obs_shutdown();return 5;}
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    obs_data_set_int(settings,"mode",1);obs_data_set_double(settings,"delay_ms",.5);
    obs_data_set_double(settings,"feedback",0);obs_data_set_double(settings,"mix",.5);
    auto* filter=obs_source_create("hyperdsp_time_filter","time",settings,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool controls=props&&obs_property_list_item_count(obs_properties_get(props,"mode"))==8&&obs_properties_get(props,"pitch")&&obs_properties_get(props,"pitch_window_ms")&&
        obs_properties_get(props,"route4_source")&&obs_properties_get(props,"retime_mode")&&obs_property_list_item_count(obs_properties_get(props,"retime_mode"))==3;
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](){
        stream(source,30,1000);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,40,1000);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load())),std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()))};
    };
    auto cancel=measure();
    // No Timeline module is loaded in this test. Opting in keeps manual timing.
    obs_data_set_int(settings,"tempo_division",1);obs_source_update(filter,settings);
    auto absent=measure();
    obs_data_set_int(settings,"tempo_division",0);obs_source_update(filter,settings);
    obs_data_set_double(settings,"delay_ms",1);obs_source_update(filter,settings);auto align=measure();
    obs_data_set_double(settings,"mix",1);obs_data_set_double(settings,"feedback",.5);obs_source_update(filter,settings);
    auto echo=measure();
    obs_data_set_int(settings,"mode",2);obs_source_update(filter,settings);auto ping=measure();
    obs_data_set_int(settings,"mode",3);obs_data_set_double(settings,"delay_ms",5);
    obs_data_set_double(settings,"depth_ms",2);obs_data_set_double(settings,"rate_hz",2);obs_source_update(filter,settings);
    auto chorus=measure();
    obs_data_set_int(settings,"mode",4);obs_source_update(filter,settings);auto flange=measure();
    obs_data_set_int(settings,"mode",5);obs_source_update(filter,settings);auto vibrato=measure();
    obs_data_set_int(settings,"mode",0);obs_source_update(filter,settings);auto bypass=measure();
    obs_register_source(&sound_fixture::info);
    auto* producer=obs_source_create_private("lll.sound.yamnet_classifier_source","classifier",nullptr);
    obs_source_filter_add(source,producer);
    auto channel=std::string(obs_source_get_uuid(source))+"/"+obs_source_get_uuid(producer);
    obs_data_set_int(settings,"mode",1);obs_data_set_double(settings,"delay_ms",.5);
    obs_data_set_double(settings,"feedback",0);obs_data_set_double(settings,"mix",0);
    obs_data_set_int(settings,"route1_source",6);obs_data_set_int(settings,"route1_target",4);
    obs_data_set_double(settings,"route1_amount",1);
    obs_data_set_string(settings,"route1_sound_channel",channel.c_str());
    obs_data_set_string(settings,"route1_sound_category","Speech");obs_source_update(filter,settings);
    auto reactive=measure();sound_fixture::available=false;auto fallback=measure();
    obs_source_filter_remove(source,producer);obs_source_release(producer);
    // Feed an aperiodic stereo signal through the production filter.
    // Reconfigure at a host block boundary; compare the actual capture
    // against the two stationary read heads over the entire transition.
    struct RetimeCapture {
        std::array<float,480*8> left{},right{};
        unsigned count=0;
        static void receive(void* ptr,obs_source_t*,const audio_data* a,bool){
            auto& c=*static_cast<RetimeCapture*>(ptr);
            auto* l=reinterpret_cast<const float*>(a->data[0]);auto* r=reinterpret_cast<const float*>(a->data[1]);
            if(!l||!r||c.count+a->frames>c.left.size())return;
            std::copy_n(l,a->frames,c.left.begin()+c.count);std::copy_n(r,a->frames,c.right.begin()+c.count);c.count+=a->frames;
        }
    } captured;
    obs_data_set_int(settings,"route1_source",0);obs_data_set_int(settings,"mode",1);
    obs_data_set_int(settings,"retime_mode",2);obs_data_set_double(settings,"delay_ms",1);
    obs_data_set_double(settings,"feedback",0);obs_data_set_double(settings,"mix",1);obs_source_update(filter,settings);
    stream(source,10,1000);
    auto signal=[](int n){return float(.4*std::sin(.173*n)+.1*std::cos(.0713*n));};
    const auto start=os_gettime_ns();const auto wall=std::chrono::steady_clock::now();
    obs_source_add_audio_capture_callback(source,RetimeCapture::receive,&captured);
    for(unsigned k=0;k<8;++k){
        if(k==4){obs_data_set_double(settings,"delay_ms",2);obs_source_update(filter,settings);}
        std::array<float,480> l{},r{};
        for(unsigned j=0;j<480;++j){l[j]=signal(int(k*480+j));r[j]=-.3f*l[j];}
        obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
        a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;a.timestamp=start+k*10000000ULL;
        obs_source_output_audio(source,&a);
        std::this_thread::sleep_until(wall+std::chrono::milliseconds(10*(k+1)));
    }
    obs_source_remove_audio_capture_callback(source,RetimeCapture::receive,&captured);
    double retime_error=0;
    for(unsigned i=480;i<captured.count;++i){
        float u=std::clamp(float(int(i)-1920+1)/480.f,0.f,1.f),w=u*u*(3-2*u);
        float expected=std::lerp(signal(int(i)-48),signal(int(i)-96),w);
        retime_error=std::max({retime_error,double(std::abs(captured.left[i]-expected)),double(std::abs(captured.right[i]+.3f*expected))});
    }
    bool retime_ok=captured.count==captured.left.size()&&retime_error<.0002;
    std::printf("TIME_OBS_RETIME samples=%u error=%g pass=%d\n",captured.count,retime_error,retime_ok);
    obs_data_set_int(settings,"mode",6);obs_data_set_double(settings,"pitch",12);
    obs_source_update(filter,settings);
    stream(source,30,1200);
    struct PitchCapture {
        uint64_t n=0;double re=0,im=0,error=0;
        static void receive(void* ptr,obs_source_t*,const audio_data* a,bool){
            auto& s=*static_cast<PitchCapture*>(ptr);
            auto* l=reinterpret_cast<const float*>(a->data[0]);
            auto* r=reinterpret_cast<const float*>(a->data[1]);
            if(!l||!r)return;
            for(unsigned i=0;i<a->frames;++i,++s.n){
                const double phase=2*3.141592653589793*2400*s.n/48000;
                s.re+=l[i]*std::cos(phase);s.im+=l[i]*std::sin(phase);
                s.error=std::max(s.error,double(std::abs(r[i]-.4f*l[i])));
            }
        }
    } pitch;
    obs_source_add_audio_capture_callback(source,PitchCapture::receive,&pitch);
    stream(source,40,1200);obs_source_remove_audio_capture_callback(source,PitchCapture::receive,&pitch);
    const double pitch_amp=2*std::hypot(pitch.re,pitch.im)/std::max<uint64_t>(1,pitch.n);
    const bool pitch_ok=pitch.n==19200&&pitch_amp>.35&&pitch_amp<.45&&pitch.error<.0001;
    std::printf("TIME_OBS_PITCH samples=%llu amplitude=%g stereo_error=%g pass=%d\n",
        (unsigned long long)pitch.n,pitch_amp,pitch.error,pitch_ok);
    // A 440 Hz tone has different modulation sidebands with a 20 ms
    // and a 100 ms window. Verify the live setting changes the captured output and
    // preserves stereo coherence.
    auto measure_window=[&](double ms){
        obs_data_set_double(settings,"pitch_window_ms",ms);obs_source_update(filter,settings);
        stream(source,30,440);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,100,440);obs_source_remove_audio_capture_callback(source,capture,&stats);
        const double left=std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load()));
        const double right=std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()));
        return std::array<double,3>{left,right,double(stats.samples.load())};
    };
    auto short_window=measure_window(20),long_window=measure_window(100);
    bool window_ok=short_window[2]==48000&&long_window[2]==48000&&
        std::abs(short_window[0]-long_window[0])>.015&&
        std::abs(short_window[1]-.4*short_window[0])<.0001&&
        std::abs(long_window[1]-.4*long_window[0])<.0001;
    std::printf("TIME_OBS_WINDOWS short_rms=%g long_rms=%g pass=%d\n",short_window[0],long_window[0],window_ok);
    obs_data_set_int(settings,"mode",7);obs_data_set_int(settings,"tempo_division",0);
    obs_data_set_double(settings,"repeat_trigger",0);obs_data_set_double(settings,"delay_ms",10);
    obs_data_set_double(settings,"repeat_count",2);obs_data_set_double(settings,"repeat_fade_ms",0);
    obs_source_update(filter,settings);stream(source,10,1000);
    RetimeCapture repeat_capture;
    obs_data_set_double(settings,"repeat_trigger",1);obs_source_update(filter,settings);
    const auto repeat_start=os_gettime_ns();const auto repeat_wall=std::chrono::steady_clock::now();
    obs_source_add_audio_capture_callback(source,RetimeCapture::receive,&repeat_capture);
    for(unsigned k=0;k<8;++k){
        std::array<float,480> l{},r{};
        for(unsigned j=0;j<480;++j){l[j]=k==0?.1f+float(j)*.001f:.8f;r[j]=-.5f*l[j];}
        obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
        a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;a.timestamp=repeat_start+k*10000000ULL;
        obs_source_output_audio(source,&a);std::this_thread::sleep_until(repeat_wall+std::chrono::milliseconds(10*(k+1)));
    }
    obs_source_remove_audio_capture_callback(source,RetimeCapture::receive,&repeat_capture);
    double repeat_error=0;
    for(unsigned i=0;i<repeat_capture.count;++i){
        float expected=i<1440?.1f+float(i%480)*.001f:.8f;
        repeat_error=std::max({repeat_error,double(std::abs(repeat_capture.left[i]-expected)),double(std::abs(repeat_capture.right[i]+.5f*expected))});
    }
    bool repeat_ok=repeat_capture.count==repeat_capture.left.size()&&repeat_error<1e-5;
    std::printf("TIME_OBS_BEAT_REPEAT samples=%u error=%g pass=%d\n",repeat_capture.count,repeat_error,repeat_ok);
    bool ok=repeat_ok&&window_ok&&pitch_ok&&retime_ok&&controls&&absent[0]<.002&&cancel[0]<.002&&std::abs(align[0]-.282843)<.003&&
        std::abs(echo[0]-.565685)<.005&&std::abs(ping[0]-.452548)<.005&&std::abs(ping[1]-.339411)<.005&&flange[0]>.1&&vibrato[0]>.2&&vibrato[0]<.32&&chorus[0]>.1&&std::isfinite(chorus[1])&&
        std::abs(bypass[0]-.282843)<.003&&reactive[0]<.003&&std::abs(fallback[0]-bypass[0])<.004;
    std::printf("TIME_OBS cancel=%g align=%g echo=%g ping=%g,%g chorus=%g flange=%g vibrato=%g bypass=%g reactive=%g fallback=%g pass=%d\n",cancel[0],align[0],echo[0],ping[0],ping[1],chorus[0],flange[0],vibrato[0],bypass[0],reactive[0],fallback[0],ok);
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_filter_remove(source,filter);
    auto* history=obs_data_create();
    obs_data_set_int(history,"mode",1);obs_data_set_double(history,"mix",1);
    obs_data_set_double(history,"delay_ms",37);obs_data_set_double(history,"feedback",.65);
    bool continuous=history_contention::verify(source,"hyperdsp_time_filter",history,"depth_ms",0,12);
    obs_data_release(history);ok=ok&&continuous;
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();return ok?0:1;
}
