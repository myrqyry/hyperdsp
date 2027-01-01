#include "framework/obs/source_audio_pacing.hpp"
#include "clap-catalog.hpp"
#include <obs-module.h>
#include <util/platform.h>
#include "framework/dsp/song_composer.hpp"
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/song_composer_dialog.hpp"
#endif
#include <condition_variable>
#include <chrono>
#include <mutex>
#include <thread>
namespace {
using namespace hyperdsp;
using Clock=std::chrono::steady_clock;
struct Composer{
    obs_source_t* source;
    std::mutex mutex;
    std::condition_variable cv;
    Song song;
    unsigned rate=48000;
    uint64_t revision=1,command=0,patternRevision=0,mixRevision=0;
    SongPeaks meters{};
    bool patternPending=false;
    bool closing=false,ready=false,playing=false,requested=false,loop=true;
    int pattern=-1;
    unsigned bar=0,step=0,currentPattern=0;
    std::string message="Preparing instruments";
    std::array<obs_hotkey_id,3> hotkeys{OBS_INVALID_HOTKEY_ID,OBS_INVALID_HOTKEY_ID,OBS_INVALID_HOTKEY_ID};
    std::thread worker;
    explicit Composer(obs_source_t* s):source(s){}
    ~Composer(){{std::lock_guard lock(mutex);closing=true;cv.notify_all();}if(worker.joinable())worker.join();}
    bool active()const{return obs_source_active(source)&&obs_source_enabled(source)&&!obs_source_removed(source);}
    void update(obs_data_t* settings){
        Song draft;const char* data=obs_data_get_string(settings,"song");
        if(!decode_song(data,draft)){
            std::lock_guard lock(mutex);message="Invalid composition; keeping accepted song";return;
        }
        obs_audio_info info{};unsigned r=obs_get_audio_info(&info)?info.samples_per_sec:48000;
        std::lock_guard lock(mutex);
        if(song==draft&&rate==r)return;
        if(ready&&rate==r&&same_song_layout(song,draft)){
            if(song.patterns!=draft.patterns){++patternRevision;patternPending=true;}
            if(song_mix(song)!=song_mix(draft))++mixRevision;
            song=std::move(draft);message="Ready";cv.notify_all();return;
        }
        song=draft;rate=r;++revision;++command;++patternRevision;++mixRevision;meters={};patternPending=false;requested=false;ready=false;playing=false;message="Preparing instruments";cv.notify_all();
    }
    bool transport(bool play,int p,bool repeat){
        std::lock_guard lock(mutex);
        if(closing||(play&&(!active()||p< -1||p>=int(song_patterns))))return false;
        if(play&&!ready&&message!="Preparing instruments"){++revision;message="Preparing instruments";}
        requested=play;pattern=p;loop=repeat;++command;cv.notify_all();return true;
    }
    void run(){
        std::unique_ptr<SongPlayer> player;
        uint64_t applied=0,seen=0,appliedPatterns=0,appliedMix=0,timestamp=0,remainder=0;
        unsigned r=48000;
        auto next=Clock::now();bool wasActive=false;
        std::array<float,1920> left{},right{}; // 10 ms at the 192 kHz ceiling
        for(;;){
            Song draft;std::optional<SongPatterns> edits;std::optional<SongMix> mix;uint64_t rev=0,cmd=0,patrev=0,mixrev=0;bool start=false,repeat=false;int selected=-1;
            {
                std::unique_lock lock(mutex);
                if(closing)return;
                if(applied!=revision){draft=song;rev=revision;r=rate;patrev=patternRevision;mixrev=mixRevision;}
                else if(!active()||!player){
                    if(wasActive&&player){player->stop();requested=false;++command;playing=false;meters={};}
                    wasActive=false;cv.wait_for(lock,std::chrono::milliseconds(20));continue;
                }else if(Clock::now()<next){
                    cv.wait_until(lock,next);continue;
                }else{
                    cmd=command;start=requested;repeat=loop;selected=pattern;
                    if(appliedPatterns!=patternRevision){edits=song.patterns;patrev=patternRevision;}
                    if(appliedMix!=mixRevision){mix=song_mix(song);mixrev=mixRevision;}
                }
            }
            if(rev){
                std::string error;
                try{player=std::make_unique<SongPlayer>(draft,r,clap_instrument_allowlist());}
                catch(const std::exception& e){player.reset();error=e.what();}
                applied=rev;appliedPatterns=patrev;appliedMix=mixrev;wasActive=false;
                std::lock_guard lock(mutex);
                if(revision==rev){ready=bool(player);playing=false;message=ready?"Ready":error;if(!ready)requested=false;}
                continue;
            }
            unsigned frames=std::min<unsigned>(unsigned(left.size()),source_audio_frames(r));
            auto interval=std::chrono::nanoseconds(uint64_t(frames)*1000000000/r);
            const auto now=Clock::now();
            const auto pacing=hyperdsp::source_audio_pacing(wasActive,now-next,interval);
            if(pacing!=hyperdsp::SourceAudioPacing::keep){
                next=now;timestamp=os_gettime_ns();remainder=0;
                if(pacing==hyperdsp::SourceAudioPacing::restart){
                    player->stop();std::lock_guard lock(mutex);if(command==seen){requested=false;start=false;}
                }
            }
            wasActive=true;
            if(mix){player->set_mix(*mix);appliedMix=mixrev;}
            if(edits){player->replace_patterns(*edits);appliedPatterns=patrev;}
            if(cmd!=seen){if(start)player->start(selected,repeat);else player->stop();seen=cmd;}
            player->render(left.data(),right.data(),frames);
            const bool healthy=player->healthy();
            if(!healthy)player->stop();
            obs_source_audio audio{};audio.data[0]=reinterpret_cast<uint8_t*>(left.data());audio.data[1]=reinterpret_cast<uint8_t*>(right.data());
            audio.frames=frames;audio.speakers=SPEAKERS_STEREO;audio.format=AUDIO_FORMAT_FLOAT_PLANAR;audio.samples_per_sec=r;audio.timestamp=timestamp;
            bool emit=false;
            {
                std::lock_guard lock(mutex);
                emit=active()&&!closing&&revision==applied&&command==seen;
                if(emit){if(!healthy){ready=false;message="CLAP instrument stopped; Play retries initialization";}
                    playing=player->playing();bar=player->bar();step=player->step();currentPattern=player->pattern();patternPending=appliedPatterns!=patternRevision||player->patterns_pending();if(!playing){requested=false;meters={};}
                    else for(unsigned t=0;t<song_tracks;++t)for(unsigned ch=0;ch<2;++ch)
                        meters[t][ch]=std::max(player->peaks()[t][ch],meters[t][ch]*.90f);
                }
            }
            if(emit)obs_source_output_audio(source,&audio);
            const auto numer=uint64_t(frames)*1000000000+remainder;timestamp+=numer/r;remainder=numer%r;next+=interval;
        }
    }
};
void defaults(obs_data_t* s){auto song=encode_song(Song{});obs_data_set_default_string(s,"song",song.c_str());}
void update(void* p,obs_data_t* s){static_cast<Composer*>(p)->update(s);}
void transport(void* p,calldata_t* d){auto pat=calldata_int(d,"pattern");calldata_set_bool(d,"accepted",pat>=-1&&pat<int(song_patterns)&&static_cast<Composer*>(p)->transport(calldata_bool(d,"play"),int(pat),calldata_bool(d,"loop")));}
void status(void* p,calldata_t* d){
    auto& c=*static_cast<Composer*>(p);std::lock_guard lock(c.mutex);
    calldata_set_bool(d,"ready",c.ready);calldata_set_bool(d,"playing",c.playing);
    calldata_set_int(d,"bar",c.bar);calldata_set_int(d,"step",c.step);calldata_set_int(d,"pattern",c.currentPattern);calldata_set_string(d,"status",c.patternPending&&c.message=="Ready"?"Pattern edits queued":c.message.c_str());
}
void mixer_meter(void* p,calldata_t* d){
    auto& c=*static_cast<Composer*>(p);std::lock_guard lock(c.mutex);
    auto t=calldata_int(d,"track");bool ok=t>=0&&t<int(song_tracks);
    calldata_set_bool(d,"valid",ok);
    calldata_set_float(d,"left",ok?c.meters[unsigned(t)][0]:0);
    calldata_set_float(d,"right",ok?c.meters[unsigned(t)][1]:0);
}
bool is_sequencer(const Composer* p){return p&&std::string_view(obs_source_get_id(p->source))=="hyperdsp_sequencer";}
void discover(void* p,calldata_t* d){
    calldata_set_string(d,"json",is_sequencer(static_cast<Composer*>(p))?
        R"([{"id":"play_pattern","label":"Play pattern 1"},{"id":"stop_song","label":"Stop"}])":
        R"([{"id":"play_song","label":"Play song"},{"id":"stop_song","label":"Stop song"}])");
}
void action(void* p,calldata_t* d){
    const char* id=calldata_string(d,"id");std::string_view a=id?id:"";
    auto* c=static_cast<Composer*>(p);bool seq=is_sequencer(c);
    const bool play=a=="play_song"||(seq&&a=="play_pattern");
    calldata_set_bool(d,"accepted",(play||a=="stop_song")&&c->transport(play,seq&&play?0:-1,seq&&play));
}
constexpr std::array<const char*,3> hotkeyKeys={"hyperdsp_composer_play_pause","hyperdsp_composer_stop","hyperdsp_composer_restart"};
void save(void* ptr,obs_data_t* settings){
    auto* c=static_cast<Composer*>(ptr);if(!c||!settings)return;
    for(unsigned i=0;i<c->hotkeys.size();++i)
        if(c->hotkeys[i]!=OBS_INVALID_HOTKEY_ID)
            if(auto* arr=obs_hotkey_save(c->hotkeys[i])){obs_data_set_array(settings,hotkeyKeys[i],arr);obs_data_array_release(arr);}
}
void load(void* ptr,obs_data_t* settings){
    auto* c=static_cast<Composer*>(ptr);if(!c||!settings)return;
    for(unsigned i=0;i<c->hotkeys.size();++i)
        if(c->hotkeys[i]!=OBS_INVALID_HOTKEY_ID)
            if(auto* arr=obs_data_get_array(settings,hotkeyKeys[i])){obs_hotkey_load(c->hotkeys[i],arr);obs_data_array_release(arr);}
}
void* create(obs_data_t* s,obs_source_t* source){
    try{
        auto c=std::make_unique<Composer>(source);c->update(s);
        auto* proc=obs_source_get_proc_handler(source);
        proc_handler_add(proc,"void hyperdsp_composer_transport_v1(bool play, int pattern, bool loop, out bool accepted)",transport,c.get());
        proc_handler_add(proc,"void hyperdsp_composer_status_v1(out bool ready, out bool playing, out int bar, out int step, out int pattern, out string status)",status,c.get());
        proc_handler_add(proc,"void hyperdsp_composer_meter_v1(int track, out bool valid, out float left, out float right)",mixer_meter,c.get());
        proc_handler_add(proc,"void mqr_source_actions_v1(out string json)",discover,c.get());
        proc_handler_add(proc,"void mqr_source_action_v1(string id, out bool accepted)",action,c.get());
        const bool seq=is_sequencer(c.get());
        c->hotkeys[0]=obs_hotkey_register_source(source,hotkeyKeys[0],seq?"HyperDSP Sequencer: Play/Pause":"HyperDSP Composer: Play/Pause",
            [](void* data,obs_hotkey_id,obs_hotkey_t*,bool pressed){
                if(!pressed||!data)return;
                auto* comp=static_cast<Composer*>(data);
                if(!comp->source||obs_source_removed(comp->source))return;
                bool isPlaying=false;{std::lock_guard lock(comp->mutex);isPlaying=comp->playing;}
                const bool s=is_sequencer(comp);
                comp->transport(!isPlaying,s&&!isPlaying?0:-1,s&&!isPlaying);
            },c.get());
        c->hotkeys[1]=obs_hotkey_register_source(source,hotkeyKeys[1],seq?"HyperDSP Sequencer: Stop":"HyperDSP Composer: Stop",
            [](void* data,obs_hotkey_id,obs_hotkey_t*,bool pressed){
                if(!pressed||!data)return;
                auto* comp=static_cast<Composer*>(data);
                if(!comp->source||obs_source_removed(comp->source))return;
                comp->transport(false,-1,false);
            },c.get());
        c->hotkeys[2]=obs_hotkey_register_source(source,hotkeyKeys[2],seq?"HyperDSP Sequencer: Restart":"HyperDSP Composer: Restart",
            [](void* data,obs_hotkey_id,obs_hotkey_t*,bool pressed){
                if(!pressed||!data)return;
                auto* comp=static_cast<Composer*>(data);
                if(!comp->source||obs_source_removed(comp->source))return;
                const bool s=is_sequencer(comp);
                comp->transport(false,-1,false);
                comp->transport(true,s?0:-1,s);
            },c.get());
        c->worker=std::thread([p=c.get()]{try{p->run();}catch(const std::exception& e){std::lock_guard lock(p->mutex);p->ready=p->playing=false;p->message=e.what();}});
        return c.release();
    }catch(...){return nullptr;}
}
void destroy(void* ptr){
    auto* c=static_cast<Composer*>(ptr);
    if(c)for(auto& id:c->hotkeys)if(id!=OBS_INVALID_HOTKEY_ID){obs_hotkey_unregister(id);id=OBS_INVALID_HOTKEY_ID;}
    delete c;
}
void deactivate(void* p){static_cast<Composer*>(p)->transport(false,-1,false);}
const char* name(void*){return "HyperDSP Song Composer";}
const char* sequencer_name(void*){return "HyperDSP Sequencer";}

obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
    bool seq=is_sequencer(static_cast<Composer*>(p));
    obs_properties_add_text(props,"composer_hint",seq?"Four instruments · eight patterns. Edit the sequencer here.":"Arrange patterns into a song. Edit the composer here.",OBS_TEXT_INFO);
#ifdef HYPERDSP_WITH_BUILDER
    if(p)obs_properties_add_button2(props,"open_composer",seq?"Open sequencer":"Open song composer",[](obs_properties_t*,obs_property_t*,void* p){show_song_composer(static_cast<Composer*>(p)->source);return false;},p);
#endif
    if(p){
        obs_properties_add_button2(props,"play_song",seq?"Play pattern 1":"Play saved song",[](obs_properties_t*,obs_property_t*,void* p){auto* c=static_cast<Composer*>(p);c->transport(true,is_sequencer(c)?0:-1,is_sequencer(c));return false;},p);
        obs_properties_add_button2(props,"stop_song","Stop",[](obs_properties_t*,obs_property_t*,void* p){static_cast<Composer*>(p)->transport(false,-1,false);return false;},p);
    }
    return props;
}
}
extern "C" {
obs_source_info song_composer_source={
    .id="hyperdsp_song_composer",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.deactivate=deactivate,.save=save,.load=load
};
obs_source_info sequencer_source={
    .id="hyperdsp_sequencer",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=sequencer_name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.deactivate=deactivate,.save=save,.load=load
};
}
