#include "framework/obs/deferred_properties.hpp"
#include <obs-module.h>
#include <jansson.h>
#include "ladspa-catalog.hpp"
#include "lv2-catalog.hpp"
#include "interop/external_inputs.hpp"
#include "interop/timeline_tempo.hpp"
#include "framework/dsp/graph_json.hpp"
#include <mutex>
#include <util/platform.h>
#include "framework/dsp/graph_monitor.hpp"
#include "framework/dsp/realtime_handoff.hpp"
#include "framework/dsp/graph_transition.hpp"
#include <cstring>
#include <cstdio>
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/effect_builder.hpp"
#endif
namespace {
using namespace hyperdsp;
constexpr const char* empty_graph=R"({"schema":1,"nodes":[],"output":-1})";
struct GraphState {
    std::unique_ptr<PreparedGraph> graph;
    ExternalInputs external;
    unsigned rate,channels;
    uint64_t revision;
    unsigned budget=0;
    GraphOutputDelay delay;
    std::unique_ptr<TimelineTempoInterest> tempo;
    unsigned latency()const{return budget?budget:graph->latency();}
    void process(float*const* p,unsigned count,unsigned frames){
        graph->process(p,count,frames);delay.process(p,count,frames);
    }
};
struct Transition final:DeferredGraphRelease {
    // Audio borrows the previous state only while Busy and while the
    // transition still requires it. For asymmetric ElasticTransition
    // PostDrain, previous is released as soon as Draining is entered.
    enum : unsigned {Idle,Busy,Draining,Finished,Released};
    std::shared_ptr<GraphState> previous;
    GraphCrossfade fade;
    std::unique_ptr<ElasticGraphCrossfade> elastic;
    std::atomic<unsigned> phase{Idle};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> old_released{false};
    Transition(std::shared_ptr<GraphState> old,unsigned warm,unsigned samples)
        :previous(std::move(old)),fade(warm,samples){}
    Transition(std::shared_ptr<GraphState> old,const GraphState& next,unsigned samples)
        :previous(std::move(old)),fade(0,0),
         elastic(std::make_unique<ElasticGraphCrossfade>(previous->latency(),next.latency(),
                 next.channels,next.rate,samples,next.rate)){}
    bool complete()const{return phase.load(std::memory_order_acquire)>=Finished;}
    bool requires_old_graph()const noexcept{
        return elastic?elastic->requires_old_graph():!complete();
    }
    bool begin()noexcept{
        unsigned expected=Idle;
        if(phase.compare_exchange_strong(expected,Busy,std::memory_order_acq_rel))return true;
        if(expected==Draining)
            return phase.compare_exchange_strong(expected,Busy,std::memory_order_acq_rel);
        return false;
    }
    void end()noexcept{
        if(cancelled.load(std::memory_order_acquire)){
            phase.store(Finished,std::memory_order_release);return;
        }
        if(elastic){
            if(elastic->complete())phase.store(Finished,std::memory_order_release);
            else if(!elastic->requires_old_graph())phase.store(Draining,std::memory_order_release);
            else phase.store(Idle,std::memory_order_release);
            return;
        }
        phase.store(fade.complete()?Finished:Idle,std::memory_order_release);
    }
    void cancel()noexcept{
        cancelled.store(true,std::memory_order_release);
        unsigned expected=Idle;
        if(!phase.compare_exchange_strong(expected,Finished,std::memory_order_acq_rel)&&expected==Draining)
            phase.compare_exchange_strong(expected,Finished,std::memory_order_acq_rel);
    }
    bool reclaim_if_ready()noexcept override{
        if(cancelled.load(std::memory_order_acquire)){
            unsigned expected=Idle;
            if(!phase.compare_exchange_strong(expected,Finished,std::memory_order_acq_rel)&&expected==Draining)
                phase.compare_exchange_strong(expected,Finished,std::memory_order_acq_rel);
        }
        const unsigned cur=phase.load(std::memory_order_acquire);
        if(cur==Released)return true;
        if(cur==Draining){
            if(!old_released.exchange(true,std::memory_order_acq_rel))previous.reset();
            return false; // keep watching until Finished so we transition cleanly to Released
        }
        unsigned finished=Finished;
        if(phase.compare_exchange_strong(finished,Released,std::memory_order_acq_rel)){
            if(!old_released.exchange(true,std::memory_order_acq_rel))previous.reset();
            return true;
        }
        return finished==Released;
    }
};
unsigned latency_budget(obs_data_t* s){return unsigned(std::clamp<int64_t>(obs_data_get_int(s,"graph_latency_samples"),0,16384));}
unsigned fade_samples(obs_data_t* s,const char* key,unsigned rate){
    return unsigned(uint64_t(rate)*std::clamp<int64_t>(obs_data_get_int(s,key),0,10000)/1000);
}
struct GraphPacket {
    std::shared_ptr<GraphState> state;
    PreparedGraph::ControlValues values;
    unsigned transition_samples=0;
    std::shared_ptr<Transition> crossfade;
    PreparedGraph::ParameterSnapshot parameters;
};
struct Source {
    // Locking: `prepare` serializes whole transactions (update, builder
    // apply/patch, preset recall) so their ordering semantics are
    // unchanged, but expensive candidate preparation runs holding only
    // `prepare`. `control` guards accepted metadata and is taken only
    // for snapshot/commit, so status/properties/save stay responsive
    // during a long prepare. Lock order is prepare -> control, never
    // the reverse; prepare is recursive because committing a builder
    // or preset transaction re-enters update() via obs_source_update.
    // Audio takes neither lock.
    std::recursive_mutex prepare;
    std::mutex control; // accepted metadata snapshot/commit; never audio
    struct Snapshot {
        std::shared_ptr<GraphState> state;
        std::shared_ptr<Transition> crossfade;
        PreparedGraph::ControlValues values{};
        PreparedGraph::ParameterSnapshot targets{};
        std::string accepted,error;
    };
    Snapshot snapshot(){
        std::lock_guard lock(control);
        return {accepted_state,crossfade,values,parameter_targets,accepted,error};
    }
    std::shared_ptr<GraphState> accepted_state;
    PreparedGraph::ControlValues values{};
    PreparedGraph::ParameterSnapshot parameter_targets{};
    std::shared_ptr<Transition> crossfade; // control owner; packets keep audio leases
    RealtimeHandoff<GraphPacket> handoff;
    std::atomic<uint64_t> revision{0};
    uint64_t applied_revision=0; // audio-only
    std::atomic<uint64_t> audio_revision{0},accepted_parameter_revision{0},elastic_fallback_revision{0};
    GraphMonitor monitor;
    std::array<obs_hotkey_id,3> hotkeys{OBS_INVALID_HOTKEY_ID,OBS_INVALID_HOTKEY_ID,OBS_INVALID_HOTKEY_ID};
    std::atomic<unsigned> last_preset{0};
    std::string accepted,error;
    obs_source_t* source=nullptr;
    // Only immutable graph metadata is inspected by the control thread.
    Parameters base_values()const{
        Parameters result;
        const auto& controls=accepted_state->graph->controls();
        for(unsigned i=0;i<controls.size();++i)result.emplace(controls[i].id,values[i]);
        return result;
    }
    bool needs_crossfade(const std::shared_ptr<GraphState>& state,unsigned rate,unsigned channels,unsigned budget,unsigned samples)const{
        return samples&&state&&state->rate==rate&&state->channels==channels&&
            state->budget==budget&&audio_revision.load(std::memory_order_acquire);
    }
    const char* crossfade_error(const Snapshot& snap,const PreparedGraph& graph,unsigned budget,bool elastic_enabled)const{
        const auto& accepted_state=snap.state;const auto& crossfade=snap.crossfade;
        if((crossfade&&!crossfade->complete())||audio_revision.load()!=accepted_state->revision)
            return "Graph transition still pending; retry after it finishes or set crossfade to zero";
        if(!accepted_state->graph->latency_known()||!graph.latency_known())
            return "Crossfade requires known output latency";
        if(accepted_state->latency()!=(budget?budget:graph.latency())){
            if(!elastic_enabled||budget)
                return "Crossfade requires equal known output latency; select a fixed latency budget or enable elastic transitions";
            if(accepted_state->latency()>ElasticGraphCrossfade::max_delta||graph.latency()>ElasticGraphCrossfade::max_delta)
                return "Elastic transition requires native latency within 16384 samples";
        }
        return nullptr;
    }
    // Commit step: caller holds `control`. Only bounded allocation and
    // handoff publication happen here; candidate preparation is done.
    void accept(std::unique_ptr<PreparedGraph> graph,ExternalInputs external,
                unsigned rate,unsigned channels,std::string raw,std::string status,
                unsigned budget,unsigned samples,bool elastic,int saved_budget=-1){
        auto next=std::make_shared<GraphState>(GraphState{std::move(graph),std::move(external),rate,channels,revision.load()+1});
        next->budget=saved_budget>=0?unsigned(saved_budget):budget;
        if(next->budget){
            if(!next->graph->latency_known()||next->graph->latency()>next->budget)
                throw std::runtime_error("Fixed latency budget requires known graph latency within the selected samples");
            next->delay.prepare(next->budget-next->graph->latency(),channels);
        }
        std::shared_ptr<Transition> fade;
        if(needs_crossfade(accepted_state,rate,channels,next->budget,samples)){
            Snapshot snap{accepted_state,crossfade,values,parameter_targets,accepted,error};
            if(auto why=crossfade_error(snap,*next->graph,next->budget,elastic))throw std::runtime_error(why);
            if(accepted_state->latency()!=next->latency())
                fade=std::make_shared<Transition>(accepted_state,*next,samples);
            else fade=std::make_shared<Transition>(accepted_state,next->latency(),samples);
        }
        if(next->graph->uses_timeline_tempo()){
            next->tempo=std::make_unique<TimelineTempoInterest>();
            next->tempo->configure(true);
        }
        auto packet=std::make_unique<GraphPacket>(GraphPacket{next,next->graph->control_snapshot(),0,fade,next->graph->parameter_snapshot()});
        if(fade)watch_graph_release(fade); // registration can fail before publication
        if(crossfade)crossfade->cancel();
        parameter_targets=packet->parameters;values=packet->values;accepted_state=std::move(next);crossfade=std::move(fade);
        accepted=std::move(raw);error=std::move(status);
        accepted_parameter_revision.store(0);revision.store(accepted_state->revision);monitor.invalidate();
        handoff.publish(std::move(packet));
    }
    bool prepare_patch(const Snapshot& snap,const std::string& raw,unsigned rate,unsigned channels,unsigned budget,
                       PreparedGraph::ParameterSnapshot& next,std::string& why)const{
        const auto& accepted_state=snap.state;
        if(accepted_state)if(auto* format=accepted_state->graph->external_failure_format()){why=std::string(format)+" processing failed; Apply to reinitialize the graph";return false;}
        if(!accepted_state||accepted_state->rate!=rate||accepted_state->channels!=channels||accepted_state->budget!=budget){
            why="Audio format or latency budget changed; Apply required";return false;
        }
        try{
            GraphSpec before,after;
            if(!graph_json::parse(snap.accepted,before,why)||!graph_json::parse(raw,after,why))return false;
            return PreparedGraph::prepare_parameter_patch(before,after,snap.targets,next,why,accepted_state->graph.get());
        }catch(const std::exception& e){why=e.what();return false;}
    }
    bool publish_patch(std::string raw,const PreparedGraph::ParameterSnapshot& next,
                       const Parameters& updates,unsigned transition_samples){
        auto targets=values;error.clear();
        if(!accepted_state->graph->resolve_values(updates,targets,error))return false;
        if(crossfade&&!crossfade->complete()){
            error="Graph crossfade still pending; retry after it finishes";return false;
        }
        if(crossfade)crossfade.reset();
        auto packet=std::make_unique<GraphPacket>(GraphPacket{accepted_state,targets,transition_samples,crossfade,next});
        // Prepare and allocate before changing accepted metadata. The complete
        // target snapshot survives skipped/coalesced packets and macro writes.
        accepted=std::move(raw);values=targets;parameter_targets=next;
        accepted_parameter_revision.store(next.revision);monitor.invalidate();handoff.publish(std::move(packet));return true;
    }
    bool update_controls(const Parameters& updates,unsigned transition_samples){
        auto next=values;
        error.clear();
        if(!accepted_state->graph->resolve_values(updates,next,error))return false;
        if(next!=values){
            if(crossfade&&crossfade->complete())crossfade.reset();
            auto packet=std::make_unique<GraphPacket>(GraphPacket{accepted_state,next,transition_samples,crossfade,parameter_targets});
            values=next;handoff.publish(std::move(packet));
        }
        return true;
    }
};
using graph_json::integer;
using graph_json::keys;
using graph_json::parse;
std::string control_key(const GraphControl& c){return "graph_control_"+c.id;}
Parameters control_values(obs_data_t* settings,const std::vector<GraphControl>& controls){
    Parameters values;
    for(auto& c:controls){
        auto key=control_key(c);
        values.emplace(c.id,obs_data_has_user_value(settings,key.c_str())?obs_data_get_double(settings,key.c_str()):c.initial);
    }
    return values;
}
constexpr const char* recovery_key="graph_last_good";
constexpr const char* recovery_budget_key="graph_last_good_latency_samples";
struct Candidate {
    std::unique_ptr<PreparedGraph> graph;
    ExternalInputs external;
};
Candidate prepare(const std::string& raw,unsigned rate,unsigned channels,obs_data_t* settings,
                  std::string& error,const Parameters* recovered=nullptr,int saved_budget=-1){
    Candidate candidate;
    GraphSpec spec;
    try{
        if(!parse(raw,spec,error))return candidate;
        std::vector<std::string> allowed;
        if(std::any_of(spec.nodes.begin(),spec.nodes.end(),[](auto& n){return n.effect.starts_with("ladspa:");}))
            for(auto& e:read_catalog())allowed.push_back("ladspa:"+e.id());
#ifdef __linux__
        if(std::any_of(spec.nodes.begin(),spec.nodes.end(),[](auto& n){return n.effect.starts_with("clap:");}))
            for(auto& id:clap_effect_allowlist())allowed.push_back(std::move(id));
        if(std::any_of(spec.nodes.begin(),spec.nodes.end(),[](auto& n){return n.effect.starts_with("lv2:");}))
            for(auto& id:lv2_effect_allowlist())allowed.push_back(std::move(id));
#endif
        if(recovered&&recovered->size()!=spec.controls.size()){
            error="Recovery control set does not match graph";return candidate;
        }
        auto values=recovered?*recovered:control_values(settings,spec.controls);
        candidate.graph=PreparedGraph::prepare(spec,rate,channels,error,allowed,values);
        const unsigned budget=saved_budget>=0?unsigned(saved_budget):latency_budget(settings);
        if(candidate.graph&&budget&&(!candidate.graph->latency_known()||candidate.graph->latency()>budget)){
            candidate.graph.reset();error="Fixed latency budget requires known graph latency within the selected samples";
        }
        if(candidate.graph)for(unsigned i=0;i<spec.routes.size();++i){
            const auto& r=spec.routes[i];
            candidate.external.configure(i,r.config.source,r.channel.c_str(),r.category.c_str());
        }
    }catch(const std::exception& ex){candidate.graph.reset();error=ex.what();}
    return candidate;
}
bool read_recovery(obs_data_t* settings,std::string& raw,Parameters& values,std::string& error,const char* record=recovery_key){
    auto* snapshot=obs_data_get_obj(settings,record);
    if(!snapshot){error="No saved accepted graph";return false;}
    std::unique_ptr<obs_data_t,decltype(&obs_data_release)> hold(snapshot,obs_data_release);
    const char* serialized=obs_data_get_json(snapshot);
    if(!serialized||std::strlen(serialized)>400000){error="Invalid recovery size";return false;}
    auto root=std::unique_ptr<json_t,decltype(&json_decref)>(json_loads(serialized,JSON_REJECT_DUPLICATES,nullptr),json_decref);
    auto* j=root.get();int schema=0;
    if(!j||!keys(j,{"schema","graph","values"})||!integer(json_object_get(j,"schema"),schema)||schema!=1){
        error="Invalid recovery schema";return false;
    }
    auto* graph=json_object_get(j,"graph");auto* controls=json_object_get(j,"values");
    if(!json_is_string(graph)||json_string_length(graph)>65536||!json_is_object(controls)||json_object_size(controls)>8){
        error="Invalid recovery graph or values";return false;
    }
    const char* key;json_t* value;
    json_object_foreach(controls,key,value){
        if(!graph_control_id(key)||!json_is_number(value)||!std::isfinite(json_number_value(value))||
           json_number_value(value)<0||json_number_value(value)>1){
            error="Invalid recovery control";return false;
        }
        values.emplace(key,json_number_value(value));
    }
    raw=json_string_value(graph);return true;
}
void write_record(obs_data_t* settings,const char* record,const std::string& graph,const Parameters& values){
    auto* snapshot=obs_data_create();auto* controls=obs_data_create();
    obs_data_set_int(snapshot,"schema",1);obs_data_set_string(snapshot,"graph",graph.c_str());
    for(auto& [key,value]:values)obs_data_set_double(controls,key.c_str(),value);
    obs_data_set_obj(snapshot,"values",controls);obs_data_release(controls);
    obs_data_set_obj(settings,record,snapshot);obs_data_release(snapshot);
}
constexpr const char* hotkey_keys[]={"hyperdsp_graph_recall_a","hyperdsp_graph_recall_b","hyperdsp_graph_toggle_ab"};
void save(void* ptr,obs_data_t* settings){
    auto* f=static_cast<Source*>(ptr);if(!f||!settings)return;
    for(unsigned i=0;i<f->hotkeys.size();++i)
        if(f->hotkeys[i]!=OBS_INVALID_HOTKEY_ID)
            if(auto* arr=obs_hotkey_save(f->hotkeys[i])){obs_data_set_array(settings,hotkey_keys[i],arr);obs_data_array_release(arr);}
    std::string graph;Parameters values;unsigned budget=0;
    {
        std::lock_guard lock(f->control);
        if(!f->accepted_state)return; // preserve an existing recovery record if neither graph could load
        graph=f->accepted;values=f->base_values();budget=f->accepted_state->budget;
    }
    write_record(settings,recovery_key,graph,values);
    obs_data_set_int(settings,recovery_budget_key,budget);
}
void load(void* ptr,obs_data_t* settings){
    auto* f=static_cast<Source*>(ptr);if(!f||!settings)return;
    for(unsigned i=0;i<f->hotkeys.size();++i)
        if(f->hotkeys[i]!=OBS_INVALID_HOTKEY_ID)
            if(auto* arr=obs_data_get_array(settings,hotkey_keys[i])){obs_hotkey_load(f->hotkeys[i],arr);obs_data_array_release(arr);}
}
void update(void* ptr,obs_data_t* settings){
    auto* f=static_cast<Source*>(ptr);if(!f)return;
    // Serialize the transaction on `prepare`; `control` is held only to
    // snapshot accepted metadata and to commit, never across prepare().
    std::lock_guard prepare_lock(f->prepare);
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return;
    const unsigned rate=ai.samples_per_sec,channels=get_audio_channels(ai.speakers);
    const std::string raw=obs_data_get_string(settings,"graph_json");
    const unsigned budget=latency_budget(settings);
    const unsigned transition=fade_samples(settings,"graph_transition_ms",rate);
    const unsigned crossfade=fade_samples(settings,"graph_crossfade_ms",rate);
    const bool elastic=obs_data_get_bool(settings,"graph_elastic_transition");
    const auto snap=f->snapshot();
    const bool has_active=bool(snap.state);
    const auto old_error=snap.error;
    auto finish=[&](bool structural=false){
        std::string current_error;
        {std::lock_guard lock(f->control);current_error=f->error;}
        const bool refresh=structural||old_error!=current_error;
        if(refresh&&f->source&&!obs_source_removed(f->source))hyperdsp::request_properties_refresh(f->source);
    };
    auto set_error=[&](const std::string& message){
        std::lock_guard lock(f->control);f->error=message;
    };
    if(has_active&&snap.accepted==raw&&snap.state->rate==rate&&snap.state->channels==channels&&snap.state->budget==budget){
        auto values=control_values(settings,snap.state->graph->controls());
        try{
            std::lock_guard lock(f->control);
            if(!f->update_controls(values,transition))blog(LOG_WARNING,"[HyperDSP Graph] Rejected control values: %s",f->error.c_str());
        }catch(const std::exception& e){set_error(e.what());blog(LOG_WARNING,"[HyperDSP Graph] Control preparation failed: %s",e.what());}
        finish();return;
    }
    std::string accepted=raw,error;
    PreparedGraph::ParameterSnapshot parameters;
    if(has_active&&snap.accepted!=raw&&f->prepare_patch(snap,raw,rate,channels,budget,parameters,error)){
        auto values=control_values(settings,snap.state->graph->controls());
        try{
            std::lock_guard lock(f->control);
            if(!f->publish_patch(raw,parameters,values,transition))
                blog(LOG_WARNING,"[HyperDSP Graph] Parameter patch rejected: %s",f->error.c_str());
        }catch(const std::exception& e){set_error(e.what());blog(LOG_WARNING,"[HyperDSP Graph] Parameter patch failed: %s",e.what());}
        finish();return;
    }
    auto next=prepare(raw,rate,channels,settings,error);
    bool recovered=false;int saved_budget=-1;
    if(!next.graph&&!has_active){
        std::string recovery_error,recovery_graph;
        Parameters values;
        if(read_recovery(settings,recovery_graph,values,recovery_error)){
            bool budget_valid=true;
            if(obs_data_has_user_value(settings,recovery_budget_key)){
                const auto saved=obs_data_get_int(settings,recovery_budget_key);
                if(saved<0||saved>16384){budget_valid=false;recovery_error="Invalid saved latency budget";}
                else saved_budget=int(saved);
            }
            if(budget_valid)next=prepare(recovery_graph,rate,channels,settings,recovery_error,&values,saved_budget);
            if(next.graph){accepted=std::move(recovery_graph);recovered=true;}
        }
        if(recovered)error="Recovered last saved accepted graph. Rejected draft: "+error;
        else error+="; recovery unavailable: "+recovery_error;
    }
    if(!next.graph){
        set_error(error);
        blog(LOG_WARNING,"[HyperDSP Graph] Rejected graph: %s",error.c_str());finish();return;
    }
    for(auto& c:next.graph->controls())obs_data_set_default_double(settings,control_key(c).c_str(),c.initial);
    bool refresh=has_active&&snap.accepted!=accepted;
    try{
        std::lock_guard lock(f->control);
        f->accept(std::move(next.graph),std::move(next.external),rate,channels,std::move(accepted),std::move(error),
                  budget,crossfade,elastic,recovered?saved_budget:-1);
    }
    catch(const std::exception& e){set_error(e.what());blog(LOG_WARNING,"[HyperDSP Graph] Publication failed: %s",e.what());finish();return;}
    if(recovered)blog(LOG_WARNING,"[HyperDSP Graph] Recovered last saved accepted graph; draft left unchanged");
    finish(refresh);
}
// Explicit builder transaction: prepare once, publish only on success.
void builder_apply(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);
    calldata_set_bool(data,"ok",false);
    const char* raw_ptr=nullptr;
    if(!f||!f->source||!calldata_get_string(data,"graph",&raw_ptr)||!raw_ptr){
        calldata_set_string(data,"status","Missing graph");return;
    }
    std::string raw(raw_ptr),error;
    bool validate_only=calldata_bool(data,"validate_only");
    std::lock_guard prepare_lock(f->prepare);
    obs_audio_info ai{};
    if(!obs_get_audio_info(&ai)){calldata_set_string(data,"status","Audio format unavailable");return;}
    auto* settings=obs_source_get_settings(f->source);
    if(!settings){calldata_set_string(data,"status","Settings unavailable");return;}
    std::unique_ptr<obs_data_t,decltype(&obs_data_release)> hold(settings,obs_data_release);
    const unsigned rate=ai.samples_per_sec,channels=get_audio_channels(ai.speakers);
    const unsigned budget=latency_budget(settings);
    const unsigned transition=fade_samples(settings,"graph_transition_ms",rate);
    const unsigned crossfade=fade_samples(settings,"graph_crossfade_ms",rate);
    const bool elastic=obs_data_get_bool(settings,"graph_elastic_transition");
    const auto snap=f->snapshot();
    PreparedGraph::ParameterSnapshot parameters;
    if(snap.accepted!=raw&&f->prepare_patch(snap,raw,rate,channels,budget,parameters,error)){
        if(snap.crossfade&&!snap.crossfade->complete()){calldata_set_string(data,"status","Graph crossfade still pending; retry after it finishes");return;}
        auto targets=control_values(settings,snap.state->graph->controls());
        auto checked=snap.values;
        if(!snap.state->graph->resolve_values(targets,checked,error)){calldata_set_string(data,"status",error.c_str());return;}
        if(!validate_only){
            try{
                std::lock_guard lock(f->control);
                if(!f->publish_patch(raw,parameters,targets,transition)){
                    calldata_set_string(data,"status",f->error.c_str());return;
                }
            }catch(const std::exception& e){calldata_set_string(data,"status",e.what());return;}
            obs_data_set_string(settings,"graph_json",raw.c_str());
            obs_source_update(f->source,settings);
        }
        calldata_set_bool(data,"ok",true);
        calldata_set_string(data,"status",validate_only?"Validated · compatible parameter patch":"Applied · DSP history retained");return;
    }
    auto next=prepare(raw,rate,channels,settings,error);
    if(!next.graph){calldata_set_string(data,"status",error.c_str());return;}
    if(budget&&(!next.graph->latency_known()||next.graph->latency()>budget)){
        calldata_set_string(data,"status","Fixed latency budget requires known graph latency within the selected samples");return;
    }
    const bool same=snap.state&&!snap.state->graph->external_failed()&&snap.accepted==raw&&snap.state->rate==rate&&
        snap.state->channels==channels&&snap.state->budget==budget;
    if(!same&&f->needs_crossfade(snap.state,rate,channels,budget,crossfade)){
        if(auto why=f->crossfade_error(snap,*next.graph,budget,elastic)){calldata_set_string(data,"status",why);return;}
    }
    std::string status="Validated · "+std::to_string(budget?budget:next.graph->latency())+" samples known latency";
    if(!next.graph->latency_known())status+="; external latency unknown";
    if(!validate_only){
        for(auto& c:next.graph->controls())obs_data_set_default_double(settings,control_key(c).c_str(),c.initial);
        try{
            std::lock_guard lock(f->control);
            if(same){
                if(!f->update_controls(control_values(settings,snap.state->graph->controls()),transition)){
                    calldata_set_string(data,"status",f->error.c_str());return;
                }
            }else f->accept(std::move(next.graph),std::move(next.external),rate,channels,raw,{},budget,crossfade,elastic);
        }
        catch(const std::exception& e){calldata_set_string(data,"status",e.what());return;}
        obs_data_set_string(settings,"graph_json",raw.c_str());
        obs_source_update(f->source,settings);
        hyperdsp::request_properties_refresh(f->source);
        status="Applied · "+status.substr(std::string("Validated · ").size());
    }
    calldata_set_bool(data,"ok",true);calldata_set_string(data,"status",status.c_str());
}
void builder_patch(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);calldata_set_bool(data,"ok",false);
    const char* raw_ptr=calldata_string(data,"graph"),*expected=calldata_string(data,"expected_graph");
    if(!f||!f->source||!raw_ptr||!expected||obs_source_removed(f->source)||!obs_source_enabled(f->source)){
        calldata_set_string(data,"status","Live target unavailable or disabled");return;
    }
    try{
        std::string raw(raw_ptr),why;
        std::lock_guard prepare_lock(f->prepare);
        obs_audio_info ai{};
        if(!obs_get_audio_info(&ai)){calldata_set_string(data,"status","Audio format unavailable");return;}
        std::unique_ptr<obs_data_t,decltype(&obs_data_release)> settings(obs_source_get_settings(f->source),obs_data_release);
        const auto snap=f->snapshot();
        if(!settings||snap.accepted!=expected||snap.accepted!=obs_data_get_string(settings.get(),"graph_json")){
            calldata_set_string(data,"status","Target changed or has a rejected draft; Load or Apply first");return;
        }
        const unsigned rate=ai.samples_per_sec,channels=get_audio_channels(ai.speakers);
        PreparedGraph::ParameterSnapshot next;
        if(!f->prepare_patch(snap,raw,rate,channels,latency_budget(settings.get()),next,why)){
            calldata_set_string(data,"status",why.c_str());return;
        }
        if(raw==snap.accepted){
            if(snap.crossfade&&!snap.crossfade->complete()){
                calldata_set_string(data,"status","Graph crossfade still pending; retry after it finishes");return;
            }
            calldata_set_bool(data,"ok",true);calldata_set_string(data,"status","Live target ready");return;
        }
        auto values=control_values(settings.get(),snap.state->graph->controls());
        {
            std::lock_guard lock(f->control);
            if(!f->publish_patch(raw,next,values,fade_samples(settings.get(),"graph_transition_ms",rate))){
                calldata_set_string(data,"status",f->error.c_str());return;
            }
        }
        obs_data_set_string(settings.get(),"graph_json",raw.c_str());
        obs_source_update(f->source,settings.get());
        calldata_set_bool(data,"ok",true);calldata_set_string(data,"status","Live parameters accepted · DSP history retained");
    }catch(const std::exception& e){calldata_set_string(data,"status",e.what());}
}
void defaults(obs_data_t* s){obs_data_set_default_string(s,"graph_json",empty_graph);obs_data_set_default_int(s,"graph_transition_ms",0);obs_data_set_default_int(s,"graph_crossfade_ms",0);obs_data_set_default_int(s,"graph_latency_samples",0);obs_data_set_default_bool(s,"graph_elastic_transition",false);}
void monitor_read(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);calldata_set_bool(data,"available",false);
    void* raw=nullptr;
    if(!f||!calldata_get_ptr(data,"frame",&raw)||!raw)return;
    auto& frame=*static_cast<GraphMonitorFrame*>(raw);
    if(frame.version!=1||frame.size!=sizeof(GraphMonitorFrame))return;
    if(!obs_source_enabled(f->source)){f->monitor.invalidate();return;}
    calldata_set_bool(data,"available",f->monitor.read(frame,os_gettime_ns()));
}
void monitor_read_v2(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);calldata_set_bool(data,"available",false);
    void* raw=nullptr;
    if(!f||!calldata_get_ptr(data,"frame",&raw)||!raw)return;
    auto& frame=*static_cast<GraphMonitorFrameV2*>(raw);
    if(frame.version!=2||frame.size!=sizeof(GraphMonitorFrameV2))return;
    if(!obs_source_enabled(f->source)){f->monitor.invalidate();return;}
    calldata_set_bool(data,"available",f->monitor.read(frame,os_gettime_ns()));
}
void monitor_read_v3(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);calldata_set_bool(data,"available",false);
    void* raw=nullptr;
    if(!f||!calldata_get_ptr(data,"frame",&raw)||!raw)return;
    auto& frame=*static_cast<GraphMonitorFrameV3*>(raw);
    if(frame.version!=3||frame.size!=sizeof(GraphMonitorFrameV3))return;
    if(!obs_source_enabled(f->source)){f->monitor.invalidate();return;}
    calldata_set_bool(data,"available",f->monitor.read(frame,os_gettime_ns()));
}
// Control-path snapshot. Pollers never wait for graph preparation, and
// the audio callback does not acquire this lock or publish new telemetry.
void graph_status(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);
    calldata_set_bool(data,"available",false);
    if(!f||!f->source)return;
    std::unique_lock control(f->control,std::try_to_lock);
    if(!control.owns_lock())return;
    const auto* state=f->accepted_state.get();
    auto* settings=obs_source_get_settings(f->source);
    const bool differs=settings&&state&&(f->accepted!=obs_data_get_string(settings,"graph_json")||
        state->budget!=latency_budget(settings));
    if(settings)obs_data_release(settings);
    obs_audio_info ai{};
    const bool format_matches=state&&obs_get_audio_info(&ai)&&ai.samples_per_sec==state->rate&&get_audio_channels(ai.speakers)==state->channels;
    calldata_set_bool(data,"has_graph",state!=nullptr);
    calldata_set_bool(data,"saved_differs",differs);
    calldata_set_bool(data,"enabled",obs_source_enabled(f->source));
    calldata_set_bool(data,"format_matches",format_matches);
    calldata_set_bool(data,"audio_adopted",state&&f->audio_revision.load(std::memory_order_acquire)==state->revision);
    calldata_set_bool(data,"crossfade_pending",f->crossfade&&!f->crossfade->complete());
    calldata_set_bool(data,"latency_known",state&&state->graph->latency_known());
    calldata_set_int(data,"sample_rate",state?state->rate:0);
    calldata_set_int(data,"latency_samples",state?state->latency():0);
    calldata_set_string(data,"accepted_graph",f->accepted.c_str());
    auto error=f->error;
    if(state&&f->elastic_fallback_revision.load(std::memory_order_acquire)==state->revision){
        if(!error.empty())error+="; ";
        error+="Elastic transition used a deadline splice; audible interruption is possible.";
    }
    if(auto* format=state?state->graph->external_failure_format():nullptr){
        if(!error.empty())error+="; ";
        error+=std::string(format)+" processing stopped; affected node is silent. Apply to reinitialize.";
    }else if(state&&state->graph->external_latency_degraded()){
        if(!error.empty())error+="; ";
        error+="External effect requested restart or changed latency; audio continues at the prepared latency. Apply to reinitialize.";
    }
    calldata_set_string(data,"last_error",error.c_str());
    calldata_set_bool(data,"available",true);
}
void discover_actions(void*,calldata_t*);
void invoke_action(void*,calldata_t*);
bool graph_preset_action(Source* f,std::string_view key,obs_properties_t* props=nullptr);
void hotkey_recall_a(void* ptr,obs_hotkey_id,obs_hotkey_t*,bool pressed){
    auto* f=static_cast<Source*>(ptr);
    if(!pressed||!f||!f->source||obs_source_removed(f->source)||!obs_source_enabled(f->source))return;
    try{graph_preset_action(f,"graph_recall_a");}catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Graph] Hotkey A failed: %s",e.what());}
}
void hotkey_recall_b(void* ptr,obs_hotkey_id,obs_hotkey_t*,bool pressed){
    auto* f=static_cast<Source*>(ptr);
    if(!pressed||!f||!f->source||obs_source_removed(f->source)||!obs_source_enabled(f->source))return;
    try{graph_preset_action(f,"graph_recall_b");}catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Graph] Hotkey B failed: %s",e.what());}
}
void hotkey_toggle_ab(void* ptr,obs_hotkey_id,obs_hotkey_t*,bool pressed){
    auto* f=static_cast<Source*>(ptr);
    if(!pressed||!f||!f->source||obs_source_removed(f->source)||!obs_source_enabled(f->source))return;
    const auto target=f->last_preset.load(std::memory_order_acquire)==0?"graph_recall_b":"graph_recall_a";
    try{graph_preset_action(f,target);}catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Graph] Hotkey A/B failed: %s",e.what());}
}
void* create(obs_data_t* s,obs_source_t* source){auto p=std::make_unique<Source>();p->source=source;proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_graph_status_v1(out bool available, out bool has_graph, out bool saved_differs, out bool enabled, out bool format_matches, out bool audio_adopted, out bool crossfade_pending, out bool latency_known, out int sample_rate, out int latency_samples, out string accepted_graph, out string last_error)",graph_status,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_graph_apply_v1(in string graph, in bool validate_only, out bool ok, out string status)",builder_apply,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_graph_patch_v1(in string expected_graph, in string graph, out bool ok, out string status)",builder_patch,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_graph_monitor_v1(in ptr frame, out bool available)",monitor_read,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_graph_monitor_v2(in ptr frame, out bool available)",monitor_read_v2,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_graph_monitor_v3(in ptr frame, out bool available)",monitor_read_v3,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void mqr_source_actions_v1(out string json)",discover_actions,p.get());proc_handler_add(obs_source_get_proc_handler(source),"void mqr_source_action_v1(string id, out bool accepted)",invoke_action,p.get());p->hotkeys[0]=obs_hotkey_register_source(source,hotkey_keys[0],"HyperDSP Graph: Recall Preset A",hotkey_recall_a,p.get());p->hotkeys[1]=obs_hotkey_register_source(source,hotkey_keys[1],"HyperDSP Graph: Recall Preset B",hotkey_recall_b,p.get());p->hotkeys[2]=obs_hotkey_register_source(source,hotkey_keys[2],"HyperDSP Graph: Toggle Preset A/B",hotkey_toggle_ab,p.get());update(p.get(),s);return p.release();}
void destroy(void* p){
    auto* f=static_cast<Source*>(p);
    if(f)for(auto& id:f->hotkeys)if(id!=OBS_INVALID_HOTKEY_ID){obs_hotkey_unregister(id);id=OBS_INVALID_HOTKEY_ID;}
    delete f;
}
const char* name(void*){return "HyperDSP Graph";}
bool restore_working_graph(obs_properties_t*,obs_property_t*,void* ptr){
    auto* f=static_cast<Source*>(ptr);if(!f||!f->source)return false;
    std::string graph;Parameters values;unsigned budget=0;
    {
        std::lock_guard lock(f->control);
        if(!f->accepted_state)return false;
        graph=f->accepted;values=f->base_values();budget=f->accepted_state->budget;
    }
    auto* settings=obs_source_get_settings(f->source);
    if(!settings)return false;
    obs_data_set_string(settings,"graph_json",graph.c_str());
    obs_data_set_int(settings,"graph_latency_samples",budget);
    for(auto& [id,value]:values)obs_data_set_double(settings,("graph_control_"+id).c_str(),value);
    obs_source_update(f->source,settings);obs_data_release(settings);
    return true;
}
// A/B snapshots are versioned complete graph definitions plus accepted
// target controls, stored with the filter. Revalidate every recall.
constexpr const char* preset_keys[]={"graph_preset_a","graph_preset_b"};
bool graph_preset_action(Source* f,std::string_view key,obs_properties_t* props){
    if(!f||!f->source)return false;
    const bool capture=key=="graph_capture_a"||key=="graph_capture_b";
    const unsigned slot=(key=="graph_capture_b"||key=="graph_recall_b"||key=="graph_clear_b")?1:0;
    auto* settings=obs_source_get_settings(f->source);
    if(!settings)return false;
    std::unique_ptr<obs_data_t,decltype(&obs_data_release)> hold(settings,obs_data_release);
    if(key=="graph_clear_a"||key=="graph_clear_b"){
        obs_data_unset_user_value(settings,preset_keys[slot]);
        if(auto* recall=props?obs_properties_get(props,slot?"graph_recall_b":"graph_recall_a"):nullptr)
            obs_property_set_enabled(recall,false);
        return true;
    }
    // Serialize with other transactions on `prepare`; recall preparation
    // runs without `control`, commit takes it briefly.
    std::lock_guard prepare_lock(f->prepare);
    const auto snap=f->snapshot();
    if(!snap.state)return false;
    if(capture){
        std::lock_guard lock(f->control);
        if(f->accepted!=obs_data_get_string(settings,"graph_json")||f->accepted_state->budget!=latency_budget(settings))return false;
        write_record(settings,preset_keys[slot],f->accepted,f->base_values());
        if(auto* recall=props?obs_properties_get(props,slot?"graph_recall_b":"graph_recall_a"):nullptr)
            obs_property_set_enabled(recall,true);
        return true;
    }
    std::string raw,error;Parameters values;
    auto set_error=[&](const std::string& message){
        std::lock_guard lock(f->control);f->error=message;
    };
    if(!read_recovery(settings,raw,values,error,preset_keys[slot])){
        set_error(error);return false;
    }
    obs_audio_info ai{};if(!obs_get_audio_info(&ai))return false;
    const unsigned rate=ai.samples_per_sec,channels=get_audio_channels(ai.speakers);
    const unsigned budget=latency_budget(settings);
    const unsigned transition=fade_samples(settings,"graph_transition_ms",rate);
    const unsigned crossfade=fade_samples(settings,"graph_crossfade_ms",rate);
    const bool elastic=obs_data_get_bool(settings,"graph_elastic_transition");
    const bool same=!snap.state->graph->external_failed()&&snap.accepted==raw&&snap.state->rate==rate&&
        snap.state->channels==channels&&snap.state->budget==budget;
    std::vector<GraphControl> controls;
    try{
        if(same){
            if(values.size()!=snap.state->graph->controls().size())return false;
            std::lock_guard lock(f->control);
            if(!f->update_controls(values,transition))return false;
            controls=f->accepted_state->graph->controls();
        }else{
            auto next=prepare(raw,rate,channels,settings,error,&values);
            if(!next.graph){set_error(error);return false;}
            std::lock_guard lock(f->control);
            f->accept(std::move(next.graph),std::move(next.external),rate,channels,raw,{},budget,crossfade,elastic);
            controls=f->accepted_state->graph->controls();
        }
    }catch(const std::exception& e){set_error(e.what());blog(LOG_WARNING,"[HyperDSP Graph] Preset rejected: %s",e.what());return false;}
    f->last_preset.store(slot,std::memory_order_release);
    obs_data_set_string(settings,"graph_json",raw.c_str());
    for(auto& c:controls){
        obs_data_set_default_double(settings,control_key(c).c_str(),c.initial);
        obs_data_set_double(settings,control_key(c).c_str(),values.at(c.id));
    }
    obs_source_update(f->source,settings);
    if(!same)hyperdsp::request_properties_refresh(f->source);
    return true;
}
bool graph_preset_button(obs_properties_t* props,obs_property_t* property,void* ptr){
    try{return graph_preset_action(static_cast<Source*>(ptr),obs_property_name(property),props);}
    catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Graph] Preset action failed: %s",e.what());return false;}
}
void discover_actions(void*,calldata_t* data){
    // Stable labels make saved bindings usable even before slots are captured.
    calldata_set_string(data,"json",R"([{"id":"recall_a","label":"Recall preset A"},{"id":"recall_b","label":"Recall preset B"}])");
}
void invoke_action(void* ptr,calldata_t* data){
    auto* f=static_cast<Source*>(ptr);
    calldata_set_bool(data,"accepted",false);
    const char* id=calldata_string(data,"id");
    if(!f||!f->source||!id||obs_source_removed(f->source)||!obs_source_enabled(f->source))return;
    try{
        const std::string_view key(id);
        if(key=="recall_a"||key=="recall_b")
            calldata_set_bool(data,"accepted",graph_preset_action(f,key=="recall_a"?"graph_recall_a":"graph_recall_b"));
    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP Graph] Native action failed: %s",e.what());}
}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
#ifdef HYPERDSP_WITH_BUILDER
    if(p)obs_properties_add_button2(props,"open_effect_builder","Open Effect Builder",[](obs_properties_t*,obs_property_t*,void* raw){
        auto* f=static_cast<Source*>(raw);
        if(f)hyperdsp::show_effect_builder(f->source);
        return false;
    },p);
