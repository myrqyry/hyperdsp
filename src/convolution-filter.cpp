#include "framework/obs/deferred_properties.hpp"
#include <obs-module.h>
#include "framework/dsp/convolution_wav.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include "framework/dsp/graph_transition.hpp"
#include "interop/external_inputs.hpp"
#include "platform/native_library.hpp"
#include <mutex>
namespace {
using namespace hyperdsp;
struct Path {
    std::shared_ptr<Convolution> engine;
    unsigned rate=0,channels=0;
    float mix=1,gain=1;
    void process(float*const* p,unsigned channels,unsigned frames) const noexcept {
        if(engine)engine->process(p,channels,frames,mix,gain);
    }
};
// Reuse the graph release worker: the callback only borrows an old engine
// while Busy, and destruction is exclusively on the worker/control thread.
struct Transition final:DeferredGraphRelease {
    enum : unsigned {Idle,Busy,Finished,Released};
    Path previous;
    GraphCrossfade fade;
    std::atomic<unsigned> phase{Idle};
    std::atomic<bool> cancelled{false};
    Transition(Path old,unsigned samples):previous(std::move(old)),fade(0,samples){}
    bool complete()const noexcept{return phase.load(std::memory_order_acquire)>=Finished;}
    bool begin()noexcept{
        unsigned idle=Idle;return phase.compare_exchange_strong(idle,Busy,std::memory_order_acq_rel);
    }
    void end()noexcept{
        phase.store(fade.complete()||cancelled.load(std::memory_order_acquire)?Finished:Idle,std::memory_order_release);
    }
    void cancel()noexcept{
        cancelled.store(true,std::memory_order_release);
        unsigned idle=Idle;phase.compare_exchange_strong(idle,Finished,std::memory_order_acq_rel);
    }
    bool reclaim_if_ready()noexcept override {
        if(cancelled.load(std::memory_order_acquire)){
            unsigned idle=Idle;phase.compare_exchange_strong(idle,Finished,std::memory_order_acq_rel);
        }
        unsigned finished=Finished;
        if(phase.compare_exchange_strong(finished,Released,std::memory_order_acq_rel)){
            previous.engine.reset();return true;
        }
        return finished==Released;
    }
};
struct Packet:Path {
    uint64_t revision=0;
    std::shared_ptr<Transition> transition;
};
struct Source {
    // `prepare` serializes transactions; IR load/prepare runs holding
    // only it. `control` is snapshot/commit only, so properties stay
    // responsive during a long IR prepare. Order: prepare -> control.
    std::mutex prepare;
    std::mutex control;
    obs_source_t* source=nullptr;
    std::string accepted_path,ir_summary,error;
    bool accepted_normalize=false,accepted_matrix=false;
    unsigned accepted_predelay=0;
    Packet accepted;
    std::atomic<uint64_t> audio_revision{0};
    RealtimeHandoff<Packet> handoff;
};
const char* name(void*){return "HyperDSP Convolution";}
void defaults(obs_data_t* s){
    obs_data_set_default_string(s,"ir_path","");
    obs_data_set_default_bool(s,"normalize",false);
    obs_data_set_default_bool(s,"true_stereo",false);
    obs_data_set_default_int(s,"predelay_ms",0);
    obs_data_set_default_int(s,"crossfade_ms",50);
    obs_data_set_default_double(s,"mix",1);
    obs_data_set_default_double(s,"gain_db",0);
}
void apply(void* p,obs_data_t* s,bool force_reload){
    auto* f=static_cast<Source*>(p);if(!f)return;
    std::lock_guard prepare_lock(f->prepare);
    bool refresh=false;
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    unsigned channels=get_audio_channels(ai.speakers);
    if(!channels||channels>MAX_AUDIO_CHANNELS||ai.samples_per_sec<8000||ai.samples_per_sec>192000)return;
    // Snapshot accepted metadata, then prepare without `control`.
    Packet accepted;std::string accepted_path,accepted_summary;
    bool accepted_normalize=false,accepted_matrix=false;unsigned accepted_predelay=0;
    {
        std::lock_guard lock(f->control);
        accepted=f->accepted;accepted_path=f->accepted_path;accepted_summary=f->ir_summary;
        accepted_normalize=f->accepted_normalize;
        accepted_matrix=f->accepted_matrix;accepted_predelay=f->accepted_predelay;
    }
    try{
        std::string path=obs_data_get_string(s,"ir_path");
        const bool normalize=obs_data_get_bool(s,"normalize");
        const bool matrix=obs_data_get_bool(s,"true_stereo");
        const auto predelay=unsigned(std::clamp<long long>(obs_data_get_int(s,"predelay_ms"),0,200));
        Packet next=accepted;
        std::string summary=accepted_summary;
        const bool changed=force_reload||matrix!=accepted_matrix||predelay!=accepted_predelay||
            normalize!=accepted_normalize||path!=accepted_path||next.rate!=ai.samples_per_sec||next.channels!=channels;
        if(changed){
            const auto samples=unsigned(uint64_t(ai.samples_per_sec)*std::clamp<int64_t>(obs_data_get_int(s,"crossfade_ms"),0,1000)/1000);
            const auto applied=f->audio_revision.load(std::memory_order_acquire);
            const bool same_format=next.rate==ai.samples_per_sec&&next.channels==channels;
            const bool blend=samples&&applied&&same_format&&(next.engine||!path.empty());
            if(blend&&((next.transition&&!next.transition->complete())||applied!=next.revision))
                throw std::runtime_error("IR transition pending; retry after it finishes or set crossfade to zero");
            next.transition.reset();
            if(blend)next.transition=std::make_shared<Transition>(static_cast<const Path&>(accepted),samples);
            ++next.revision;
            next.engine.reset();
            summary.clear();
            if(!path.empty()){
                auto native=platform::native_path(path);
                if(!native.is_absolute())throw std::runtime_error("Select an absolute WAV path");
                auto ir=load_convolution_wav(native,ai.samples_per_sec,channels,normalize,matrix);
                float peak=0;
                for(const auto& channel:ir)for(float value:channel)peak=std::max(peak,std::abs(value));
                summary=std::to_string(ir.size())+" IR channels, "+std::to_string(ir.front().size())+
                    " samples at "+std::to_string(ai.samples_per_sec)+" Hz; peak "+std::to_string(peak);
                next.engine=std::make_shared<Convolution>();
                next.engine->prepare(ai.samples_per_sec,channels,ir,matrix,predelay);
            }
        }
        next.rate=ai.samples_per_sec;next.channels=channels;
        double mix=obs_data_get_double(s,"mix"),db=obs_data_get_double(s,"gain_db");
        next.mix=std::isfinite(mix)?float(std::clamp(mix,0.0,1.0)):1;
        next.gain=std::isfinite(db)?float(std::pow(10.0,std::clamp(db,-60.0,12.0)/20)):1;
        if(next.transition&&next.transition->complete())next.transition.reset();
        auto packet=std::make_unique<Packet>(next);
        // Commit under `control`: bounded swap + handoff publication.
        std::lock_guard lock(f->control);
        if(changed&&next.transition)watch_graph_release(next.transition);
        if(changed&&f->accepted.transition)f->accepted.transition->cancel();
        f->accepted=std::move(next);f->accepted_path=std::move(path);f->accepted_normalize=normalize;f->accepted_matrix=matrix;f->accepted_predelay=predelay;
        refresh=changed||!f->error.empty();f->error.clear();f->ir_summary=std::move(summary);
        f->handoff.publish(std::move(packet));
    }catch(const std::exception& e){
        std::lock_guard lock(f->control);
        refresh=f->error!=e.what();f->error=e.what();
        blog(LOG_WARNING,"[HyperDSP Convolution] IR rejected; preserving last valid processor: %s",e.what());
    }
    if(refresh&&f->source)hyperdsp::request_properties_refresh(f->source);
}
void update(void* p,obs_data_t* s){apply(p,s,false);}
void* create(obs_data_t* s,obs_source_t* source){auto f=std::make_unique<Source>();update(f.get(),s);f->source=source;return f.release();}
bool reload(obs_properties_t*,obs_property_t*,void* ptr){
    auto* f=static_cast<Source*>(ptr);if(!f||!f->source)return false;
    auto* settings=obs_source_get_settings(f->source);
    if(settings){apply(f,settings,true);obs_data_release(settings);}
    return false;
}
void destroy(void* p){delete static_cast<Source*>(p);}
obs_properties_t* properties(void* ptr){
    auto* p=obs_properties_create();
    auto* ir=obs_properties_add_path(p,"ir_path","Impulse response",OBS_PATH_FILE,"WAV (*.wav *.WAV)",nullptr);
    obs_property_set_long_description(ir,"Mono or matching channel count; 8–192 kHz automatically resampled to OBS rate; PCM16/24/32 or float32; up to four seconds. Empty path bypasses.");
    auto* normalize=obs_properties_add_bool(p,"normalize","Normalize IR peak");
    obs_property_set_long_description(normalize,"Scale all IR channels together to a peak of 1; preserves relative channel levels, not loudness. Off preserves the source coefficients.");
    auto* matrix=obs_properties_add_bool(p,"true_stereo","True stereo (four-channel IR)");
    obs_property_set_long_description(matrix,"Stereo stream only. WAV channel order: L to L, L to R, R to L, R to R. Off uses independent channels.");
    auto* predelay=obs_properties_add_int_slider(p,"predelay_ms","Pre-delay",0,200,1);
    obs_property_int_set_suffix(predelay," ms");
    obs_property_set_long_description(predelay,"Wet path only. Changing this value rebuilds the IR.");
    auto* fade=obs_properties_add_int_slider(p,"crossfade_ms","IR crossfade",0,1000,5);
    obs_property_int_set_suffix(fade," ms");
    obs_property_set_long_description(fade,"Smooth IR replacement or bypass; temporarily processes two engines. Wait for a transition to finish before another replacement, or set zero for immediate replacement.");
    if(auto* f=static_cast<Source*>(ptr)){
        obs_properties_add_button2(p,"reload_ir","Reload impulse response",reload,ptr);
        std::lock_guard lock(f->control);
        std::string status=f->error.empty()?"Accepted: ":"Rejected: "+f->error+". Last accepted: ";
        status+=f->ir_summary.empty()?"Dry bypass":f->ir_summary;
        auto* info=obs_properties_add_text(p,"ir_status",status.c_str(),OBS_TEXT_INFO);
        if(!f->error.empty())obs_property_text_set_info_type(info,OBS_TEXT_INFO_WARNING);
    }
    obs_properties_add_float_slider(p,"mix","Wet / dry",0,1,.01);
    auto* gain=obs_properties_add_float_slider(p,"gain_db","Output gain",-60,12,.1);
    obs_property_float_set_suffix(gain," dB");
    return p;
}
obs_audio_data* process(void* p,obs_audio_data* audio){
    auto* f=static_cast<Source*>(p);if(!f||!audio)return audio;
    auto* state=f->handoff.consume();
    if(!state||state->rate<8000||state->rate>192000||!state->channels||state->channels>MAX_AUDIO_CHANNELS)return audio;
    std::array<float*,MAX_AUDIO_CHANNELS> planes{};
    for(unsigned c=0;c<state->channels;++c)planes[c]=reinterpret_cast<float*>(audio->data[c]);
    f->audio_revision.store(state->revision,std::memory_order_release);
    auto* fade=state->transition.get();
    if(fade&&fade->begin()){
        fade->fade.process(planes.data(),state->channels,audio->frames,
            [&](float*const* p,unsigned n,unsigned frames){fade->previous.process(p,n,frames);},
            [&](float*const* p,unsigned n,unsigned frames){state->process(p,n,frames);});
        fade->end();
    }else state->process(planes.data(),state->channels,audio->frames);
    return audio;
}
}
extern "C" {
struct obs_source_info convolution_filter={
    .id="hyperdsp_convolution_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process
};
}
