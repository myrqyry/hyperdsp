#include "framework/obs/source_audio_pacing.hpp"
#include <obs-module.h>
#include <util/platform.h>
#include "framework/dsp/wav_audio.hpp"
#include "framework/dsp/pad_slices.hpp"
#include "framework/dsp/pad_stretch.hpp"
#include "framework/dsp/pad_spectral.hpp"
#include "framework/dsp/pad_voice.hpp"
#include <tuple>
#include "interop/timeline_tempo.hpp"
#include <map>
#include <memory>
#include "platform/native_library.hpp"
#include <array>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <string>
#ifdef HYPERDSP_WITH_BUILDER
#include "ui/sound_pad_panel.hpp"
#endif
namespace {
constexpr unsigned padsPerBank=16, bankCount=4, count=padsPerBank*bankCount;
struct Playback {
    float gain=1.f;
    unsigned start=0,end=1000,choke=0,mode=0;
};
struct Preparation {unsigned percent=100,start=0,end=1000;bool seam=false;unsigned beats=0,bpm100=12000;bool operator==(const Preparation&)const=default;};
struct Hit {int velocity=0;uint64_t order=0;unsigned mode=0;double targetMs=0;uint64_t epoch=0;};
constexpr int noOwner=-1,manualOwner=-2;
using Clock=std::chrono::steady_clock;
using Paths=std::array<std::string,count>;
struct Sample {std::vector<std::vector<float>> pcm;std::string cuts;hyperdsp::PadAnalysis analysis;bool trimmed=false;};
struct PadSource {
    obs_source_t* source;
    std::mutex mutex;
    std::condition_variable cv;
    Paths paths,slicePlans;
    std::array<hyperdsp::PadAnalysis,count> analyses;
    std::array<bool,count> ready{};
    std::array<hyperdsp::PadHitQueue<Hit>,count> pending{};
    std::array<Playback,count> playback{};
    std::array<Preparation,count> preparation{};
    unsigned bank=0,quantize=0;uint64_t hitOrder=0;
    hyperdsp::TimelineTempoInterest transport;
    std::array<int,count> notes{},channels{},gateOwner{};
    int learning=-1;
    Clock::time_point learnUntil{};
    unsigned rate=48000;
    uint64_t revision=1,stopEpoch=0;
    bool closing=false;
    std::array<obs_hotkey_id,8> padHotkeys{};
    obs_hotkey_id stopHotkey=OBS_INVALID_HOTKEY_ID;
    std::thread worker;
    explicit PadSource(obs_source_t* s):source(s){gateOwner.fill(noOwner);padHotkeys.fill(OBS_INVALID_HOTKEY_ID);}
    ~PadSource(){{std::lock_guard lock(mutex);closing=true;cv.notify_all();}if(worker.joinable())worker.join();}
    bool active()const{return obs_source_active(source)&&obs_source_enabled(source)&&!obs_source_removed(source);}
    void update(obs_data_t* s){
        Paths next;
        std::array<int,count> n{},ch{};
        std::array<Playback,count> controls{};
        std::array<Preparation,count> prep{};
        for(unsigned i=0;i<count;++i)next[i]=obs_data_get_string(s,("pad_"+std::to_string(i)).c_str());
        for(unsigned i=0;i<count;++i){const auto suffix=std::to_string(i);
            n[i]=int(std::clamp<int64_t>(obs_data_get_int(s,("midi_note_"+suffix).c_str()),-1,127));
            ch[i]=int(std::clamp<int64_t>(obs_data_get_int(s,("midi_channel_"+suffix).c_str()),0,16));
            const auto g=obs_data_get_double(s,("pad_gain_"+suffix).c_str());
            auto& c=controls[i];c.gain=float(std::isfinite(g)?std::clamp(g,0.,2.):1.);
            c.start=unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_start_"+suffix).c_str()),0,999));
            c.end=unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_end_"+suffix).c_str()),c.start+1,1000));
            c.choke=unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_choke_"+suffix).c_str()),0,16));
            c.mode=unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_mode_"+suffix).c_str()),0,3));
            const unsigned percent=unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_stretch_"+suffix).c_str()),50,200));
            const bool seam=obs_data_get_bool(s,("pad_loop_seam_"+suffix).c_str());
            const auto beats=seam?unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_loop_beats_"+suffix).c_str()),0,32)):0;
            const auto bpm100=beats?unsigned(std::clamp<int64_t>(obs_data_get_int(s,("pad_loop_bpm100_"+suffix).c_str()),2000,48000)):12000;
            if(percent!=100||seam)prep[i]={percent,c.start,c.end,seam,beats,bpm100};}
        obs_audio_info ai{};unsigned r=obs_get_audio_info(&ai)?ai.samples_per_sec:48000;
        if(r<8000||r>192000)return;
        std::lock_guard lock(mutex);
        notes=n;channels=ch;playback=controls;
        const auto q=unsigned(std::clamp<int64_t>(obs_data_get_int(s,"pad_quantize"),0,3));
        if(q!=quantize){cancelQueued();quantize=q;transport.configure(q!=0);}
        auto selected=unsigned(std::clamp<int64_t>(obs_data_get_int(s,"pad_bank"),0,bankCount-1));
        if(bank!=selected){bank=selected;learning=-1;}
        if(next==paths&&r==rate&&prep==preparation)return;
        if(r!=rate){
            ready.fill(false);for(auto& q:pending)q.clear();gateOwner.fill(noOwner);
        }else{
            for(unsigned i=0;i<count;++i){
                if(next[i]!=paths[i]||prep[i]!=preparation[i]){
                    ready[i]=false;pending[i].clear();gateOwner[i]=noOwner;
                }
            }
        }
        preparation=prep;
        paths=std::move(next);rate=r;++revision;cv.notify_all();
    }
    void cancelQueued(){
        for(unsigned i=0;i<count;++i)if(!pending[i].empty()&&pending[i].front().epoch){pending[i].clear();gateOwner[i]=noOwner;}
    }
    // Called with mutex held. A gate belongs to the accepted press, not
    // the currently displayed bank or subsequently edited MIDI mapping.
    bool press(unsigned slot,int velocity,int owner){
        if(!ready[slot])return false;
        const auto mode=playback[slot].mode;
        double target=0;uint64_t epoch=0;
        if(quantize){
            hyperdsp::TimelineLaunchClock clock;
            if(!hyperdsp::timeline_launch_clock(clock))return false;
            const double beat=60000.0/clock.bpm;
            const double grid=quantize==1?beat/4:quantize==2?beat:beat*clock.beats_per_bar;
            target=(std::floor(clock.position_ms/grid)+1)*grid;
            if(clock.end_ms>0&&target>=clock.end_ms)return false;
            epoch=clock.epoch;
        }
        gateOwner[slot]=mode==1?owner:noOwner;
        // Preserve toggle parity for two identical pending presses.
        auto& queue=pending[slot];
        if(mode>=2&&!queue.empty()&&queue.back().velocity>0&&queue.back().mode==mode&&queue.back().epoch==epoch&&queue.back().targetMs==target)queue.pop_back();
        else queue.push({velocity,++hitOrder,mode,target,epoch});
        cv.notify_all();return true;
    }
    bool release(unsigned slot,int owner){
        if(gateOwner[slot]!=owner)return false;
        gateOwner[slot]=noOwner;pending[slot].push({-1,++hitOrder,1});cv.notify_all();return true;
    }
    bool trigger(int64_t pad,int64_t velocity){
        std::lock_guard lock(mutex);
        if(closing||!active()||pad<0||pad>=padsPerBank||velocity<1||velocity>127)return false;
        return press(bank*padsPerBank+unsigned(pad),int(velocity),manualOwner);
    }
    bool event(int64_t slot,int64_t velocity){
        std::lock_guard lock(mutex);
        if(closing||!active()||slot<0||slot>=count||velocity<0||velocity>127)return false;
        return velocity?press(unsigned(slot),int(velocity),manualOwner):release(unsigned(slot),manualOwner);
    }
    bool learn(int64_t pad){
        std::lock_guard lock(mutex);
        if(closing||pad< -1||pad>=int64_t(padsPerBank))return false;
        learning=pad<0?-1:int(bank*padsPerBank+pad);learnUntil=Clock::now()+std::chrono::seconds(15);return true;
    }
    int learningPad(){std::lock_guard lock(mutex);if(Clock::now()>=learnUntil)learning=-1;return learning<0?-1:learning%int(padsPerBank);}
    bool midi(int64_t status,int64_t note,int64_t velocity){
        if(status<0x80||status>=0xf0||note<0||note>127||velocity<0||velocity>127)return false;
        int learned=-1;const int channel=int(status&15)+1;
        {
            std::lock_guard lock(mutex);
            if(closing||!active())return false;
            if(Clock::now()>=learnUntil)learning=-1;
            if((status&0xf0)==0xb0&&(note==120||note==123)){for(auto& q:pending)q.clear();gateOwner.fill(noOwner);++stopEpoch;learning=-1;cv.notify_all();return true;}
            const int owner=channel*128+int(note);
            if((status&0xf0)==0x80||((status&0xf0)==0x90&&!velocity)){
                bool accepted=false;
                for(unsigned i=0;i<count;++i)if(release(i,owner))accepted=true;
                return accepted;
            }
            if((status&0xf0)!=0x90)return false;
            if(learning>=0){learned=learning;learning=-1;}
            else{
                bool accepted=false;
                for(unsigned i=bank*padsPerBank;i<(bank+1)*padsPerBank;++i)if(notes[i]==note&&(!channels[i]||channels[i]==channel)&&press(i,int(velocity),owner))accepted=true;
                if(accepted)cv.notify_all();return accepted;
            }
        }
        // Persist only the learned fields; OBS owns settings and invokes update.
        // Do not call OBS update while holding the render-state mutex.
        auto* data=obs_data_create();const auto suffix=std::to_string(learned);
        obs_data_set_int(data,("midi_note_"+suffix).c_str(),note);
        obs_data_set_int(data,("midi_channel_"+suffix).c_str(),channel);
        obs_source_update(source,data);obs_data_release(data);return true;
    }
    void stop(){std::lock_guard lock(mutex);for(auto& q:pending)q.clear();gateOwner.fill(noOwner);++stopEpoch;learning=-1;cv.notify_all();}
    void run(){
        using CacheKey=std::tuple<std::string,unsigned,unsigned,unsigned,bool,unsigned,unsigned>;
        std::array<std::shared_ptr<const Sample>,count> samples;
        std::array<bool,count> loaded{};
        Paths appliedPaths,plans;
        std::array<Preparation,count> appliedPrep{};
        std::array<hyperdsp::PadAnalysis,count> spectra;
        std::map<CacheKey,std::shared_ptr<const Sample>> cache;
        std::map<std::string,hyperdsp::PadAnalysis> analysisCache;
        std::array<size_t,count> cursor{},startFrame{},endFrame{};
        std::array<unsigned,count> voiceChoke{},voiceMode{};
        std::array<hyperdsp::PadEnvelope,count> env{};
        // One fading tail per pad so a retrigger crossfades instead of
        // stepping from the old cursor position to the new one.
        struct Tail {std::shared_ptr<const Sample> sample;size_t cursor=0,start=0,end=0;unsigned mode=0;hyperdsp::PadEnvelope env;};
        std::array<Tail,count> tails{};
        auto silenceAll=[&]{for(auto& e:env)e.silence();for(auto& t:tails){t.env.silence();t.sample.reset();}};
        auto fadeAll=[&]{for(auto& e:env)e.stop();for(auto& t:tails)t.env.stop();};
        std::array<float,1920> left{},right{};
        uint64_t applied=0,seenStop=0,timestamp=0,remainder=0;
        unsigned r=48000,appliedRate=0;bool wasActive=false;
        auto next=Clock::now();
        for(;;){
            Paths draft;std::array<Preparation,count> draftPrep{};uint64_t rev=0;std::array<Hit,count> events{};std::array<Playback,count> controls{};
            {
                std::unique_lock lock(mutex);
                if(closing)return;
                if(applied!=revision){draft=paths;draftPrep=preparation;rev=revision;r=rate;}
                else if(!active()){
                    silenceAll();for(auto& q:pending)q.clear();gateOwner.fill(noOwner);wasActive=false;
                    cv.wait_for(lock,std::chrono::milliseconds(20));continue;
                }else if(wasActive&&Clock::now()<next){cv.wait_until(lock,next);continue;}
                else{
                    if(stopEpoch!=seenStop){fadeAll();seenStop=stopEpoch;}
                    hyperdsp::TimelineLaunchClock clock;
                    const bool clockValid=quantize&&hyperdsp::timeline_launch_clock(clock);
                    for(unsigned p=0;p<count;++p){
                        if(pending[p].empty())continue;
                        const auto hit=pending[p].front();
                        if(hit.epoch){
                            if(!clockValid||clock.epoch!=hit.epoch){
                                pending[p].clear();gateOwner[p]=noOwner;continue;
                            }
                            if(clock.position_ms<hit.targetMs)continue;
                            // A delayed worker must not fire an old boundary.
                            if(clock.position_ms-hit.targetMs>50.0){
                                pending[p].clear();gateOwner[p]=noOwner;continue;
                            }
                        }
                        // One queued event per pad per block: a gate
                        // press+release tap sounds at least one block.
                        events[p]=hit;pending[p].pop_front();
                    }
                    controls=playback;
                }
            }
            if(rev){
                const bool rateChanged=r!=appliedRate;
                if(rateChanged){
                    cache.clear();analysisCache.clear();
                    samples.fill(nullptr);loaded.fill(false);
                    plans={};spectra={};
                    silenceAll();wasActive=false;
                }else{
                    for(unsigned i=0;i<count;++i){
                        if(draft[i]!=appliedPaths[i]||draftPrep[i]!=appliedPrep[i]){
                            samples[i].reset();loaded[i]=false;
                            plans[i].clear();spectra[i]={};
                            env[i].silence();tails[i].env.silence();tails[i].sample.reset();voiceChoke[i]=0;voiceMode[i]=0;cursor[i]=startFrame[i]=endFrame[i]=0;
                        }
                    }
                    // Retain only samples and analyses still needed by unchanged or incoming slots.
                    for(auto it=cache.begin();it!=cache.end();){
                        bool used=false;
                        for(unsigned i=0;i<count;++i){
                            const auto& p=draftPrep[i];
                            if(!draft[i].empty()&&it->first==CacheKey(draft[i],p.percent,p.start,p.end,p.seam,p.beats,p.bpm100)){used=true;break;}
                        }
                        if(!used)it=cache.erase(it);else ++it;
                    }
                    for(auto it=analysisCache.begin();it!=analysisCache.end();){
                        bool used=false;
                        for(unsigned i=0;i<count;++i)if(draft[i]==it->first){used=true;break;}
                        if(!used)it=analysisCache.erase(it);else ++it;
                    }
                }
                size_t bytes=0;
                for(const auto& [k,smp]:cache)if(smp)bytes+=smp->pcm.size()*smp->pcm[0].size()*sizeof(float);
                bool interrupted=false;
                for(unsigned i=0;i<count;++i){
                    if(!rateChanged&&draft[i]==appliedPaths[i]&&draftPrep[i]==appliedPrep[i])continue;
                    if(draft[i].empty())continue;
                    {std::lock_guard lock(mutex);if(closing||revision!=rev){interrupted=true;break;}}
                    const auto& prep=draftPrep[i];
                    auto [entry,inserted]=cache.try_emplace(CacheKey(draft[i],prep.percent,prep.start,prep.end,prep.seam,prep.beats,prep.bpm100),nullptr);
                    if(!inserted){samples[i]=entry->second;loaded[i]=bool(samples[i]);if(samples[i]){plans[i]=samples[i]->cuts;spectra[i]=samples[i]->analysis;}continue;}
                    try{
                        auto pcm=hyperdsp::load_bounded_wav(hyperdsp::platform::native_path(draft[i]),r,2,false,false,false);
                        const auto cuts=hyperdsp::pad_slice_cuts(pcm,r);
                        auto [analysis,firstAnalysis]=analysisCache.try_emplace(draft[i]);
                        if(firstAnalysis){
                            // A failed optional analysis must not prevent ordinary playback.
                            try{analysis->second=hyperdsp::pad_analyze(pcm,r);}
                            catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP] Pad spectral analysis: %s",e.what());}
                            try{analysis->second.loop=hyperdsp::pad_find_loop(pcm,r);}
                            catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP] Pad loop analysis: %s",e.what());}
                        }
                        auto preparedAnalysis=analysis->second;
                        if(prep.seam){
                            if(prep.beats){
                                pcm=hyperdsp::pad_beat_region_pcm(pcm,r,prep.start,prep.end,prep.beats,prep.bpm100,64*1024*1024-bytes);
                                preparedAnalysis.loop=hyperdsp::pad_find_loop(pcm,r,hyperdsp::pad_beat_period(r,prep.beats,prep.bpm100));
                            }else if(prep.percent!=100||prep.start!=0||prep.end!=1000){
                                pcm=hyperdsp::pad_loop_region_pcm(std::move(pcm),r,prep.start,prep.end,prep.percent,64*1024*1024-bytes);
                                preparedAnalysis.loop=hyperdsp::pad_find_loop(pcm,r);
                            }
                            if(!preparedAnalysis.loop.valid())
                                throw std::runtime_error("No suitable seam for prepared region; disable prepared loop to recover");
                            pcm=hyperdsp::pad_render_loop(pcm,preparedAnalysis.loop,64*1024*1024-bytes);
                        }else if(prep.percent!=100){
                            const auto size=pcm[0].size();
                            const auto start=size*prep.start/1000;
                            const auto end=std::clamp(size*prep.end/1000,start+1,size);
                            pcm=hyperdsp::pad_stretch_pcm(pcm,r,start,end,prep.percent,64*1024*1024-bytes);
                        }
                        size_t n=pcm.size()*pcm[0].size()*sizeof(float);
                        if(n<=64*1024*1024-bytes){
                            auto sample=std::make_shared<Sample>();
                            sample->cuts=cuts;sample->analysis=std::move(preparedAnalysis);sample->trimmed=prep.percent!=100||prep.seam;
                            sample->pcm=std::move(pcm);bytes+=n;entry->second=sample;
                            samples[i]=std::move(sample);loaded[i]=true;plans[i]=samples[i]->cuts;spectra[i]=samples[i]->analysis;
                        }
                    }catch(const std::exception& e){blog(LOG_WARNING,"[HyperDSP] Pad %u: %s",i+1,e.what());}
                }
                if(!interrupted){
                    applied=rev;appliedPaths=std::move(draft);appliedPrep=draftPrep;appliedRate=r;
                    std::lock_guard lock(mutex);
                    if(revision==rev){ready=loaded;slicePlans=plans;analyses=spectra;}
                }
                continue;
            }
            // 2 ms blocks: hit quantization ~2 ms instead of 10 ms.
            const unsigned frames=std::max(1u,r/500);
            const auto interval=std::chrono::nanoseconds(uint64_t(frames)*1000000000/r);
            const auto now=Clock::now();
            const auto pacing=hyperdsp::source_audio_pacing(wasActive,now-next,interval);
            if(pacing!=hyperdsp::SourceAudioPacing::keep){
                next=now;timestamp=os_gettime_ns();remainder=0;
                if(pacing==hyperdsp::SourceAudioPacing::restart)silenceAll();
            }
            wasActive=true;
            // Process same-block hits in arrival order, so the newest hit
            // wins a choke group regardless of slot index.
            std::array<unsigned,count> order{};
            unsigned hits=0;
            for(unsigned p=0;p<count;++p)if(events[p].velocity&&samples[p])order[hits++]=p;
            std::sort(order.begin(),order.begin()+hits,[&](unsigned a,unsigned b){return events[a].order<events[b].order;});
            const unsigned ramp=std::clamp(r/500,16u,512u); // ~2 ms anti-click ramp
            for(unsigned i=0;i<hits;++i){
                const auto p=order[i];const auto& c=controls[p];const auto size=samples[p]->pcm[0].size();
                const auto mode=events[p].mode;
                env[p].set_ramp(ramp);
                if(events[p].velocity<0){env[p].stop();continue;}
                if(mode>=2&&env[p].target>0&&voiceMode[p]==mode){env[p].stop();continue;}
                if(c.choke)for(unsigned q=0;q<count;++q)if(q!=p&&voiceChoke[q]==c.choke){env[q].set_ramp(ramp);env[q].stop();}
                if(env[p].active()&&samples[p]){
                    tails[p]={samples[p],cursor[p],startFrame[p],endFrame[p],voiceMode[p],env[p]};
                    tails[p].env.set_ramp(ramp);tails[p].env.stop();
                }
                cursor[p]=startFrame[p]=samples[p]->trimmed?0:size*c.start/1000;
                endFrame[p]=samples[p]->trimmed?size:std::clamp(size*c.end/1000,cursor[p]+1,size);
                voiceChoke[p]=c.choke;voiceMode[p]=mode;
                env[p].level=0;env[p].start(float(events[p].velocity)/127*c.gain);
            }
            std::fill_n(left.data(),frames,0);std::fill_n(right.data(),frames,0);
            auto renderVoice=[&](const Sample& sample,size_t& cur,size_t start,size_t end,unsigned mode,
                                 hyperdsp::PadEnvelope& voiceEnv,bool prepared){
                const auto& pcm=sample.pcm;const auto& l=pcm[0];const auto& rr=pcm[pcm.size()-1];
                const size_t span=end>start?end-start:0;
                // Free (unprepared) loop seam: crossfade the last fade
                // samples into the head segment and resume after it, so
                // the loop period stays exactly end-start.
                const size_t seam=(mode==3&&!prepared&&span>64)?std::min<size_t>(256,span/4):0;
                for(unsigned i=0;i<frames;++i){
                    if(cur>=end){
                        if(mode==3)cur=start+seam;
                        else{voiceEnv.silence();break;}
                    }
                    float x=l[cur],y=rr[cur];
                    if(seam&&cur>=end-seam){
                        const float w=float(cur-(end-seam)+1)/float(seam+1);
                        const size_t head=start+(cur-(end-seam));
                        x=std::lerp(x,l[head],w);y=std::lerp(y,rr[head],w);
                    }
                    float g=voiceEnv.next();
                    if(mode!=3&&end-cur<voiceEnv.ramp)g*=float(end-cur)/float(voiceEnv.ramp);
                    left[i]+=x*g;right[i]+=y*g;++cur;
                }
                if(cur>=end&&mode!=3)voiceEnv.silence();
            };
            for(unsigned p=0;p<count;++p){
                if(env[p].active()&&samples[p])
                    renderVoice(*samples[p],cursor[p],startFrame[p],endFrame[p],voiceMode[p],env[p],samples[p]->trimmed);
                auto& tail=tails[p];
                if(tail.env.active()&&tail.sample){
                    renderVoice(*tail.sample,tail.cursor,tail.start,tail.end,tail.mode,tail.env,tail.sample->trimmed);
                    if(!tail.env.active())tail.sample.reset();
                }
            }
            for(unsigned i=0;i<frames;++i){
                left[i]=hyperdsp::pad_soft_clamp(left[i]);
                right[i]=hyperdsp::pad_soft_clamp(right[i]);
            }
            obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(left.data());a.data[1]=reinterpret_cast<uint8_t*>(right.data());
            a.frames=frames;a.samples_per_sec=r;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.timestamp=timestamp;
            bool emit;{std::lock_guard lock(mutex);emit=!closing&&revision==applied&&stopEpoch==seenStop;}
            if(emit&&active())obs_source_output_audio(source,&a);
            auto numer=uint64_t(frames)*1000000000+remainder;timestamp+=numer/r;remainder=numer%r;next+=interval;
        }
    }
};
constexpr std::array<const char*,8> padHotkeyKeys={
    "hyperdsp_pad_trigger_1","hyperdsp_pad_trigger_2","hyperdsp_pad_trigger_3","hyperdsp_pad_trigger_4",
    "hyperdsp_pad_trigger_5","hyperdsp_pad_trigger_6","hyperdsp_pad_trigger_7","hyperdsp_pad_trigger_8"
};
constexpr const char* padStopHotkeyKey="hyperdsp_pad_stop";
void registerHotkeys(PadSource* p,obs_source_t* source){
    for(unsigned i=0;i<p->padHotkeys.size();++i){
        const auto desc="HyperDSP Sound Pad: Trigger Pad "+std::to_string(i+1);
        p->padHotkeys[i]=obs_hotkey_register_source(source,padHotkeyKeys[i],desc.c_str(),
            [](void* data,obs_hotkey_id id,obs_hotkey_t*,bool pressed){
                if(!pressed||!data)return;
                auto* pad=static_cast<PadSource*>(data);
                if(!pad->source||obs_source_removed(pad->source))return;
                for(unsigned j=0;j<pad->padHotkeys.size();++j)
                    if(pad->padHotkeys[j]==id){pad->trigger(int64_t(j),127);break;}
            },p);
    }
    p->stopHotkey=obs_hotkey_register_source(source,padStopHotkeyKey,"HyperDSP Sound Pad: Stop All Pads",
        [](void* data,obs_hotkey_id,obs_hotkey_t*,bool pressed){
            if(!pressed||!data)return;
            auto* pad=static_cast<PadSource*>(data);
            if(!pad->source||obs_source_removed(pad->source))return;
            pad->stop();
        },p);
}
void save(void* ptr,obs_data_t* settings){
    auto* p=static_cast<PadSource*>(ptr);if(!p||!settings)return;
    for(unsigned i=0;i<p->padHotkeys.size();++i)
        if(p->padHotkeys[i]!=OBS_INVALID_HOTKEY_ID)
            if(auto* arr=obs_hotkey_save(p->padHotkeys[i])){obs_data_set_array(settings,padHotkeyKeys[i],arr);obs_data_array_release(arr);}
    if(p->stopHotkey!=OBS_INVALID_HOTKEY_ID)
        if(auto* arr=obs_hotkey_save(p->stopHotkey)){obs_data_set_array(settings,padStopHotkeyKey,arr);obs_data_array_release(arr);}
}
void load(void* ptr,obs_data_t* settings){
    auto* p=static_cast<PadSource*>(ptr);if(!p||!settings)return;
    for(unsigned i=0;i<p->padHotkeys.size();++i)
        if(p->padHotkeys[i]!=OBS_INVALID_HOTKEY_ID)
            if(auto* arr=obs_data_get_array(settings,padHotkeyKeys[i])){obs_hotkey_load(p->padHotkeys[i],arr);obs_data_array_release(arr);}
    if(p->stopHotkey!=OBS_INVALID_HOTKEY_ID)
        if(auto* arr=obs_data_get_array(settings,padStopHotkeyKey)){obs_hotkey_load(p->stopHotkey,arr);obs_data_array_release(arr);}
}
void* create(obs_data_t* s,obs_source_t* source){
    try{
        auto p=std::make_unique<PadSource>(source);p->update(s);
        registerHotkeys(p.get(),source);
        auto* h=obs_source_get_proc_handler(source);
        proc_handler_add(h,"void hyperdsp_pad_trigger_v1(int pad, int velocity, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->trigger(calldata_int(d,"pad"),calldata_int(d,"velocity")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_event_v1(int slot, int velocity, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->event(calldata_int(d,"slot"),calldata_int(d,"velocity")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_slices_v1(int slot, out string path, out string cuts)",[](void* v,calldata_t* d){
            auto& p=*static_cast<PadSource*>(v);auto i=calldata_int(d,"slot");std::lock_guard lock(p.mutex);
            bool valid=i>=0&&i<count&&p.ready[unsigned(i)];
            calldata_set_string(d,"path",valid?p.paths[unsigned(i)].c_str():"");
            calldata_set_string(d,"cuts",valid?p.slicePlans[unsigned(i)].c_str():"");
        },p.get());
        proc_handler_add(h,"void hyperdsp_pad_spectral_slices_v1(int slot, int sensitivity, out string path, out string cuts)",[](void* v,calldata_t* d){
            auto& p=*static_cast<PadSource*>(v);auto slot=calldata_int(d,"slot"),level=calldata_int(d,"sensitivity");
            std::lock_guard lock(p.mutex);
            const bool valid=slot>=0&&slot<count&&level>=0&&level<3&&p.ready[unsigned(slot)];
            calldata_set_string(d,"path",valid?p.paths[unsigned(slot)].c_str():"");
            calldata_set_string(d,"cuts",valid?p.analyses[unsigned(slot)].cuts[unsigned(level)].c_str():"");
        },p.get());
        proc_handler_add(h,"void hyperdsp_pad_tempo_v1(int slot, out float bpm, out float secondary, out float confidence, out int intervals, out string path, out int revision)",[](void* v,calldata_t* d){
            auto& p=*static_cast<PadSource*>(v);const auto slot=calldata_int(d,"slot");
            std::lock_guard lock(p.mutex);
            const bool valid=slot>=0&&slot<count&&p.ready[unsigned(slot)];
            const auto tempo=valid?p.analyses[unsigned(slot)].tempo:hyperdsp::PadTempo{};
            calldata_set_float(d,"bpm",tempo.bpm);calldata_set_float(d,"secondary",tempo.secondary);
            calldata_set_float(d,"confidence",tempo.confidence);calldata_set_int(d,"intervals",tempo.reliableIntervals);
            calldata_set_string(d,"path",valid?p.paths[unsigned(slot)].c_str():"");
            calldata_set_int(d,"revision",int64_t(p.revision));
        },p.get());
        proc_handler_add(h,"void hyperdsp_pad_loop_preview_v1(int slot, out bool available, out bool enabled, out int frames, out int end, out int fade, out int rate, out int source_frames, out float cost, out string path, out int revision)",[](void* v,calldata_t* d){
            auto& p=*static_cast<PadSource*>(v);const auto slot=calldata_int(d,"slot");
            std::lock_guard lock(p.mutex);
            const bool valid=slot>=0&&slot<count&&p.ready[unsigned(slot)];
            const bool whole=valid&&p.playback[unsigned(slot)].start==0&&p.playback[unsigned(slot)].end==1000&&p.preparation[unsigned(slot)].percent==100;
            const bool prepared=valid&&p.preparation[unsigned(slot)].seam;
            const auto plan=whole||prepared?p.analyses[unsigned(slot)].loop:hyperdsp::PadLoopPlan{};
            calldata_set_bool(d,"available",plan.valid());
            calldata_set_bool(d,"enabled",slot>=0&&slot<count&&p.preparation[unsigned(slot)].seam);
            calldata_set_int(d,"frames",plan.frames());calldata_set_int(d,"end",plan.end);
            calldata_set_int(d,"fade",plan.fade);calldata_set_int(d,"rate",plan.rate);
            calldata_set_int(d,"source_frames",plan.sourceFrames);calldata_set_float(d,"cost",plan.cost);
            calldata_set_string(d,"path",valid?p.paths[unsigned(slot)].c_str():"");
            calldata_set_int(d,"revision",int64_t(p.revision));
        },p.get());
        proc_handler_add(h,"void hyperdsp_pad_quantize_status_v1(out bool clock_ready, out int queued)",[](void* v,calldata_t* d){
            auto& p=*static_cast<PadSource*>(v);std::lock_guard lock(p.mutex);
            hyperdsp::TimelineLaunchClock clock;
            calldata_set_bool(d,"clock_ready",p.quantize&&hyperdsp::timeline_launch_clock(clock));
            int mask=0;for(unsigned i=0;i<padsPerBank;++i){auto& q=p.pending[p.bank*padsPerBank+i];if(!q.empty()&&q.front().epoch)mask|=1<<i;}
            calldata_set_int(d,"queued",mask);
        },p.get());
        proc_handler_add(h,"void hyperdsp_pad_status_v1(int pad, out bool ready)",[](void* v,calldata_t* d){auto& p=*static_cast<PadSource*>(v);auto i=calldata_int(d,"pad");std::lock_guard lock(p.mutex);calldata_set_bool(d,"ready",i>=0&&i<padsPerBank&&p.ready[p.bank*padsPerBank+unsigned(i)]);},p.get());
        proc_handler_add(h,"void hyperdsp_instrument_midi_v1(int status, int data1, int data2, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->midi(calldata_int(d,"status"),calldata_int(d,"data1"),calldata_int(d,"data2")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_learn_v1(int pad, out bool accepted)",[](void* v,calldata_t* d){calldata_set_bool(d,"accepted",static_cast<PadSource*>(v)->learn(calldata_int(d,"pad")));},p.get());
        proc_handler_add(h,"void hyperdsp_pad_learning_v1(out int pad)",[](void* v,calldata_t* d){calldata_set_int(d,"pad",static_cast<PadSource*>(v)->learningPad());},p.get());
        proc_handler_add(h,"void hyperdsp_pad_stop_v1()",[](void* v,calldata_t*){static_cast<PadSource*>(v)->stop();},p.get());
        proc_handler_add(h,"void mqr_source_actions_v1(out string json)",[](void*,calldata_t* d){
#ifdef HYPERDSP_WITH_BUILDER
            calldata_set_string(d,"json",R"([{"id":"open_panel","label":"Open Sound Pad dock"},{"id":"panic","label":"Stop all pads"}])");
#else
            calldata_set_string(d,"json",R"([{"id":"panic","label":"Stop all pads"}])");
#endif
        },p.get());
        proc_handler_add(h,"void mqr_source_action_v1(string id, out bool accepted)",[](void* v,calldata_t* d){
            auto* p=static_cast<PadSource*>(v);const char* id=calldata_string(d,"id");bool ok=false;
            if(id&&std::string_view(id)=="panic"){p->stop();ok=true;}
#ifdef HYPERDSP_WITH_BUILDER
            else if(id&&std::string_view(id)=="open_panel")ok=hyperdsp::show_sound_pad(p->source);
#endif
            calldata_set_bool(d,"accepted",ok);
        },p.get());
        p->worker=std::thread([ptr=p.get()]{try{ptr->run();}catch(const std::exception& e){blog(LOG_ERROR,"[HyperDSP] Sound Pad: %s",e.what());std::lock_guard lock(ptr->mutex);ptr->ready.fill(false);}});
        return p.release();
    }catch(...){return nullptr;}
}
void destroy(void* ptr){
    auto* p=static_cast<PadSource*>(ptr);
    if(p){
        for(auto& id:p->padHotkeys)if(id!=OBS_INVALID_HOTKEY_ID){obs_hotkey_unregister(id);id=OBS_INVALID_HOTKEY_ID;}
        if(p->stopHotkey!=OBS_INVALID_HOTKEY_ID){obs_hotkey_unregister(p->stopHotkey);p->stopHotkey=OBS_INVALID_HOTKEY_ID;}
    }
    delete p;
}
void update(void* p,obs_data_t* s){static_cast<PadSource*>(p)->update(s);}
void deactivate(void* p){static_cast<PadSource*>(p)->stop();}
const char* name(void*){return "HyperDSP Sound Pad";}
void defaults(obs_data_t* s){
    obs_data_set_default_int(s,"pad_bank",0);
    obs_data_set_default_int(s,"pad_quantize",0);
    for(unsigned i=0;i<count;++i){const auto key=std::to_string(i);
        obs_data_set_default_int(s,("midi_note_"+key).c_str(),36+i%padsPerBank);
        obs_data_set_default_int(s,("midi_channel_"+key).c_str(),0);
        obs_data_set_default_double(s,("pad_gain_"+key).c_str(),1.);
        obs_data_set_default_int(s,("pad_start_"+key).c_str(),0);
        obs_data_set_default_int(s,("pad_end_"+key).c_str(),1000);
        obs_data_set_default_int(s,("pad_choke_"+key).c_str(),0);
        obs_data_set_default_int(s,("pad_mode_"+key).c_str(),0);
        obs_data_set_default_int(s,("pad_stretch_"+key).c_str(),100);
        obs_data_set_default_bool(s,("pad_loop_seam_"+key).c_str(),false);
        obs_data_set_default_int(s,("pad_loop_beats_"+key).c_str(),0);
        obs_data_set_default_int(s,("pad_loop_bpm100_"+key).c_str(),12000);
    }
}
bool bankVisibility(obs_properties_t* props,obs_property_t*,obs_data_t* settings){
    const auto selected=std::clamp<int64_t>(obs_data_get_int(settings,"pad_bank"),0,bankCount-1);
    for(unsigned b=0;b<bankCount;++b)if(auto* group=obs_properties_get(props,("bank_"+std::to_string(b)).c_str()))obs_property_set_visible(group,b==selected);
    return true;
}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
#ifdef HYPERDSP_WITH_BUILDER
    if(p)obs_properties_add_button2(props,"open_panel","Open Sound Pad dock",[](obs_properties_t*,obs_property_t*,void* v){hyperdsp::show_sound_pad(static_cast<PadSource*>(v)->source);return false;},p);
