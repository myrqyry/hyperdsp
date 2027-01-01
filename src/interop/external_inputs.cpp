#include "external_inputs.hpp"
#include "sidechain_ring.hpp"
#include "../runtime/weak-audio-tap.hpp"
#include "audience_envelope_v1.hpp"
#include "music-intent-v1.h"
#include <callback/proc.h>
#include <callback/signal.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <cstring>
#include "sight/sight_snapshot_v1.h"
#include "sight/sight_motion_v1.h"
namespace hyperdsp {
using Clock=std::chrono::steady_clock;
static uint64_t now_ms(){return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();}
// Worker owns the tap while OBS has callbacks registered. A subscription
// shares only its lifetime, never a strong reference to the OBS source.
// The source-destroy notification follows OBS's audio callback quiescence.
struct SidechainTap {
    static constexpr std::size_t ring_capacity=SidechainRing::capacity;
    std::atomic<uint64_t> snapshot{0};
    std::unique_ptr<SidechainRing> audio_ring;
    std::atomic<bool> muted{true};
    std::atomic<std::uint32_t> sample_rate{0};
    explicit SidechainTap(bool audio_rate=false){
        if(audio_rate)audio_ring=std::make_unique<SidechainRing>();
    }
    starter::runtime::WeakAudioTap binding; // exclusively controlled by poll worker
    bool tracked=false;
    static void capture(void* data,obs_source_t*,const audio_data* audio,bool muted){
        auto& tap=*static_cast<SidechainTap*>(data);
        tap.muted.store(muted||tap.binding.removed(),std::memory_order_release);
        float peak=0;
        if(!muted&&!tap.binding.removed()&&audio&&(audio->frames<=ring_capacity||!tap.audio_ring)){
            float mono[256];
            unsigned pos=0;
            while(pos<audio->frames){
                const unsigned n=std::min(256u,audio->frames-pos);
                for(unsigned i=0;i<n;++i){
                    float chosen=0,best=0;
                    for(unsigned c=0;c<MAX_AUDIO_CHANNELS;++c){
                        const auto* samples=reinterpret_cast<const float*>(audio->data[c]);
                        if(!samples)continue;
                        const float v=samples[pos+i];
                        if(std::isfinite(v)){
                            const float a=std::abs(v);
                            if(a>best){best=a;chosen=v;}
                        }
                    }
                    if(tap.audio_ring)mono[i]=chosen;
                    if(best>peak)peak=best;
                }
                if(tap.audio_ring)tap.audio_ring->write(mono,audio->timestamp,tap.sample_rate.load(std::memory_order_acquire),pos,n);
                pos+=n;
            }
        }
        tap.snapshot.store((now_ms()<<16)|uint64_t(std::lround(std::min(peak,1.f)*65535.f)),std::memory_order_release);
    }
    static bool eligible(obs_source_t* s){
        return s&&!obs_source_removed(s)&&obs_source_get_type(s)==OBS_SOURCE_TYPE_INPUT&&
            (obs_source_get_output_flags(s)&OBS_SOURCE_AUDIO);
    }
    // Acquire only a temporary strong ref. OBS serializes capture callback
    // removal against in-flight audio; a dying source instead signals after
    // clearing its capture list. Retain this tap until either path completes.
    bool detach(){
        if(!binding.detach())return false;
        muted.store(true,std::memory_order_release);
        snapshot.store(0,std::memory_order_release);
        return true;
    }
    void update(const std::string& id){
        if(audio_ring){
            obs_audio_info ai{};
            if(obs_get_audio_info(&ai))sample_rate.store(ai.samples_per_sec,std::memory_order_release);
        }
        if(binding.attached()){
            auto* ref=binding.lock_source();
            const bool keep=eligible(ref);
            if(ref)obs_source_release(ref);
            if(keep)return;
            if(!detach())return;
        }
        auto* ref=obs_get_source_by_uuid(id.c_str());
        if(eligible(ref))binding.attach(ref,capture,this);
        if(ref)obs_source_release(ref);
    }
};
struct ExternalSubscription {
    const int source;
    const std::string channel,category;
    std::atomic<uint64_t> snapshot{0};
    std::shared_ptr<SidechainTap> sidechain;
    ExternalSubscription(int s,std::string c,std::string k,bool audio_rate=false):source(s),channel(std::move(c)),category(std::move(k)),
        sidechain(s==11?std::make_shared<SidechainTap>(audio_rate):nullptr){}
};
static_assert(std::atomic<uint64_t>::is_always_lock_free&&std::atomic<bool>::is_always_lock_free);
static_assert(music_source_last-music_source_first+1==SYNAPSE_MUSIC_INTENT_FIELDS);
namespace {
std::mutex guard;
std::condition_variable wake;
std::vector<std::weak_ptr<ExternalSubscription>> jobs;
std::thread worker;
bool stopping=false;
// Deferred graph/convolution teardown runs on its own worker so a slow
// CLAP/LV2 destructor never stalls external-input polling. Jobs are weak:
// owners keep transitions alive, and unready jobs survive a stop/start
// cycle instead of being dropped.
std::mutex retire_guard;
std::condition_variable retire_wake;
std::vector<std::weak_ptr<DeferredGraphRelease>> retire_jobs;
std::thread retire_worker;
bool retire_stopping=false;
void retire_loop(){
    std::vector<std::weak_ptr<DeferredGraphRelease>> retiring;
    std::unique_lock lock(retire_guard);
    for(;;){
        if(!retire_jobs.empty()){
            retiring.insert(retiring.end(),retire_jobs.begin(),retire_jobs.end());
            retire_jobs.clear();
        }
        if(retire_stopping)break;
        if(retiring.empty()){
            retire_wake.wait(lock,[]{return retire_stopping||!retire_jobs.empty();});
            continue;
        }
        lock.unlock();
        std::erase_if(retiring,[](auto& weak){
            try{auto job=weak.lock();return !job||job->reclaim_if_ready();}
            catch(...){return true;} // a throwing teardown drops its job, never the worker
        });
        lock.lock();
        if(!retiring.empty()&&retire_jobs.empty()&&!retire_stopping)
            retire_wake.wait_for(lock,std::chrono::milliseconds(100),
                []{return retire_stopping||!retire_jobs.empty();});
    }
    // One final pass so finished transitions are reclaimed on this worker
    // before unload completes; anything still leased stays queued for the
    // next start rather than being destroyed under its audio borrower.
    lock.unlock();
    std::erase_if(retiring,[](auto& weak){
        try{auto job=weak.lock();return !job||job->reclaim_if_ready();}
        catch(...){return true;}
    });
    std::lock_guard hold(retire_guard);
    retire_jobs.insert(retire_jobs.end(),retiring.begin(),retiring.end());
}
bool producer(obs_source_t* s,int source){
    const char* id=s?obs_source_get_unversioned_id(s):nullptr;
    if(!id)return false;
    if(source==6)return !strcmp(id,"lll.sound.yamnet_classifier_source")||!strcmp(id,"lll.sound.micro_vad")||!strcmp(id,"lll.sound.crepe_pitch");
    return !strcmp(id,"lll.sight.u2net_filter");
}
struct Search{std::string uuid;int source;obs_source_t* ref=nullptr;};
void find_filter(obs_source_t*,obs_source_t* filter,void* p){
    auto& f=*static_cast<Search*>(p);
    const char* id=obs_source_get_uuid(filter);
    if(!f.ref&&id&&f.uuid==id&&producer(filter,f.source)&&obs_source_enabled(filter)&&!obs_source_removed(filter))
        f.ref=obs_source_get_ref(filter);
}
obs_source_t* resolve(const ExternalSubscription& sub){
    auto slash=sub.channel.find('/');
    if(slash==std::string::npos)return nullptr;
    auto* parent=obs_get_source_by_uuid(sub.channel.substr(0,slash).c_str());
    if(!parent)return nullptr;
    Search f{sub.channel.substr(slash+1),sub.source};
    if(obs_source_enabled(parent)&&!obs_source_removed(parent))obs_source_enum_filters(parent,find_filter,&f);
    obs_source_release(parent);
    return f.ref;
}
float read_score(const ExternalSubscription& sub){
    auto* ref=resolve(sub);if(!ref)return 0;
    calldata_t args{};
    calldata_set_string(&args,"channel",sub.channel.c_str());
    calldata_set_string(&args,"stream","category");
    calldata_set_string(&args,"category",sub.category.c_str());
    auto* handler=obs_source_get_proc_handler(ref);
    float score=0;
    if(handler&&!strcmp(obs_source_get_unversioned_id(ref),"lll.sound.crepe_pitch")){
        if(proc_handler_call(handler,"sound_signal_pitch_v1",&args)&&calldata_bool(&args,"connected")&&calldata_bool(&args,"available")){
            const auto hz=calldata_float(&args,"hz"),confidence=calldata_float(&args,"confidence");
            const bool voiced=calldata_bool(&args,"voiced");
            if(std::isfinite(hz)&&std::isfinite(confidence)&&hz>=0&&hz<=2100&&confidence>=0&&confidence<=1&&voiced==(hz>0)){
                if(sub.category=="Pitch confidence")score=float(confidence);
                else if(sub.category=="Pitch voiced")score=voiced?1.f:0.f;
                else if(sub.category=="Pitch height"&&voiced)score=float(std::clamp(std::log(hz/32.7)/std::log(2000./32.7),0.,1.));
            }
        }
    }else if(handler&&proc_handler_call(handler,"sound_signal_read_v1",&args)){
        const char* kind=calldata_string(&args,"kind");
        double value=calldata_float(&args,"score");
        if(kind&&!strcmp(kind,"classification")&&calldata_bool(&args,"connected")&&
            calldata_bool(&args,"available")&&std::isfinite(value))score=float(std::clamp(value,0.,1.));
    }
    calldata_free(&args);obs_source_release(ref);return score;
}
// The public Sight receiver is a procedure-only private instance here.
// Never attach it to a scene or request rendering/inference.
obs_source_t* tracking_reader(){
    if(!obs_source_get_display_name("lll.sight.tracking_receiver_filter"))return nullptr;
    return obs_source_create_private("lll.sight.tracking_receiver_filter","HyperDSP tracking reader",nullptr);
}
obs_data_array_t* tracking_inventory(obs_source_t* reader){
    if(!reader)return nullptr;
    auto* data=obs_data_create();
    calldata_t call{};calldata_set_ptr(&call,"inventory",data);
    auto* h=obs_source_get_proc_handler(reader);
    const bool ok=h&&proc_handler_call(h,"sight_tracking_list_v1",&call)&&obs_data_get_int(data,"version")==1;
    auto* rows=ok?obs_data_get_array(data,"channels"):nullptr;
    calldata_free(&call);obs_data_release(data);return rows;
}
// One inventory and one snapshot per channel per worker tick, not per axis.
std::array<float,3> tracking_values(obs_source_t* reader,obs_data_array_t* rows,const std::string& channel){
    std::array<float,3> values{};
    unsigned matches=0;bool allowed=false;
    if(rows){
        for(size_t i=0;i<obs_data_array_count(rows);++i){
            auto* r=obs_data_array_item(rows,i);
            if(channel==obs_data_get_string(r,"channel")){
                ++matches;
                allowed=obs_data_get_bool(r,"enabled")&&!obs_data_get_bool(r,"ambiguous")&&obs_data_get_int(r,"kind")==SIGHT_SNAPSHOT_HAND;
            }
            obs_data_release(r);
        }
    }
    if(reader&&matches==1&&allowed){
        sight_snapshot_v1 snap{};snap.abi_version=SIGHT_SNAPSHOT_ABI_V1;snap.struct_size=sizeof(snap);
        calldata_t call{};calldata_set_string(&call,"channel",channel.c_str());
        calldata_set_int(&call,"max_age_ms",500);calldata_set_ptr(&call,"snapshot",&snap);
        auto* h=obs_source_get_proc_handler(reader);
        if(h&&proc_handler_call(h,"sight_tracking_read_v1",&call)&&calldata_bool(&call,"available")&&
            snap.abi_version==SIGHT_SNAPSHOT_ABI_V1&&snap.struct_size==sizeof(snap)&&snap.sequence&&
            snap.kind==SIGHT_SNAPSHOT_HAND&&snap.source_width&&snap.source_height&&
            snap.point_count<=SIGHT_SNAPSHOT_MAX_POINTS&&snap.hands_count>0&&snap.hands_count<=SIGHT_SNAPSHOT_MAX_HANDS&&
            snap.blendshape_count<=SIGHT_SNAPSHOT_MAX_BLENDSHAPES){
            // First reported hand, not a stable handedness identity.
            const auto& wrist=snap.hands[0][0];
            if(std::isfinite(wrist.confidence)&&wrist.confidence>0){
                if(std::isfinite(wrist.x))values[0]=std::clamp(wrist.x,0.f,1.f);
                if(std::isfinite(wrist.y))values[1]=std::clamp(wrist.y,0.f,1.f);
                if(std::isfinite(snap.pinch[0])&&snap.pinch[0]>=0&&snap.pinch[0]<=1)values[2]=snap.pinch[0];
            }
        }
        calldata_free(&call);
    }
    return values;
}
float motion_value(const ExternalSubscription& sub){
    auto* ref=resolve(sub);if(!ref)return 0;
    sight_motion_v1 snap{};snap.abi_version=SIGHT_MOTION_ABI_V1;snap.struct_size=sizeof(snap);
    calldata_t call{};calldata_set_int(&call,"max_age_ms",500);calldata_set_ptr(&call,"snapshot",&snap);
    auto* h=obs_source_get_proc_handler(ref);
    bool ok=h&&proc_handler_call(h,"sight_motion_read_v1",&call)&&calldata_bool(&call,"available");
    auto w=obs_source_get_base_width(ref),height=obs_source_get_base_height(ref);
    calldata_free(&call);obs_source_release(ref);
    return ok&&snap.abi_version==SIGHT_MOTION_ABI_V1&&snap.struct_size==sizeof(snap)&&snap.sequence&&
        w&&height&&snap.source_width==w&&snap.source_height==height&&
        std::isfinite(snap.energy)&&snap.energy>=0&&snap.energy<=1?snap.energy:0.f;
}
void poll(){
    std::unique_ptr<obs_source_t,decltype(&obs_source_release)> reader(nullptr,obs_source_release);
    struct HandSample {const std::string* channel;uint64_t stamp;std::array<float,3> values;};
    std::vector<HandSample> hands;
    std::vector<std::shared_ptr<SidechainTap>> taps;
    auto nextSlow=Clock::time_point{};
    std::unique_lock lock(guard);
    try{
    while(!stopping){
        std::vector<std::shared_ptr<ExternalSubscription>> work;
        for(auto it=jobs.begin();it!=jobs.end();){
            if(auto job=it->lock()){work.push_back(std::move(job));++it;}
            else it=jobs.erase(it);
        }
        if(work.empty()&&taps.empty()){
            lock.unlock();reader.reset();lock.lock();
            wake.wait(lock,[&]{return stopping||!jobs.empty();});continue;
        }
        lock.unlock();
        // Read all requested musical lanes from one producer observation.
        // Keep its timestamp rather than extending validity on every poll.
        const bool music=std::any_of(work.begin(),work.end(),[](const auto& j){return j->source>=music_source_first;});
        if(music){
            synapse_music_intent_v1 frame{};
            auto* module=obs_get_module("timeline");
            auto read=module?reinterpret_cast<synapse_music_intent_reader_v1>(
                os_dlsym(obs_get_module_lib(module),"timeline_music_intent_v1")):nullptr;
            const bool ok=read&&read(&frame,sizeof(frame))&&synapse_music_intent_valid(&frame,os_gettime_ns());
            for(auto& job:work)if(job->source>=music_source_first){
                const auto packed=ok?(frame.timestamp_ns/1000000ULL<<16)|
                    uint64_t(std::lround(frame.levels[job->source-music_source_first]*65535.f)):0;
                job->snapshot.store(packed,std::memory_order_release);
            }
        }
        // The legacy slow provider cadence stays at 100 ms.
        // Music-only polling does not multiply classifier or Sight requests.
        if(!music||Clock::now()>=nextSlow){
            nextSlow=Clock::now()+std::chrono::milliseconds(100);
            const bool needs_hand=std::any_of(work.begin(),work.end(),[](const auto& job){
                return job->source>=8&&job->source<=10;
            });
            if(!needs_hand)reader.reset();
            else if(!reader)reader.reset(tracking_reader());
            // Start before the inventory call: a stalled inventory must not make
            // a subsequently published result appear fresh.
            const auto hand_start=now_ms();
            auto* rows=tracking_inventory(reader.get());
            hands.clear();
            for(auto& job:work){
                if(job->source>=music_source_first)continue;
                if(job->sidechain){
                    auto& tap=job->sidechain;
                    if(!tap->tracked){taps.push_back(tap);tap->tracked=true;}
                    tap->update(job->channel);
                    continue;
                }
                auto start=now_ms();
                float score=0;
                if(job->source==12){
                    // Preserve the producer clock, not the polling time. This
                    // subscription is shared across all audience routes.
                    synapse::AudienceEnvelopeV1 frame{};
                    uint64_t packed=0;
                    if(synapse::read_audience_v1(frame)){
                        packed=(frame.timestamp_ns/1000000ULL<<16)|
                            uint64_t(std::lround(frame.level*65535.f));
                    }
                    job->snapshot.store(packed,std::memory_order_release);
                    continue;
                }
                if(job->source==6)score=read_score(*job);
                else if(job->source==7)score=motion_value(*job);
                else{
                    auto it=std::find_if(hands.begin(),hands.end(),[&](const auto& h){return *h.channel==job->channel;});
                    if(it==hands.end()){
                        hands.push_back({&job->channel,hand_start,tracking_values(reader.get(),rows,job->channel)});
                        it=std::prev(hands.end());
                    }
                    score=it->values[job->source-8];start=it->stamp;
                }
                // A stalled producer cannot refresh an old read.
                auto packed=(start<<16)|uint64_t(std::lround(score*65535.f));
                job->snapshot.store(packed,std::memory_order_release);
            }
            if(rows)obs_data_array_release(rows);
            hands.clear();
            work.clear();
            for(auto it=taps.begin();it!=taps.end();){
                if(it->use_count()==1&&(*it)->detach()){(*it)->tracked=false;it=taps.erase(it);}
                else ++it;
            }
        }
        work.clear();
        lock.lock();
        wake.wait_for(lock,std::chrono::milliseconds(music?20:100));
    }
    }catch(const std::exception& e){
        // Top-level guard: log and fall through to tap cleanup rather
        // than terminating OBS from the poll worker.
        blog(LOG_WARNING,"[HyperDSP] External input polling failed: %s",e.what());
    }catch(...){
        blog(LOG_WARNING,"[HyperDSP] External input polling failed");
    }
    if(lock.owns_lock())lock.unlock();
    reader.reset();
    // Module unload must remove every live callback, or wait for the
    // host's deferred destroy signal if a source is already dying.
    for(auto& tap:taps){
        while(!tap->detach())std::this_thread::sleep_for(std::chrono::milliseconds(1));
        // Reset so a later start re-tracks (and can re-attach/detach) the
        // same subscription instead of leaving it untracked forever.
        tap->tracked=false;
    }
}
struct Choices {obs_property_t* prop;std::string saved;bool found=false;int source=6;};
void list_filter(obs_source_t* parent,obs_source_t* filter,void* p){
    auto& c=*static_cast<Choices*>(p);
    if(!producer(filter,c.source)||obs_source_removed(filter))return;
    const char* a=obs_source_get_uuid(parent),*b=obs_source_get_uuid(filter);
    if(!a||!b)return;
    std::string key=std::string(a)+"/"+b;
    std::string label=std::string(obs_source_get_name(parent))+" / "+obs_source_get_name(filter);
    if(c.source==6&&!strcmp(obs_source_get_unversioned_id(filter),"lll.sound.micro_vad"))
        label+=" (category: Voice activity)";
    if(c.source==6&&!strcmp(obs_source_get_unversioned_id(filter),"lll.sound.crepe_pitch"))
        label+=" (Pitch confidence / Pitch height / Pitch voiced)";
    if(!obs_source_enabled(parent)||!obs_source_enabled(filter))label+=" (disabled)";
    obs_property_list_add_string(c.prop,label.c_str(),key.c_str());
    c.found=c.found||key==c.saved;
}
bool list_source(void* p,obs_source_t* source){
    if(!obs_source_removed(source))obs_source_enum_filters(source,list_filter,p);
    return true;
}
}
void start_external_polling(){
    {
        std::lock_guard lock(retire_guard);
        if(!retire_worker.joinable()){
            retire_stopping=false;
            try{retire_worker=std::thread(retire_loop);}
            catch(...){retire_stopping=true;blog(LOG_WARNING,"[HyperDSP] Graph teardown worker unavailable; releases stay queued");}
        }
    }
    std::lock_guard lock(guard);
    if(!worker.joinable()){stopping=false;worker=std::thread(poll);}
}
void stop_external_polling(){
    // Join bounds: poll wakes immediately; its only unbounded wait is
    // tap detach, which waits for OBS's own capture-callback
    // quiescence/destroy signal (host-controlled, cannot be timed
    // out without risking a callback into freed state). The retire
    // join is bounded by one reclaim pass over queued jobs.
    {std::lock_guard lock(guard);stopping=true;}
    wake.notify_all();
    if(worker.joinable())worker.join();
    // Subscription weak_ptrs stay registered so existing ExternalInputs
    // resume polling after a restart; expired entries prune themselves.
    {std::lock_guard lock(retire_guard);retire_stopping=true;}
    retire_wake.notify_all();
    if(retire_worker.joinable())retire_worker.join();
}
void watch_graph_release(const std::shared_ptr<DeferredGraphRelease>& job){
    // Retained even while stopped; the next start reclaims it.
    {std::lock_guard lock(retire_guard);retire_jobs.emplace_back(job);}
    retire_wake.notify_one();
}
void ExternalInputs::configure(unsigned slot,int source,const char* channel,const char* category){
    if(slot>=slots_.size())return;
    auto& s=slots_[slot];
    std::string c=channel?channel:"",k=category?category:"";
    if(source>=12){c.clear();k.clear();}
    if(source<6||source>music_source_last||(source<12&&c.empty())||c.size()>(source>=8?96u:160u)||(source==6&&(k.empty()||k.size()>256))){s.reset();return;}
    // Only the classifier consumes a category. Sharing subscriptions
    // prevents repeated capture callbacks and polling for identical inputs.
    if(source!=6)k.clear();
    if(s&&s->source==source&&s->channel==c&&s->category==k)return;
    {
        std::lock_guard lock(guard);
        for(auto it=jobs.begin();it!=jobs.end();){
            auto existing=it->lock();
            if(!existing){it=jobs.erase(it);continue;}
            if(existing->source==source&&existing->channel==c&&existing->category==k){
                s=std::move(existing);
                return;
            }
            ++it;
        }
        s=std::make_shared<ExternalSubscription>(source,std::move(c),std::move(k));
        jobs.emplace_back(s);
    }
    wake.notify_one();
}
void ExternalInputs::configure_sidechain(const char* channel){
    std::string c=channel?channel:"";
    if(c.empty()||c.size()>160u){sidechain_.reset();return;}
    if(sidechain_&&sidechain_->channel==c)return;
    {
        std::lock_guard lock(guard);
        // Dedicated subscription (not shared across consumers) so SPSC audio_ring
        // always has a single consumer reading audio-rate samples.
        sidechain_=std::make_shared<ExternalSubscription>(11,std::move(c),std::string{},true);
        jobs.emplace_back(sidechain_);
    }
    wake.notify_one();
}
unsigned ExternalInputs::read_sidechain(float* dst,bool* available,unsigned frames,std::uint64_t timestamp,std::uint32_t rate)const noexcept{
    if(!dst||!available||!frames)return 0;
    std::fill_n(dst,frames,0.f);
    std::fill_n(available,frames,false);
    if(!sidechain_||!sidechain_->sidechain)return 0;
    auto& tap=*sidechain_->sidechain;
    if(!tap.audio_ring)return 0;
    // Removed/not yet attached: no sidechain data at all, so every
    // frame stays unmarked and the main detector takes over.
    if(tap.binding.removed()){tap.audio_ring->discard();return 0;}
    // Present but muted is a real silent signal: mark every frame so
    // the detector sees silence (a gate closes) instead of falling back.
    if(tap.muted.load(std::memory_order_acquire)){
        tap.audio_ring->discard();
        std::fill_n(available,frames,true);
        return frames;
    }
    return tap.audio_ring->read(dst,available,frames,timestamp,rate);
}
std::array<float,modulation_slots> ExternalInputs::snapshot()const{
    std::array<float,modulation_slots> result{};
    if(std::none_of(slots_.begin(),slots_.end(),[](const auto& s){return bool(s);}))return result;
    const auto now=now_ms();
    for(unsigned i=0;i<slots_.size();++i)if(slots_[i]){
        const auto& sub=*slots_[i];
        const auto v=(sub.sidechain?sub.sidechain->snapshot:sub.snapshot).load(std::memory_order_acquire),stamp=v>>16;
        const auto clock=sub.source>=12?os_gettime_ns()/1000000ULL:now;
        if(stamp&&clock>=stamp&&clock-stamp<=(sub.source>=music_source_first?99u:sub.source==12?749u:sub.sidechain?150u:500u)&&
            (!sub.sidechain||!sub.sidechain->binding.removed()))result[i]=float(v&65535)/65535.f;
    }
    return result;
}
void audio_source_choices(obs_property_t* p,const char* saved){
    if(!p)return;
    obs_property_list_clear(p);obs_property_list_add_string(p,"Choose audio source","");
    Choices c{p,saved?saved:""};
    obs_enum_sources([](void* data,obs_source_t* source){
        auto& c=*static_cast<Choices*>(data);
        if(SidechainTap::eligible(source)){
            const char* id=obs_source_get_uuid(source);
            const char* name=obs_source_get_name(source);
            if(id&&name){
                obs_property_list_add_string(c.prop,name,id);
                c.found=c.found||c.saved==id;
            }
        }
        return true;
    },&c);
    if(!c.saved.empty()&&!c.found)obs_property_list_add_string(p,"Unavailable saved audio source",c.saved.c_str());
}
void sound_channel_choices(obs_property_t* p,const char* saved){
    if(!p)return;
    obs_property_list_clear(p);obs_property_list_add_string(p,"Choose Sound signal","");
    Choices c{p,saved?saved:""};
    obs_enum_sources(list_source,&c);
    if(!c.saved.empty()&&!c.found)obs_property_list_add_string(p,"Unavailable saved Sound signal",c.saved.c_str());
}
void sight_channel_choices(obs_property_t* p,const char* saved,int source){
    if(!p)return;
    obs_property_list_clear(p);
    obs_property_list_add_string(p,source==7?"Choose Sight motion producer":"Choose Sight hand channel","");
    Choices c{p,saved?saved:"",false,source};
    if(source==7)obs_enum_sources(list_source,&c);
    else {
        auto* reader=tracking_reader();
        auto* rows=tracking_inventory(reader);
        if(rows){
            for(size_t i=0;i<obs_data_array_count(rows);++i){
                auto* r=obs_data_array_item(rows,i);
                const char* key=obs_data_get_string(r,"channel");
                if(*key&&strlen(key)<=96&&obs_data_get_int(r,"kind")==SIGHT_SNAPSHOT_HAND){
                    size_t index=obs_property_list_add_string(p,obs_data_get_string(r,"label"),key);
                    if(obs_data_get_bool(r,"ambiguous")||!obs_data_get_bool(r,"enabled"))obs_property_list_item_disable(p,index,true);
                    c.found=c.found||c.saved==key;
                }
                obs_data_release(r);
            }
            obs_data_array_release(rows);
        }
        if(reader)obs_source_release(reader);
    }
    if(!c.saved.empty()&&!c.found)obs_property_list_add_string(p,"Unavailable saved Sight input",c.saved.c_str());
}
}
