#include <obs-module.h>
#include "framework/dsp/opus_lab.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include <atomic>
#include <mutex>

namespace {
using namespace hyperdsp;
struct Prepared {
    std::unique_ptr<OpusLab> engine;
    unsigned rate=0,channels=0;
};
struct Source {
    std::mutex control;
    OpusLabSettings accepted{};
    unsigned rate=0,channels=0;
    bool configured=false;
    RealtimeHandoff<Prepared> handoff;
    Prepared* previous=nullptr;
    uint64_t next_timestamp=0;
    bool contiguous=false;
    std::atomic<uint64_t> encoded{0},lost{0},plc{0},fec{0},errors{0},bytes{0},latency{0};
};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
OpusLabSettings read(obs_data_t* s){
    OpusLabSettings c;
    c.bitrate_kbps=int(std::clamp<int64_t>(obs_data_get_int(s,"bitrate"),6,256));
    c.bandwidth=int(std::clamp<int64_t>(obs_data_get_int(s,"bandwidth"),0,3));
    c.drop_period=int(std::clamp<int64_t>(obs_data_get_int(s,"drop_period"),0,100));
    c.drop_burst=int(std::clamp<int64_t>(obs_data_get_int(s,"drop_burst"),1,99));
    c.neural=int(std::clamp<int64_t>(obs_data_get_int(s,"neural"),0,7));
    c.voice=obs_data_get_bool(s,"voice");c.fec=obs_data_get_bool(s,"fec");c.bwe=obs_data_get_bool(s,"bwe");
    auto mix=obs_data_get_double(s,"mix");c.mix=std::isfinite(mix)?float(std::clamp(mix,0.,1.)):1.f;
    return c;
}
void defaults(obs_data_t* s){
    obs_data_set_default_int(s,"bitrate",32);obs_data_set_default_bool(s,"voice",true);
    obs_data_set_default_int(s,"drop_burst",1);obs_data_set_default_double(s,"mix",1.);
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    const auto channels=get_audio_channels(ai.speakers);
    auto cfg=read(s);
    std::lock_guard lock(f->control);
    if(f->configured&&f->accepted==cfg&&f->rate==ai.samples_per_sec&&f->channels==channels)return;
    try{
        auto p=std::make_unique<Prepared>();p->rate=ai.samples_per_sec;p->channels=channels;
        if(p->rate==48000&&(channels==1||channels==2))p->engine=std::make_unique<OpusLab>(channels,cfg);
        f->accepted=cfg;f->rate=p->rate;f->channels=channels;f->configured=true;
        f->handoff.publish(std::move(p));
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Opus Lab] Settings rejected: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t* ctx){
    auto f=std::make_unique<Source>();update(f.get(),s);
    proc_handler_add(obs_source_get_proc_handler(ctx),
        "void hyperdsp_opus_lab_stats_v1(out int encoded, out int lost, out int plc, out int fec, out int errors, out int bytes, out int latency_samples)",
        [](void* p,calldata_t* c){
            auto& a=*static_cast<Source*>(p);
            calldata_set_int(c,"encoded",a.encoded.load());calldata_set_int(c,"lost",a.lost.load());
            calldata_set_int(c,"plc",a.plc.load());calldata_set_int(c,"fec",a.fec.load());
            calldata_set_int(c,"errors",a.errors.load());calldata_set_int(c,"bytes",a.bytes.load());
            calldata_set_int(c,"latency_samples",a.latency.load());
        },f.get());
    return f.release();
}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Opus Lab";}
obs_properties_t* properties(void*){
    auto* p=obs_properties_create();
    obs_properties_add_text(p,"notice","48 kHz mono/stereo only. Intentional codec delay (~46.5 ms); no OBS-wide latency compensation. Settings changes and timestamp gaps re-prime the codec. Use for creative effects or speech experiments, not sample-accurate capture.",OBS_TEXT_INFO);
    obs_properties_add_bool(p,"voice","Speech-oriented encoder");
    obs_properties_add_int_slider(p,"bitrate","Bitrate (kbps)",6,256,1);
    auto* b=obs_properties_add_list(p,"bandwidth","Bandwidth",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(b,"Automatic",0);obs_property_list_add_int(b,"Narrowband (4 kHz)",1);
    obs_property_list_add_int(b,"Wideband (8 kHz)",2);obs_property_list_add_int(b,"Fullband (20 kHz)",3);
    auto* loss=obs_properties_add_int_slider(p,"drop_period","Drop every N packets (0 or 1 = off)",0,100,1);
    obs_property_set_long_description(loss,"Repeatable simulated loss at the end of each N-packet period; each packet represents 20 ms.");
    obs_properties_add_int_slider(p,"drop_burst","Consecutive dropped packets",1,99,1);
    obs_properties_add_bool(p,"fec","Use in-band FEC when available");
    auto* neural=obs_properties_add_list(p,"neural","Neural decoder (speech)",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(neural,"Conventional",0);obs_property_list_add_int(neural,"LACE + deep concealment",6);obs_property_list_add_int(neural,"NoLACE + deep concealment",7);
    auto* bwe=obs_properties_add_bool(p,"bwe","Experimental neural bandwidth extension");
    obs_property_set_long_description(bwe,"For eligible wideband speech with a neural decoder; does not restore exact lost frequencies.");
    obs_properties_add_float_slider(p,"mix","Wet / delayed dry",0.,1.,.01);
    return p;
}
void publish(Source& f,const OpusLabStats& s,unsigned latency){
    f.encoded=s.encoded;f.lost=s.lost;f.plc=s.plc;f.fec=s.fec;f.errors=s.errors;f.bytes=s.bytes;f.latency=latency;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<Source*>(ptr);if(!f||!audio||!audio->frames)return audio;
    auto* p=f->handoff.consume();
    obs_audio_info ai{};
    if(!p||!p->engine||!obs_get_audio_info(&ai)||ai.samples_per_sec!=p->rate||
       get_audio_channels(ai.speakers)!=p->channels||!audio->data[0]||(p->channels==2&&!audio->data[1])){
        f->contiguous=false;publish(*f,{},0);return audio;
    }
    auto& engine=*p->engine;
    auto ts=audio->timestamp;
    // tolerate ordinary timestamp rounding/jitter; large gaps/rewinds
    // cannot carry old codec history into the new segment.
    bool gap=ts&&f->next_timestamp&&(ts>f->next_timestamp?ts-f->next_timestamp:f->next_timestamp-ts)>100000000ULL;
    if(p!=f->previous){f->previous=p;}
    else if(!f->contiguous||gap)engine.reset();
    f->contiguous=true;f->next_timestamp=ts?ts+uint64_t(audio->frames)*1000000000ULL/p->rate:0;
    float* planes[]={reinterpret_cast<float*>(audio->data[0]),reinterpret_cast<float*>(audio->data[1])};
    engine.process(planes,audio->frames);publish(*f,engine.stats(),engine.latency_samples());
    return audio;
}
}
extern "C" {
struct obs_source_info opus_lab_filter={
    .id="hyperdsp_opus_lab_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
