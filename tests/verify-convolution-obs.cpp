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
#include <vector>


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
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    const auto path=std::filesystem::temp_directory_path()/("hyperdsp-ir-"+std::to_string(os_gettime_ns())+".wav");
    const unsigned char wav[]={'R','I','F','F',38,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,128,187,0,0,0,119,1,0,2,0,16,0,'d','a','t','a',2,0,0,0,0,64};
    {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(wav),sizeof(wav));}
    auto u8=path.u8string();auto file=reinterpret_cast<const char*>(u8.c_str());
    auto* settings=obs_data_create();
    obs_data_set_string(settings,"ir_path",file);
    obs_data_set_int(settings,"crossfade_ms",0);
    auto* filter=obs_source_create("hyperdsp_convolution_filter","convolution",settings,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool controls=props&&obs_properties_get(props,"ir_path")&&obs_properties_get(props,"mix")&&obs_properties_get(props,"gain_db")&&obs_properties_get(props,"normalize")&&obs_properties_get(props,"reload_ir")&&obs_properties_get(props,"true_stereo")&&obs_properties_get(props,"predelay_ms")&&obs_properties_get(props,"crossfade_ms");
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](){
        stream(source,15,1000);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,25,1000);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load())),std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()))};
    };
    auto wet=measure();
    obs_data_set_bool(settings,"normalize",true);obs_source_update(filter,settings);
    auto normalized=measure();
    obs_data_set_bool(settings,"normalize",false);obs_source_update(filter,settings);
    // Modify the file in place and reload without changing its path.
    auto updated=std::vector<unsigned char>(std::begin(wav),std::end(wav));updated.back()=32;
    {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(updated.data()),updated.size());}
    props=obs_source_properties(filter);
    auto* reload=props?obs_properties_get(props,"reload_ir"):nullptr;
    if(reload)obs_property_button_clicked(reload,nullptr);
    if(props)obs_properties_destroy(props);
    auto reloaded=measure();
    {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(wav),sizeof(wav));}
    props=obs_source_properties(filter);reload=props?obs_properties_get(props,"reload_ir"):nullptr;
    if(reload)obs_property_button_clicked(reload,nullptr);
    if(props)obs_properties_destroy(props);
    auto restored=measure();
    auto missing=std::string(file)+".missing";obs_data_set_string(settings,"ir_path",missing.c_str());obs_source_update(filter,settings);
    auto retained=measure();
    obs_data_set_string(settings,"ir_path",file);obs_data_set_double(settings,"mix",0);obs_source_update(filter,settings);
    auto dry=measure();
    obs_data_set_string(settings,"ir_path","");obs_data_set_double(settings,"mix",1);obs_source_update(filter,settings);
    auto empty=measure();
    // Four-channel WAV, with independently measurable cross terms.
    const unsigned char matrix_wav[]={'R','I','F','F',44,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,4,0,128,187,0,0,0,220,5,0,8,0,16,0,'d','a','t','a',8,0,0,0,0,64,0,32,0,240,0,96};
    {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(matrix_wav),sizeof(matrix_wav));}
    obs_data_set_string(settings,"ir_path",file);obs_data_set_bool(settings,"true_stereo",true);obs_data_set_int(settings,"predelay_ms",1);obs_source_update(filter,settings);
    auto stereo=measure();
    std::printf("CONVOLUTION_OBS_MATRIX left=%g right=%g\n",stereo[0],stereo[1]);
    // Crossfade from a warmed half-gain response to bypass. Capture a
    // constant signal on the real libobs path, without RMS hiding a step.
    obs_data_set_bool(settings,"true_stereo",false);obs_data_set_int(settings,"predelay_ms",0);
    {std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(wav),sizeof(wav));}
    obs_source_update(filter,settings);stream(source,15,1000);
    struct FadeCapture {
        std::array<float,4800> data{};unsigned count=0;
        static void receive(void* ptr,obs_source_t*,const audio_data* a,bool){
            auto& f=*static_cast<FadeCapture*>(ptr);auto* l=reinterpret_cast<const float*>(a->data[0]);
            if(!l)return;for(unsigned i=0;i<a->frames&&f.count<f.data.size();++i)f.data[f.count++]=l[i];
        }
    } fade;
    obs_data_set_int(settings,"crossfade_ms",50);obs_data_set_string(settings,"ir_path","");obs_source_update(filter,settings);
    // A second structural edit before any samples have arrived must not
    // replace the accepted transition, even if the draft path is valid.
    obs_data_set_string(settings,"ir_path",file);obs_source_update(filter,settings);
    props=obs_source_properties(filter);
    auto* status=props?obs_properties_get(props,"ir_status"):nullptr;
    bool rejected=status&&std::string(obs_property_description(status)).find("Rejected")!=std::string::npos;
    if(props)obs_properties_destroy(props);
    obs_source_add_audio_capture_callback(source,FadeCapture::receive,&fade);
    const auto begin=os_gettime_ns();const auto wall=std::chrono::steady_clock::now();
    for(unsigned k=0;k<10;++k){
        std::array<float,480> l{},r{};l.fill(.4f);r.fill(.2f);
        obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
        a.frames=480;a.samples_per_sec=48000;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;
        a.timestamp=begin+k*10000000ULL;obs_source_output_audio(source,&a);
        std::this_thread::sleep_until(wall+std::chrono::milliseconds(10*(k+1)));
    }
    obs_source_remove_audio_capture_callback(source,FadeCapture::receive,&fade);
    double fade_error=0;
    for(unsigned i=0;i<fade.count;++i)fade_error=std::max(fade_error,double(std::abs(fade.data[i]-(.2f+.2f*std::min(1.f,float(i+1)/2400)))));
    // Retry the retained draft after the fade completes.
    obs_source_update(filter,settings);auto retry=measure();
    bool fade_ok=rejected&&fade.count==fade.data.size()&&fade_error<1e-5&&std::abs(retry[0]-wet[0])<.003;
    std::printf("CONVOLUTION_OBS_FADE samples=%u max_error=%g pass=%d\n",fade.count,fade_error,fade_ok);
    // Numeric-only edit on the accepted half-gain IR: constant PCM exposes
    // the first-sample discontinuity and exact settling, not just RMS.
    auto numeric_capture=[&](double mix,double db){
        FadeCapture c;
        obs_data_set_double(settings,"mix",mix);obs_data_set_double(settings,"gain_db",db);
        obs_source_update(filter,settings);
        obs_source_add_audio_capture_callback(source,FadeCapture::receive,&c);
        const auto start=os_gettime_ns();const auto wall=std::chrono::steady_clock::now();
        for(unsigned k=0;k<10;++k){
            std::array<float,480> l{},r{};l.fill(.4f);r.fill(.2f);
            obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
            a.frames=480;a.samples_per_sec=48000;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;
            a.timestamp=start+k*10000000ULL;obs_source_output_audio(source,&a);
            std::this_thread::sleep_until(wall+std::chrono::milliseconds(10*(k+1)));
        }
        obs_source_remove_audio_capture_callback(source,FadeCapture::receive,&c);return c;
    };
    const auto mix_capture=numeric_capture(0,0),gain_capture=numeric_capture(0,-12.041199826559248);
    auto ramp_error=[](const FadeCapture &c,float from,float to){
        if(c.count!=c.data.size())return 1.;
        double e=0;
        for(unsigned i=0;i<c.count;++i)e=std::max(e,double(std::abs(c.data[i]-(from+(to-from)*std::min(1.f,float(i+1)/480)))));
        return e;
    };
    const auto mix_error=ramp_error(mix_capture,.2f,.4f),gain_error=ramp_error(gain_capture,.4f,.1f);
    std::printf("CONVOLUTION_OBS_NUMERIC_RAMP mix_error=%g gain_error=%g\n",mix_error,gain_error);
    bool ok=mix_error<1e-5&&gain_error<1e-5&&fade_ok&&controls&&std::abs(stereo[0]-.127279)<.003&&std::abs(stereo[1]-.155563)<.003&&std::abs(normalized[0]-.282843)<.003&&std::abs(reloaded[0]-.0707107)<.003&&std::abs(restored[0]-wet[0])<.003&&std::abs(wet[0]-.141421)<.003&&std::abs(wet[1]-.0565685)<.003&&
        std::abs(retained[0]-wet[0])<.003&&std::abs(dry[0]-.282843)<.003&&std::abs(empty[0]-dry[0])<.003;
    std::printf("CONVOLUTION_OBS_CONTROLS normalized=%g reload=%g restored=%g\n",normalized[0],reloaded[0],restored[0]);
    std::printf("CONVOLUTION_OBS wet=%g,%g retained=%g dry=%g empty=%g pass=%d\n",wet[0],wet[1],retained[0],dry[0],empty[0],ok);
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();std::filesystem::remove(path);
    return ok?0:1;
}
