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
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    const auto path=std::filesystem::temp_directory_path()/("hyperdsp-csound-"+std::to_string(os_gettime_ns())+".csd");
    const std::string code=R"csd(<Cabbage>
{"widgets":[{"type":"horizontalSlider","label":{"text":"Gain"},"channels":[{"id":"gain","range":{"min":0,"max":2,"defaultValue":0.5,"increment":0.01}}]}]}
</Cabbage>
<CsoundSynthesizer>
<CsOptions>
-n -d
</CsOptions>
<CsInstruments>
sr=48000
ksmps=32
nchnls=2
nchnls_i=2
0dbfs=1
instr 1
 kGain chnget "gain"
 aL,aR ins
 outs aL*kGain,aR*kGain
endin
</CsInstruments>
<CsScore>
i1 0 3600
</CsScore>
</CsoundSynthesizer>)csd";
    {std::ofstream f(path);f<<code;}
    auto u8=path.u8string();auto file=reinterpret_cast<const char*>(u8.c_str());
    auto* settings=obs_data_create();obs_data_set_string(settings,"path",file);obs_data_set_bool(settings,"trusted",true);
    auto* filter=obs_source_create("hyperdsp_csound_filter","csound",settings,nullptr);
    if(!source||!filter)return 6;
    uint64_t hash=14695981039346656037ULL;for(unsigned char c:code){hash^=c;hash*=1099511628211ULL;}
    const auto key="csound_"+std::to_string(hash)+"_0";
    auto* props=obs_source_properties(filter);auto* control=props?obs_properties_get(props,key.c_str()):nullptr;
    bool controls=control&&std::string(obs_property_description(control))=="Gain"&&obs_property_float_max(control)==2;
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](){
        stream(source,15,1000);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,25,1000);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load())),std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()))};
    };
    auto initial=measure();
    stream(source,10,0);
    struct RampCapture {
        std::array<float,4800> l{},r{};unsigned count=0;
        static void receive(void* ptr,obs_source_t*,const audio_data* data,bool){
            auto& c=*static_cast<RampCapture*>(ptr);
            auto* l=reinterpret_cast<const float*>(data->data[0]);auto* r=reinterpret_cast<const float*>(data->data[1]);
            if(l&&r)for(unsigned i=0;i<data->frames&&c.count<c.l.size();++i){c.l[c.count]=l[i];c.r[c.count++]=r[i];}
        }
    } ramp;
    obs_data_set_double(settings,key.c_str(),1.5);obs_source_update(filter,settings);
    obs_source_add_audio_capture_callback(source,RampCapture::receive,&ramp);
    stream(source,10,0);
    obs_source_remove_audio_capture_callback(source,RampCapture::receive,&ramp);
    double error=0;
    constexpr unsigned delay=32,quantum=32;
    for(unsigned i=0;i<ramp.count;++i){
        const unsigned elapsed=i<delay?0:(i-delay)/quantum*quantum;
        const float gain=.5f+std::min(1.f,float(elapsed)/480);
        error=std::max({error,double(std::abs(ramp.l[i]-.4f*gain)),double(std::abs(ramp.r[i]-.16f*gain))});
    }
    const bool ramp_ok=ramp.count==ramp.l.size()&&error<1e-5;
    std::printf("CSOUND_OBS_RAMP samples=%u error=%g pass=%d\n",ramp.count,error,ramp_ok);
    auto raised=measure();
    {std::ofstream f(path);f<<"invalid csound source";}
    obs_source_update(filter,settings);auto retained=measure();
    obs_data_set_bool(settings,"trusted",false);obs_source_update(filter,settings);auto dry=measure();
    bool ok=ramp_ok&&controls&&std::abs(initial[0]-.141421)<.003&&std::abs(initial[1]-.0565685)<.003&&
        std::abs(raised[0]-.424264)<.003&&std::abs(retained[0]-raised[0])<.003&&std::abs(dry[0]-.282843)<.003;
    std::printf("CSOUND_OBS initial=%g,%g raised=%g retained=%g bypass=%g pass=%d\n",initial[0],initial[1],raised[0],retained[0],dry[0],ok);
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();std::filesystem::remove(path);
    return ok?0:1;
}