#endif
    auto* summary=obs_properties_add_text(props,"graph_summary","Empty graph passes audio through. Use Effect Builder to add effects.",OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(summary,true);
    auto* advanced=obs_properties_create();
    auto* json=obs_properties_add_text(advanced,"graph_json","Effect graph (schema 1)",OBS_TEXT_MULTILINE);
    auto* transition=obs_properties_add_int_slider(advanced,"graph_transition_ms","Control transition (ms)",0,10000,10);
    obs_property_set_long_description(transition,"Fade exposed controls in the current graph over this many audio milliseconds. Zero retains existing engine smoothing.");
    auto* cross=obs_properties_add_int_slider(advanced,"graph_crossfade_ms","Graph crossfade (ms)",0,10000,10);
    obs_property_set_long_description(cross,"Crossfade structural graph changes with known latency. Requires two graphs temporarily. Zero replaces immediately.");
    auto* elastic=obs_properties_add_bool(advanced,"graph_elastic_transition","Elastic native-latency transitions (experimental)");
    obs_property_set_long_description(elastic,"Opt in for unequal known native latencies up to 16384 samples with a nonzero crossfade and no fixed budget. Warms both paths, adjusts delay with coherent splices or gentle slew, then crossfades aligned paths. A one-second adjustment deadline may cause an audible splice. No OBS-wide A/V compensation. Pending recalls are rejected.");
    auto* budget=obs_properties_add_int(advanced,"graph_latency_samples","Fixed output latency (samples, 0 = native)",0,16384,1);
    obs_property_set_long_description(budget,"Set before performance. Pads native graph output to this latency so different known-latency graphs can crossfade. Changing this setting resets the graph and changes its delay; LADSPA/LV2 latency is unknown.");
    std::string status="Native effects, gain and locally cataloged trusted LADSPA, CLAP and LV2 nodes. Faust and Csound nodes require explicit per-node trust. External latency is unknown. Invalid edits retain the active graph. Scene saves preserve its last accepted definition and base controls for recovery.";
    if(p){
        auto* f=static_cast<Source*>(p);
        std::vector<GraphControl> controls;
        bool has_graph=false,latency_known=false,elastic_pending=false;
        std::array<bool,2> preset_valid{};
        auto* settings=obs_source_get_settings(f->source);
        if(settings){
            for(unsigned i=0;i<2;++i){std::string raw,error;Parameters values;preset_valid[i]=read_recovery(settings,raw,values,error,preset_keys[i]);}
            obs_data_release(settings);
        }
        unsigned latency=0,rate=0,nodes=0;
        std::string error;
        {
            std::lock_guard lock(f->control);
            has_graph=bool(f->accepted_state);error=f->error;
            if(has_graph){
                const auto& graph=*f->accepted_state->graph;
                controls=graph.controls();latency=f->accepted_state->latency();
                elastic_pending=f->crossfade&&f->crossfade->elastic&&!f->crossfade->complete();
                if(f->elastic_fallback_revision.load(std::memory_order_acquire)==f->accepted_state->revision){
                    if(!error.empty())error+="; ";
                    error+="Elastic transition used a deadline splice; audible interruption is possible.";
                }
                auto root=std::unique_ptr<json_t,decltype(&json_decref)>(json_loads(f->accepted.c_str(),0,nullptr),json_decref);
                if(root)nodes=unsigned(json_array_size(json_object_get(root.get(),"nodes")));rate=f->accepted_state->rate;latency_known=graph.latency_known();
                if(auto* format=graph.external_failure_format()){if(!error.empty())error+="; ";error+=std::string(format)+" processing stopped; affected node is silent. Apply in Effect Builder to reinitialize.";}
                else if(graph.external_latency_degraded()){if(!error.empty())error+="; ";error+="External effect requested restart or changed latency; audio continues at the prepared latency. Apply in Effect Builder to reinitialize.";}
            }
        }
        if(has_graph){
            const auto text="Active graph: "+std::to_string(nodes)+" effect nodes"+(nodes?"":" (bypass)")+
                ". "+std::string(elastic_pending?"Transition target latency: ":"Latency: ")+std::to_string(latency)+" samples"+(latency_known?".": " (external latency unknown).");
            obs_property_set_description(summary,text.c_str());
        }else obs_property_set_description(summary,"No accepted graph; audio passes through.");
        if(!error.empty()){
            auto detail=error.substr(0,512);for(auto& ch:detail)if(ch=='<'||ch=='>')ch=' ';
            if(error.size()>512)detail+=" … (full detail in OBS log)";
            const auto text="Graph error: "+detail;
            auto* warning=obs_properties_add_text(props,"graph_error",text.c_str(),OBS_TEXT_INFO);
            obs_property_text_set_info_word_wrap(warning,true);
            obs_property_text_set_info_type(warning,OBS_TEXT_INFO_WARNING);
        }
        if(has_graph){
            auto* restore=obs_properties_add_button2(props,"restore_working_graph","Restore working graph",restore_working_graph,f);
            obs_property_set_long_description(restore,"Replace the draft, latency budget and exposed control values with the currently accepted graph. Does not rebuild an unchanged graph.");
        }
        if(has_graph){
            for(unsigned i=0;i<2;++i){
                auto* capture=obs_properties_add_button2(props,i?"graph_capture_b":"graph_capture_a",
                    i?"Capture B":"Capture A",graph_preset_button,f);
                auto* recall=obs_properties_add_button2(props,i?"graph_recall_b":"graph_recall_a",
                    i?"Recall B":"Recall A",graph_preset_button,f);
                obs_property_set_enabled(recall,preset_valid[i]);
                obs_properties_add_button2(props,i?"graph_clear_b":"graph_clear_a",i?"Clear B":"Clear A",graph_preset_button,f);
                obs_property_set_long_description(capture,"Store the accepted graph and all exposed-control targets with this filter.");
                obs_property_set_long_description(recall,"Recall the captured graph and controls. Same graph uses control transition; different graph uses graph crossfade when enabled.");
            }
        }
        for(auto& c:controls){
            auto key=control_key(c);
            auto* slider=obs_properties_add_float_slider(props,key.c_str(),c.name.c_str(),0,1,.01);
            obs_property_set_long_description(slider,"Exposed graph control: mapped to one or more internal parameters. Reactive routes add to this base value. No graph rebuild.");
        }
        if(has_graph){
            char delay[100];
            std::snprintf(delay,sizeof delay," Accepted graph latency: %.1f ms (%u samples).",rate?1000.*latency/rate:0.,latency);
            status+=delay;
            if(!latency_known)status+=" Additional external-plugin latency is unknown and uncompensated.";
        }else status+=" No accepted graph; audio passes through.";
        if(!error.empty())status+=" Last filter error: "+error;
    }
    obs_property_set_long_description(json,status.c_str());
    obs_properties_add_group(props,"graph_advanced","Advanced · Graph JSON & transitions",OBS_GROUP_NORMAL,advanced);return props;
}
obs_audio_data* process(void* ptr,obs_audio_data* audio){
    auto* f=static_cast<Source*>(ptr);if(!f||!audio)return audio;
    auto* packet=f->handoff.consume();
    if(!packet||!packet->state||packet->state->rate<8000||packet->state->rate>192000||!packet->state->channels||packet->state->channels>8){f->monitor.invalidate();return audio;}
    auto& state=*packet->state;
    auto& graph=*state.graph;
    if(f->applied_revision!=state.revision){
        f->applied_revision=state.revision;f->audio_revision.store(state.revision,std::memory_order_release);f->monitor.invalidate();
    }
    graph.apply_validated_parameters(packet->parameters);
    graph.apply_validated_controls(packet->values,packet->transition_samples);
    std::array<float*,8> p{};for(unsigned c=0;c<state.channels;++c)p[c]=reinterpret_cast<float*>(audio->data[c]);
    const float* right=state.channels==2?p[1]:nullptr;
    auto* fade=packet->crossfade.get();
    const bool elastic_pending=fade&&fade->elastic&&!fade->complete();
    if(elastic_pending)f->monitor.invalidate();
    bool capture=!elastic_pending&&state.revision==f->revision.load()&&packet->parameters.revision==f->accepted_parameter_revision.load()&&f->monitor.begin(p[0],audio->frames,state.rate,os_gettime_ns(),right);
    graph.set_profiling(capture);
    graph.external_values(state.external.snapshot());
    if(fade&&fade->begin()){
        if(fade->elastic){
            auto& el=*fade->elastic;
            GraphState* old_ptr=el.requires_old_graph()?fade->previous.get():nullptr;
            if(old_ptr)old_ptr->graph->external_values(old_ptr->external.snapshot());
            const float bpm=(state.tempo||(old_ptr&&old_ptr->tempo))?timeline_tempo_bpm():0.f;
            graph.set_transport_bpm(bpm);
            if(old_ptr)old_ptr->graph->set_transport_bpm(bpm);
            el.process(p.data(),state.channels,audio->frames,
                [&](float*const* data,unsigned count,unsigned frames){if(old_ptr)old_ptr->process(data,count,frames);},
                [&](float*const* data,unsigned count,unsigned frames){state.process(data,count,frames);});
            if(el.forced_splice())f->elastic_fallback_revision.store(state.revision,std::memory_order_release);
        }else{
            auto& old=*fade->previous;
            old.graph->external_values(old.external.snapshot());
            const float bpm=(state.tempo||old.tempo)?timeline_tempo_bpm():0.f;
            graph.set_transport_bpm(bpm);old.graph->set_transport_bpm(bpm);
            fade->fade.process(p.data(),state.channels,audio->frames,
                [&](float*const* data,unsigned count,unsigned frames){old.process(data,count,frames);},
                [&](float*const* data,unsigned count,unsigned frames){state.process(data,count,frames);});
        }
        fade->end();
    }else{if(state.tempo)graph.set_transport_bpm(timeline_tempo_bpm());state.process(p.data(),state.channels,audio->frames);}
    if(capture&&state.revision==f->revision.load()&&packet->parameters.revision==f->accepted_parameter_revision.load()){
        std::array<GraphMonitorControl,8> controls{};
        unsigned count=std::min<unsigned>(graph.controls().size(),8);
        for(unsigned i=0;i<count;++i){
            auto& id=graph.controls()[i].id;
            std::copy_n(id.data(),std::min<size_t>(id.size(),32),controls[i].id.data());
            auto& name=graph.controls()[i].name;
            std::copy_n(name.data(),std::min<size_t>(name.size(),80),controls[i].name.data());
            controls[i].base=graph.base_value(i);controls[i].effective=graph.effective_value(i);
        }
        NodeTelemetryArray nodes{};auto node_count=graph.telemetry(nodes);
        f->monitor.end(p[0],audio->frames,os_gettime_ns(),controls,count,right,nodes,node_count);
    }
    return audio;
}
}
extern "C" {
struct obs_source_info graph_filter={
    .id="hyperdsp_graph_filter",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.filter_audio=process,.save=save,.load=load
};
}