#endif
    auto* quantize=obs_properties_add_list(props,"pad_quantize","Launch timing",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    const char* divisions[]={"Immediate","Timeline: next sixteenth","Timeline: next beat","Timeline: next bar"};
    for(int i=0;i<4;++i)obs_property_list_add_int(quantize,divisions[i],i);
    auto* bank=obs_properties_add_list(props,"pad_bank","Active bank",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(unsigned b=0;b<bankCount;++b)obs_property_list_add_int(bank,std::string(1,char('A'+b)).c_str(),b);
    for(unsigned b=0;b<bankCount;++b){
        auto* group=obs_properties_create();
        for(unsigned j=0;j<padsPerBank;++j){
            const auto i=b*padsPerBank+j;auto key=std::to_string(i),label="Pad "+std::to_string(j+1);
            obs_properties_add_path(group,("pad_"+key).c_str(),label.c_str(),OBS_PATH_FILE,"WAV (*.wav)",nullptr);
            obs_properties_add_int(group,("midi_note_"+key).c_str(),(label+" note (-1 = off)").c_str(),-1,127,1);
            obs_properties_add_int(group,("midi_channel_"+key).c_str(),(label+" channel (0 = any)").c_str(),0,16,1);
            obs_properties_add_float(group,("pad_gain_"+key).c_str(),(label+" gain").c_str(),0,2,.01);
            obs_properties_add_int(group,("pad_start_"+key).c_str(),(label+" trim start (‰)").c_str(),0,999,1);
            obs_properties_add_int(group,("pad_end_"+key).c_str(),(label+" trim end (‰)").c_str(),1,1000,1);
            obs_properties_add_int(group,("pad_stretch_"+key).c_str(),(label+" duration (%)").c_str(),50,200,1);
            obs_properties_add_int(group,("pad_choke_"+key).c_str(),(label+" choke group (0 = off)").c_str(),0,16,1);
            auto* mode=obs_properties_add_list(group,("pad_mode_"+key).c_str(),(label+" playback").c_str(),OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
            const char* modes[]={"One-shot","Gate","Toggle","Loop"};
            for(int m=0;m<4;++m)obs_property_list_add_int(mode,modes[m],m);
        }
        auto key="bank_"+std::to_string(b),label="Bank "+std::string(1,char('A'+b));
        auto* section=obs_properties_add_group(props,key.c_str(),label.c_str(),OBS_GROUP_NORMAL,group);obs_property_set_visible(section,b==0);
    }
    obs_property_set_modified_callback(bank,bankVisibility);
    if(p){auto* settings=obs_source_get_settings(static_cast<PadSource*>(p)->source);bankVisibility(props,bank,settings);obs_data_release(settings);}
    return props;
}
}
extern "C" {
obs_source_info sound_pad_source={.id="hyperdsp_sound_pad",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,.get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,.get_properties=properties,.update=update,.deactivate=deactivate,.save=save,.load=load};
}
