#include <obs-module.h>
#include "framework/dsp/opus_async.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include <atomic>
#include <mutex>
#include <cstdio>
#include <string>

namespace {
using namespace hyperdsp;
struct Prepared {
    std::unique_ptr<OpusLab> engine;
    std::unique_ptr<AsyncOpusLab> async;
    unsigned rate=0,channels=0;
    uint64_t generation=0;
};
enum class Observation : uint64_t { none, processed, unsupported, no_format, format_changed, missing_planes, no_engine };
struct Source {
    std::mutex control;
    OpusLabSettings accepted{};
    unsigned rate=0,channels=0;
    bool configured=false,accepted_async=false;
    uint64_t generation=0;
    unsigned prepared_latency=0;
    bool rejected=false;
    // One atomic publishes the latest block's generation, outcome and delay.
    // The control reader never touches the audio-owned engine.
    std::atomic<uint64_t> observed{0};
    RealtimeHandoff<Prepared> handoff;
    uint64_t previous_generation=0;
    uint64_t next_timestamp=0;
    bool contiguous=false;
    std::atomic<uint64_t> encoded{0},lost{0},plc{0},fec{0},errors{0},bytes{0},latency{0},dred{0};
    std::atomic<uint64_t> async_active{0},worker_frames{0},missed{0},dropped{0},result_drops{0},
        worker_max_ns{0},callback_max_ns{0},callback_count{0},callback_overruns{0};
};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
OpusLabSettings read(obs_data_t* s){
    OpusLabSettings c;
    c.bitrate_kbps=int(std::clamp<int64_t>(obs_data_get_int(s,"bitrate"),6,256));
    c.bandwidth=int(std::clamp<int64_t>(obs_data_get_int(s,"bandwidth"),0,3));
    c.drop_period=int(std::clamp<int64_t>(obs_data_get_int(s,"drop_period"),0,100));
    c.drop_burst=int(std::clamp<int64_t>(obs_data_get_int(s,"drop_burst"),1,99));
    c.neural=int(std::clamp<int64_t>(obs_data_get_int(s,"neural"),0,7));
    c.voice=obs_data_get_bool(s,"voice");c.fec=obs_data_get_bool(s,"fec");c.bwe=obs_data_get_bool(s,"bwe");c.dred=obs_data_get_bool(s,"dred");
    auto mix=obs_data_get_double(s,"mix");c.mix=std::isfinite(mix)?float(std::clamp(mix,0.,1.)):1.f;
    return c;
}
void defaults(obs_data_t* s){
    obs_data_set_default_int(s,"bitrate",32);obs_data_set_default_bool(s,"voice",true);
    obs_data_set_default_int(s,"drop_burst",1);obs_data_set_default_double(s,"mix",1.);
}
void update(void* ptr,obs_data_t* s){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    obs_audio_info ai{};if(!obs_get_audio_info(&ai)){
        std::lock_guard lock(f->control);f->rejected=true;return;
    }
    const auto channels=get_audio_channels(ai.speakers);
    auto cfg=read(s);
    const bool async=obs_data_get_bool(s,"async_codec");
    std::lock_guard lock(f->control);
    if(!f->rejected&&f->configured&&f->accepted==cfg&&f->accepted_async==async&&f->rate==ai.samples_per_sec&&f->channels==channels)return;
    try{
        auto p=std::make_unique<Prepared>();p->rate=ai.samples_per_sec;p->channels=channels;
        if(p->rate==48000&&(channels==1||channels==2)){
            if(async)p->async=std::make_unique<AsyncOpusLab>(channels,cfg);
            else p->engine=std::make_unique<OpusLab>(channels,cfg);
        }
        p->generation=++f->generation;
        f->prepared_latency=p->async?p->async->latency_samples():p->engine?p->engine->latency_samples():0;
        f->rejected=false;
        f->accepted_async=async;
        f->accepted=cfg;f->rate=p->rate;f->channels=channels;f->configured=true;
        f->handoff.publish(std::move(p));
    }catch(const std::exception& e){f->rejected=true;blog(LOG_WARNING,"[HyperDSP Opus Lab] Settings rejected: %s",e.what());}
}
void observe(Source& f,const Prepared* p,Observation state,unsigned delay=0) noexcept {
    f.observed.store(((p?p->generation:0)<<24)|(uint64_t(delay)<<8)|uint64_t(state),std::memory_order_relaxed);
}
struct RuntimeStatus {
    std::string state,text;
    unsigned rate=0,channels=0,prepared=0,observed=0;
    bool block_seen=false,rejected=false;
};
RuntimeStatus runtime_status(Source* f){
    RuntimeStatus r;
    if(!f){r.state="unavailable";r.text="Create the filter to inspect its runtime state.";return r;}
    std::lock_guard lock(f->control);
    r.rate=f->rate;r.channels=f->channels;r.prepared=f->prepared_latency;r.rejected=f->rejected;
    const auto word=f->observed.load(std::memory_order_relaxed);
    auto outcome=(word>>24)==f->generation?Observation(word&255):Observation::none;
    r.block_seen=outcome!=Observation::none;
    if(r.block_seen)r.observed=unsigned((word>>8)&65535);
    std::string detail;
    if(!f->configured){r.state="unavailable";detail="Audio format or codec preparation unavailable.";}
    else if(outcome==Observation::format_changed){r.state="format_changed";detail="Bypass: audio format changed; reopen settings or update the filter.";}
    else if(outcome==Observation::no_format){r.state="unavailable";detail="Bypass: audio format unavailable.";}
    else if(outcome==Observation::missing_planes){r.state="missing_planes";detail="Bypass: missing audio channel data.";}
    else if(f->rate!=48000||(f->channels!=1&&f->channels!=2)){
        r.state="unsupported_format";detail="Bypass: requires OBS audio at 48 kHz, mono or stereo. Change Settings → Audio to use Opus Lab.";
    }else if(outcome==Observation::no_engine){r.state="unavailable";detail="Bypass: no prepared codec.";}
    else if(outcome==Observation::processed){r.state="processed";detail="Last audio block: processed (worker mode may use delayed dry on a missed deadline).";}
    else{r.state="waiting";detail="Waiting for an audio block to adopt the prepared codec.";}
    char format[160];
    std::snprintf(format,sizeof format,"Prepared: %u Hz, %u channel(s), %s. Nominal delay: %.1f ms (%u samples). ",
        r.rate,r.channels,f->accepted_async?"worker":"synchronous",r.rate?1000.*r.prepared/r.rate:0.,r.prepared);
    r.text=std::string(format)+detail;
    if(r.block_seen){
        char delay[96];
        std::snprintf(delay,sizeof delay," Last block delay: %.1f ms (%u samples).",r.rate?1000.*r.observed/r.rate:0.,r.observed);
        r.text+=delay;
    }
    if(r.rejected)r.text+=" Latest settings preparation failed; previous prepared state retained.";
    r.text+=" Snapshot on open/refresh; not proof of current audio activity. No OBS-wide compensation.";
    return r;
}
void* create(obs_data_t* s,obs_source_t* ctx){
    auto f=std::make_unique<Source>();update(f.get(),s);
    proc_handler_add(obs_source_get_proc_handler(ctx),
        "void hyperdsp_opus_lab_status_v1(out string state, out string status, out int sample_rate, out int channels, out int prepared_latency_samples, out int observed_latency_samples, out bool block_seen, out bool settings_rejected)",
        [](void* p,calldata_t* c){
            auto r=runtime_status(static_cast<Source*>(p));
            calldata_set_string(c,"state",r.state.c_str());calldata_set_string(c,"status",r.text.c_str());
            calldata_set_int(c,"sample_rate",r.rate);calldata_set_int(c,"channels",r.channels);
            calldata_set_int(c,"prepared_latency_samples",r.prepared);calldata_set_int(c,"observed_latency_samples",r.observed);
            calldata_set_bool(c,"block_seen",r.block_seen);calldata_set_bool(c,"settings_rejected",r.rejected);
        },f.get());
    proc_handler_add(obs_source_get_proc_handler(ctx),
        "void hyperdsp_opus_lab_stats_v1(out int encoded, out int lost, out int plc, out int fec, out int errors, out int bytes, out int latency_samples)",
        [](void* p,calldata_t* c){
            auto& a=*static_cast<Source*>(p);
            calldata_set_int(c,"encoded",a.encoded.load());calldata_set_int(c,"lost",a.lost.load());
            calldata_set_int(c,"plc",a.plc.load());calldata_set_int(c,"fec",a.fec.load());
            calldata_set_int(c,"errors",a.errors.load());calldata_set_int(c,"bytes",a.bytes.load());
            calldata_set_int(c,"latency_samples",a.latency.load());
        },f.get());
    proc_handler_add(obs_source_get_proc_handler(ctx),"void hyperdsp_opus_lab_recovery_v1(out int dred)",
        [](void* p,calldata_t* c){calldata_set_int(c,"dred",static_cast<Source*>(p)->dred.load());},f.get());
    proc_handler_add(obs_source_get_proc_handler(ctx),
        "void hyperdsp_opus_lab_timing_v1(out bool async_active, out int worker_frames, out int missed, out int dropped, out int result_drops, out int worker_max_ns, out int callback_max_ns, out int callback_count, out int callback_overruns)",
        [](void* p,calldata_t* c){
            auto& a=*static_cast<Source*>(p);
            calldata_set_bool(c,"async_active",a.async_active.load()!=0);
            calldata_set_int(c,"worker_frames",a.worker_frames.load());
            calldata_set_int(c,"missed",a.missed.load());calldata_set_int(c,"dropped",a.dropped.load());
            calldata_set_int(c,"result_drops",a.result_drops.load());
            calldata_set_int(c,"worker_max_ns",a.worker_max_ns.load());
            calldata_set_int(c,"callback_max_ns",a.callback_max_ns.load());
            calldata_set_int(c,"callback_count",a.callback_count.load());
            calldata_set_int(c,"callback_overruns",a.callback_overruns.load());
        },f.get());
    return f.release();
}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Opus Lab";}
obs_properties_t* properties(void* data){
    auto* p=obs_properties_create();
    auto* status=obs_properties_add_text(p,"runtime_status",runtime_status(static_cast<Source*>(data)).text.c_str(),OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(status,true);
    if(data)obs_properties_add_button2(p,"runtime_refresh","Refresh runtime status",[](obs_properties_t* props,obs_property_t*,void* ptr){
        auto* status=obs_properties_get(props,"runtime_status");
        if(!status)return false;
        obs_property_set_description(status,runtime_status(static_cast<Source*>(ptr)).text.c_str());
        return true;
    },data);
    obs_properties_add_text(p,"notice","48 kHz mono/stereo only. Intentional codec delay (~46.5 ms synchronous, ~86.5 ms worker); no OBS-wide latency compensation. Settings changes and timestamp gaps re-prime the codec. Use for creative effects or speech experiments, not sample-accurate capture.",OBS_TEXT_INFO);
    auto* async=obs_properties_add_bool(p,"async_codec","Process codec on worker (adds 40 ms)");
    obs_property_set_long_description(async,"Bounded worker queues and timestamp-aligned delayed dry fallback if the result misses its presentation deadline. Existing synchronous scenes retain their original delay.");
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
    auto* dred=obs_properties_add_bool(p,"dred","Deep redundancy (DRED; adds 40 ms)");
    obs_property_set_long_description(dred,"Experimental speech recovery with three future packets; enables deep concealment, even with the conventional decoder selected. Adds 40 ms beyond the chosen synchronous/worker mode.");
    auto* bwe=obs_properties_add_bool(p,"bwe","Experimental neural bandwidth extension");
    obs_property_set_long_description(bwe,"For eligible SILK wideband speech, including the Conventional selection (BWE only). Does not restore exact lost frequencies.");
    auto* mix=obs_properties_add_float_slider(p,"mix","Wet / dry",0.,1.,.01);
    obs_property_set_long_description(mix,"Blends the codec return with latency-aligned delayed dry audio.");
    return p;
}
void publish(Source& f,const OpusLabStats& s,unsigned latency){
    f.encoded=s.encoded;f.lost=s.lost;f.plc=s.plc;f.fec=s.fec;f.errors=s.errors;f.bytes=s.bytes;f.latency=latency;f.dred=s.dred;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<Source*>(ptr);if(!f||!audio||!audio->frames)return audio;
    const auto start=std::chrono::steady_clock::now();
    auto* p=f->handoff.consume();
    obs_audio_info ai{};
    auto bypass=Observation::none;
    if(!p)bypass=Observation::no_engine;
    else if(!p->engine&&!p->async)bypass=Observation::unsupported;
    else if(!obs_get_audio_info(&ai))bypass=Observation::no_format;
    else if(ai.samples_per_sec!=p->rate||get_audio_channels(ai.speakers)!=p->channels)bypass=Observation::format_changed;
    else if(!audio->data[0]||(p->channels==2&&!audio->data[1]))bypass=Observation::missing_planes;
    if(bypass!=Observation::none){
        f->contiguous=false;f->async_active=0;publish(*f,{},0);observe(*f,p,bypass);return audio;
    }
    auto ts=audio->timestamp;
    // tolerate ordinary timestamp rounding/jitter; large gaps/rewinds
    // cannot carry old codec history into the new segment.
    bool gap=ts&&f->next_timestamp&&(ts>f->next_timestamp?ts-f->next_timestamp:f->next_timestamp-ts)>100000000ULL;
    if(p->generation!=f->previous_generation){
        f->previous_generation=p->generation;
        f->callback_count=0;f->callback_max_ns=0;f->callback_overruns=0;
        f->worker_frames=0;f->missed=0;f->dropped=0;f->result_drops=0;f->worker_max_ns=0;
    }else if(!f->contiguous||gap){
        if(p->async)p->async->reset();else p->engine->reset();
    }
    f->contiguous=true;f->next_timestamp=ts?ts+uint64_t(audio->frames)*1000000000ULL/p->rate:0;
    float* planes[]={reinterpret_cast<float*>(audio->data[0]),reinterpret_cast<float*>(audio->data[1])};
    f->async_active=p->async!=nullptr;
    if(p->async){
        p->async->process(planes,audio->frames);
        publish(*f,p->async->stats(),p->async->latency_samples());
        auto h=p->async->health();
        f->worker_frames=h.worker_frames;f->missed=h.missed;f->dropped=h.dropped;
        f->result_drops=h.result_drops;f->worker_max_ns=h.worker_max_ns;
    }else{
        p->engine->process(planes,audio->frames);
        publish(*f,p->engine->stats(),p->engine->latency_samples());
    }
    observe(*f,p,Observation::processed,p->async?p->async->latency_samples():p->engine->latency_samples());
    const auto ns=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-start).count());
    ++f->callback_count;
    if(ns>f->callback_max_ns.load())f->callback_max_ns=ns;
    if(ns>uint64_t(audio->frames)*1000000000ULL/48000)++f->callback_overruns;
    return audio;
}
}
extern "C" {
struct obs_source_info opus_lab_filter={
    .id="hyperdsp_opus_lab_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
