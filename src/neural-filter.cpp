#include "effect-library.hpp"
#include "framework/obs/parameter_properties.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include "framework/dsp/graph_transition.hpp"
#include <util/platform.h>
#include "platform/native_library.hpp"
#include <mutex>
#include <chrono>
namespace {
using namespace hyperdsp;
struct Transition {
    std::shared_ptr<Neural> previous;
    GraphCrossfade fade{0,960};
    std::atomic<bool> complete{false};
    explicit Transition(std::shared_ptr<Neural> old):previous(std::move(old)){}
};
struct Packet {
    std::shared_ptr<Neural> engine;
    NeuralSettings settings;
    unsigned rate=0,channels=0;
    uint64_t generation=0,revision=0;
    std::shared_ptr<Transition> transition;
    void process(float*const* p,unsigned n,unsigned frames)const noexcept{if(engine)engine->process(p,n,frames);}
};
struct Source {
    // `prepare` serializes transactions; model load + qualification
    // trial runs holding only it. `control` is snapshot/commit only, so
    // status/properties stay responsive. Order: prepare -> control.
    std::mutex prepare;
    std::mutex control;
    obs_source_t* source=nullptr;
    Packet accepted;
    std::string path,status="Bypassed";
    RealtimeHandoff<Packet> handoff;
    uint64_t generation=0;
    std::atomic<uint64_t> audio_revision{0},stamp{0};
    std::atomic<unsigned> activity{0},activity_right{0};
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    static_assert(std::atomic<unsigned>::is_always_lock_free);
};
void defaults(obs_data_t* s){
    obs_data_set_default_int(s,"mode",0);
    obs_data_set_default_string(s,"model_path","");
    obs_parameters::defaults(s,NeuralSettings{},neural_parameters);
}
void apply(void* ptr,obs_data_t* s,bool force){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    const auto channels=get_audio_channels(ai.speakers);
    if(!channels||channels>8)return;
    std::lock_guard prepare_lock(f->prepare);
    Packet accepted;std::string accepted_path,accepted_status;
    {
        std::lock_guard lock(f->control);
        accepted=f->accepted;accepted_path=f->path;accepted_status=f->status;
    }
    try{
        NeuralSettings settings;settings.mode=unsigned(obs_data_get_int(s,"mode"));
        if(settings.mode>3)throw std::runtime_error("Unknown model selection");
        obs_parameters::read(s,settings,neural_parameters);
        const std::string path=obs_data_get_string(s,"model_path");
        Packet next=accepted;
        std::string status=accepted_status;
        const bool changed=force||next.rate!=ai.samples_per_sec||next.channels!=channels||
            next.settings.mode!=settings.mode||accepted_path!=path;
        if(changed){
            const auto adopted=f->audio_revision.load(std::memory_order_acquire);
            const bool same=next.rate==ai.samples_per_sec&&next.channels==channels;
            const bool blend=adopted&&same&&(next.engine||settings.mode||!path.empty());
            if(blend&&(adopted!=next.revision||(next.transition&&!next.transition->complete.load(std::memory_order_acquire))))
                throw std::runtime_error("Previous model change is pending; retry after it is adopted");
            next.transition=blend?std::make_shared<Transition>(next.engine):nullptr;
            ++next.revision;
            next.engine.reset();
            if(settings.mode||!path.empty()){
                if(ai.samples_per_sec!=48000)throw std::runtime_error("Model requires 48 kHz OBS audio");
                auto model=path.empty()?neural_builtin(settings.mode):load_neural_model(platform::native_path(path));
                const auto hidden=model.hidden,layers=model.layers;
                auto engine=std::make_shared<Neural>();engine->reset_model(ai.samples_per_sec,channels,settings,std::move(model));
                if(!engine->ready())throw std::runtime_error("Invalid model");
                // Qualify the actual selected channel count off audio. A measured
                // budget is a rejection guard, not a hard realtime guarantee.
                std::array<std::array<float,256>,8> audio{};
                std::array<float*,8> p{};for(unsigned c=0;c<channels;c++)p[c]=audio[c].data();
                auto trial=*engine;
                for(unsigned i=0;i<256;i++)for(unsigned c=0;c<channels;c++)audio[c][i]=.4f*std::sin(i*.07f+c*.2f);
                for(int b=0;b<2;b++)trial.process(p.data(),channels,256);
                double ms=0;
                for(int b=0;b<8;b++){
                    const auto start=std::chrono::steady_clock::now();
                    trial.process(p.data(),channels,256);
                    ms=std::max(ms,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
                }
                if(ms>256.0/48.0*.4)throw std::runtime_error("Model exceeds measured callback budget; select a smaller network");
                next.engine=std::move(engine);
                status=std::to_string(hidden)+" units, "+std::to_string(layers)+" layers; 48 kHz; measured "+std::to_string(ms)+" ms max / 256 frames";
            }else status="Bypassed";
        }else if(status.starts_with("Rejected:"))status=next.engine?"Previous accepted model active":"Bypassed";
        if(next.transition&&next.transition->complete.load(std::memory_order_acquire))next.transition.reset();
        next.rate=ai.samples_per_sec;next.channels=channels;next.settings=settings;++next.generation;
        auto packet=std::make_unique<Packet>(next);
        // Commit under `control`: bounded swap + handoff publication.
        std::lock_guard lock(f->control);
        f->accepted=std::move(next);f->path=path;f->status=std::move(status);
        f->handoff.publish(std::move(packet));
    }catch(const std::exception& e){
        std::lock_guard lock(f->control);
        f->status=std::string("Rejected: ")+e.what()+"; previous compatible processor retained";
        blog(LOG_WARNING,"[HyperDSP Neural] %s",f->status.c_str());
    }
    // Do not emit update_properties from the synchronous source update:
    // OBS 32 may destroy the WidgetInfo currently dispatching the edit.
    // Modified callbacks request a frontend-owned deferred refresh.
}
void update(void* ptr,obs_data_t* s){apply(ptr,s,false);}
void status(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);std::lock_guard lock(f->control);
    const auto stamp=f->stamp.load(std::memory_order_acquire),now=os_gettime_ns();
    const bool available=f->accepted.engine&&f->audio_revision.load(std::memory_order_acquire)==f->accepted.revision&&stamp&&now>=stamp&&now-stamp<500000000ULL;
    calldata_set_bool(data,"available",available);
    calldata_set_string(data,"status",f->status.c_str());
    calldata_set_float(data,"activity_left",available?f->activity.load(std::memory_order_relaxed)*.001:0);
    calldata_set_float(data,"activity_right",available?f->activity_right.load(std::memory_order_relaxed)*.001:0);
}
void* create(obs_data_t* s,obs_source_t* source){
    auto f=std::make_unique<Source>();update(f.get(),s);f->source=source;
    proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_neural_status_v1(out bool available, out string status, out float activity_left, out float activity_right)",status,f.get());
    return f.release();
}
bool refresh_status(obs_properties_t* props,obs_property_t*,void* ptr){
    auto* f=static_cast<Source*>(ptr);if(!f)return true;
    std::lock_guard lock(f->control);
    if(auto* label=obs_properties_get(props,"status"))obs_property_set_description(label,f->status.c_str());
    return true;
}
bool reload(obs_properties_t* props,obs_property_t* prop,void* ptr){
    auto* f=static_cast<Source*>(ptr);if(!f||!f->source)return false;
    auto* s=obs_source_get_settings(f->source);if(s){apply(f,s,true);obs_data_release(s);}return refresh_status(props,prop,ptr);
}
bool model_modified(void* ptr,obs_properties_t* props,obs_property_t* prop,obs_data_t*){return refresh_status(props,prop,ptr);}
void destroy(void* p){delete static_cast<Source*>(p);}
const char* name(void*){return "HyperDSP Neural Audio";}
obs_properties_t* properties(void* ptr){
    auto* p=obs_properties_create();
    auto* mode=obs_properties_add_list(p,"mode","NNComp model",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    add_native_modes(mode,neural_modes);
    obs_property_set_modified_callback2(mode,model_modified,ptr);
    auto* path=obs_properties_add_path(p,"model_path","Custom model (overrides preset)",OBS_PATH_FILE,"HyperDSP weights (*.hnn);;All files (*.*)",nullptr);
    obs_property_set_modified_callback2(path,model_modified,ptr);
    obs_property_set_long_description(path,"Data-only HNN1 weights. Clear this path to use a built-in model. 48 kHz only.");
    for(auto& spec:neural_parameters)obs_parameters::add(p,spec);
    std::string status="48 kHz; select an NNComp preset or HNN1 file";
    if(ptr){
        obs_properties_add_button2(p,"reload_model","Reload model",reload,ptr);
        auto* f=static_cast<Source*>(ptr);std::lock_guard lock(f->control);status=f->status;
    }
    obs_properties_add_text(p,"status",status.c_str(),OBS_TEXT_INFO);
    obs_properties_add_button2(p,"refresh_status","Refresh model status",refresh_status,ptr);
    return p;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<Source*>(ptr);if(!f||!audio)return audio;
    auto* packet=f->handoff.consume();
    if(!packet||packet->rate<8000||packet->rate>192000||!packet->channels||packet->channels>8){f->stamp.store(0,std::memory_order_release);return audio;}
    if(f->generation!=packet->generation){if(packet->engine)packet->engine->set(packet->settings);f->generation=packet->generation;}
    std::array<float*,8> p{};for(unsigned c=0;c<packet->channels;c++)p[c]=reinterpret_cast<float*>(audio->data[c]);
    auto* t=packet->transition.get();
    if(t&&!t->complete.load(std::memory_order_acquire)){
        t->fade.process(p.data(),packet->channels,audio->frames,
            [&](float*const* x,unsigned n,unsigned frames){if(t->previous)t->previous->process(x,n,frames);},
            [&](float*const* x,unsigned n,unsigned frames){packet->process(x,n,frames);});
        if(t->fade.complete())t->complete.store(true,std::memory_order_release);
    }else packet->process(p.data(),packet->channels,audio->frames);
    auto activity=[&](unsigned c){return packet->engine?unsigned(std::clamp(packet->engine->activity(c),0.f,1.f)*1000):0u;};
    f->activity.store(activity(0),std::memory_order_relaxed);
    f->activity_right.store(activity(1),std::memory_order_relaxed);
    f->audio_revision.store(packet->revision,std::memory_order_release);
    f->stamp.store(packet->engine?os_gettime_ns():0,std::memory_order_release);
    return audio;
}
}
extern "C" {obs_source_info neural_filter={.id="hyperdsp_neural_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
.get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process};}
