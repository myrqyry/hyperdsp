#include <obs-module.h>
#include <atomic>
#include <array>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>
#include <cmath>
#include <string>
struct Capture {
    std::atomic<unsigned> frames{0}, audible{0};
    std::atomic<float> peak{0};
    std::atomic<unsigned> crossings{0};float last=0;
    std::atomic<bool> recording{false};
    std::atomic<unsigned> captured{0},stall_ms{0};
    std::atomic<bool> stalled{false};
    std::array<float,160000> pcm{};
    static void receive(void* p,obs_source_t*,const audio_data* a,bool){
        auto& c=*static_cast<Capture*>(p);
        const auto* x=reinterpret_cast<const float*>(a->data[0]);
        if(x)for(unsigned i=0;i<a->frames;++i){float v=std::abs(x[i]);if(c.last<0&&x[i]>=0)++c.crossings;c.last=x[i];if(v>.05f)++c.audible;if(v>c.peak.load())c.peak.store(v);}
        if(x&&c.recording.load()){
            auto n=c.captured.load();
            for(unsigned i=0;i<a->frames&&n<c.pcm.size();++i)c.pcm[n++]=x[i];
            c.captured.store(n,std::memory_order_release);
        }
        c.frames+=a->frames;
        // Deliberately stall the isolated source's output callback once,
        // after the loop is audible. The next block must recover its voice.
        if(x&&std::abs(x[0])>.05f){
            if(const auto delay=c.stall_ms.exchange(0)){
                std::this_thread::sleep_for(std::chrono::milliseconds(delay));
                c.stalled=true;
            }
        }
    }
};
int main(int argc,char** argv){
    if(argc!=10||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    auto* settings=obs_data_create();obs_data_set_string(settings,"pad_0",argv[3]);
    auto* source=obs_source_create("hyperdsp_sound_pad","Pad fixture",settings,nullptr);
    obs_data_release(settings);
    if(!source){std::puts("SOUND_PAD missing source");obs_shutdown();return 5;}
    obs_set_output_source(1,source);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto* proc=obs_source_get_proc_handler(source);
    auto trigger=[&](int pad){calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",pad);calldata_set_int(&d,"velocity",127);
        bool ok=proc_handler_call(proc,"hyperdsp_pad_trigger_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return ok;};
    using namespace std::chrono_literals;
    Capture c;obs_source_add_audio_capture_callback(source,Capture::receive,&c);
    bool accepted=false;
    for(int i=0;i<100&&!accepted;++i){accepted=trigger(0);if(!accepted)std::this_thread::sleep_for(20ms);}
    bool invalid=!trigger(-1)&&!trigger(16)&&!trigger(1);
    std::this_thread::sleep_for(350ms);
    unsigned heard=c.audible.load();
    std::this_thread::sleep_for(200ms);
    bool ok=accepted&&invalid&&heard>100&&c.audible.load()==heard;
    auto midi=[&](int status,int note,int velocity){calldata_t d;calldata_init(&d);calldata_set_int(&d,"status",status);calldata_set_int(&d,"data1",note);calldata_set_int(&d,"data2",velocity);
        bool result=proc_handler_call(proc,"hyperdsp_instrument_midi_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    auto learn=[&](int pad){calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",pad);bool result=proc_handler_call(proc,"hyperdsp_pad_learn_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    c.peak=0;auto before=c.audible.load();bool soft=midi(0x99,36,64);std::this_thread::sleep_for(15ms);midi(0x89,36,0);std::this_thread::sleep_for(200ms);
    const auto softPeak=c.peak.load();bool velocity=soft&&std::abs(softPeak-.25f*64/127)<.001f&&c.audible.load()-before>=4700;
    before=c.audible.load();bool learned=learn(0)&&midi(0x92,61,110);std::this_thread::sleep_for(200ms);learned=learned&&c.audible.load()==before;
    auto* saved=obs_source_get_settings(source);learned=learned&&obs_data_get_int(saved,"midi_note_0")==61&&obs_data_get_int(saved,"midi_channel_0")==3;obs_data_release(saved);
    bool reject=!midi(0x90,36,127)&&!midi(0x91,61,127)&&!midi(0x92,61,0)&&!midi(0x92,61,128)&&!learn(16);
    c.peak=0;bool mapped=midi(0x92,61,127);std::this_thread::sleep_for(200ms);mapped=mapped&&std::abs(c.peak.load()-.25f)<.001f;
    ok=ok&&velocity&&learned&&reject&&mapped;
    std::printf("PAD_MIDI velocity=%d peak=%.6f learned=%d reject=%d mapped=%d\n",velocity,softPeak,learned,reject,mapped);
    auto* bank=obs_data_create();
    obs_data_set_string(bank,"pad_16",argv[3]);obs_data_set_string(bank,"pad_17",argv[3]);
    obs_data_set_int(bank,"pad_bank",1);
    obs_data_set_double(bank,"pad_gain_16",.5);
    obs_data_set_int(bank,"pad_start_16",250);obs_data_set_int(bank,"pad_end_16",750);
    obs_data_set_int(bank,"pad_choke_16",1);obs_data_set_int(bank,"pad_choke_17",1);
    obs_source_update(source,bank);obs_data_release(bank);
    auto ready=[&](int pad){calldata_t d;calldata_init(&d);calldata_set_int(&d,"pad",pad);
        bool result=proc_handler_call(proc,"hyperdsp_pad_status_v1",&d)&&calldata_bool(&d,"ready");calldata_free(&d);return result;};
    for(int i=0;i<100&&(!ready(0)||!ready(1));++i)std::this_thread::sleep_for(20ms);
    c.peak=0;before=c.audible.load();bool bankB=midi(0x90,36,127);
    std::this_thread::sleep_for(250ms);
    auto trimmed=c.audible.load()-before;auto trimPeak=c.peak.load();
    bankB=bankB&&trimmed>2300&&trimmed<=2400&&std::abs(trimPeak-.125f)<.001f; // attack/end fades trim a few audible samples
    c.peak=0;bool choke=trigger(1);std::this_thread::sleep_for(20ms);choke=trigger(0)&&choke;
    // The earlier full-volume sample must be cut; after the new sample
    // finishes, the original 100 ms sample must not resume.
    std::this_thread::sleep_for(20ms);c.peak=0;
    std::this_thread::sleep_for(140ms);choke=choke&&c.peak.load()<=.126f;
    auto changeBank=[&](int b){auto* data=obs_data_create();obs_data_set_int(data,"pad_bank",b);obs_source_update(source,data);obs_data_release(data);};
    before=c.audible.load();bool tail=trigger(1)&&learn(0);changeBank(0);
    std::this_thread::sleep_for(200ms);
    tail=tail&&c.audible.load()-before>4650&&c.audible.load()-before<=4800;
    // Switching banks cancels a pending learn, not an already accepted voice.
    bool canceled=!midi(0x90,65,127);
    changeBank(2);bool empty=!ready(0)&&!trigger(0)&&!midi(0x90,36,127);
    changeBank(3);empty=empty&&!ready(0)&&!trigger(0);changeBank(0);
    c.peak=0;bool preserved=!midi(0x90,36,127)&&midi(0x92,61,127);std::this_thread::sleep_for(200ms);
    preserved=preserved&&std::abs(c.peak.load()-.25f)<.001f;
    ok=ok&&bankB&&choke&&preserved&&tail&&canceled&&empty;
    std::printf("PAD_BANK trim=%d frames=%u peak=%.6f choke=%d preserved=%d tail=%d canceled=%d empty=%d\n",bankB,trimmed,trimPeak,choke,preserved,tail,canceled,empty);
    auto mode=[&](int slot,int m){auto* data=obs_data_create();obs_data_set_int(data,("pad_mode_"+std::to_string(slot)).c_str(),m);obs_source_update(source,data);obs_data_release(data);};
    auto event=[&](int slot,int velocity){calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);calldata_set_int(&d,"velocity",velocity);
        bool result=proc_handler_call(proc,"hyperdsp_pad_event_v1",&d)&&calldata_bool(&d,"accepted");calldata_free(&d);return result;};
    mode(0,1);before=c.audible.load();bool gate=midi(0x92,61,127);
    std::this_thread::sleep_for(35ms);changeBank(1);
    gate=gate&&midi(0x82,61,0);std::this_thread::sleep_for(150ms);
    auto gateFrames=c.audible.load()-before;gate=gate&&gateFrames>0&&gateFrames<4800;
    changeBank(0);before=c.audible.load();bool mouse=event(0,127);
    std::this_thread::sleep_for(30ms);mouse=mouse&&event(0,0);std::this_thread::sleep_for(150ms);
    mouse=mouse&&c.audible.load()-before>0&&c.audible.load()-before<4800;
    // Short gate tap: press+release inside one worker block must
    // still sound (queued), not vanish.
    before=c.audible.load();bool tap=event(0,127)&&event(0,0);
    std::this_thread::sleep_for(150ms);
    tap=tap&&c.audible.load()-before>0&&c.audible.load()-before<4800;
    std::printf("PAD_GATE_TAP audible=%u pass=%d\n",c.audible.load()-before,tap);ok=ok&&tap;
    mode(0,2);before=c.audible.load();bool toggle=trigger(0);
    std::this_thread::sleep_for(30ms);toggle=toggle&&trigger(0);std::this_thread::sleep_for(150ms);
    toggle=toggle&&c.audible.load()-before>0&&c.audible.load()-before<4800;
    mode(0,3);before=c.audible.load();bool loop=trigger(0);std::this_thread::sleep_for(260ms);
    auto loopFrames=c.audible.load()-before;loop=loop&&loopFrames>=9600&&trigger(0);
    std::this_thread::sleep_for(60ms);auto stopped=c.audible.load();std::this_thread::sleep_for(150ms);loop=loop&&c.audible.load()==stopped;
    c.stalled=false;c.stall_ms=45;
    const bool restarted=trigger(0);
    for(int i=0;i<150&&!c.stalled;++i)std::this_thread::sleep_for(5ms);
    const auto beforeRecovery=c.audible.load();
    for(int i=0;i<150&&c.audible.load()-beforeRecovery<2400;++i)std::this_thread::sleep_for(5ms);
    const bool recoveredVoice=restarted&&c.stalled&&c.audible.load()-beforeRecovery>=2400;
    std::printf("PAD_SCHEDULER_STALL resumed_loop=%d frames=%u\n",recoveredVoice,c.audible.load()-beforeRecovery);
    ok=ok&&recoveredVoice;
    c.stalled=false;c.stall_ms=140;
    for(int i=0;i<200&&!c.stalled;++i)std::this_thread::sleep_for(5ms);
    const auto afterLongStall=c.audible.load();
    std::this_thread::sleep_for(160ms);
    const bool longStallCut=c.stalled&&c.audible.load()==afterLongStall;
    std::printf("PAD_SCHEDULER_LONG_STALL cut_loop=%d\n",longStallCut);
    ok=ok&&longStallCut;
    calldata_t stopStall;calldata_init(&stopStall);proc_handler_call(proc,"hyperdsp_pad_stop_v1",&stopStall);calldata_free(&stopStall);
    std::this_thread::sleep_for(80ms);
    bool panic=trigger(0);std::this_thread::sleep_for(30ms);calldata_t stop;calldata_init(&stop);panic=panic&&proc_handler_call(proc,"hyperdsp_pad_stop_v1",&stop);calldata_free(&stop);
    std::this_thread::sleep_for(60ms);stopped=c.audible.load();std::this_thread::sleep_for(120ms);panic=panic&&c.audible.load()==stopped;
    std::printf("PAD_MODES gate=%d frames=%u mouse=%d toggle=%d loop=%d frames=%u panic=%d\n",gate,gateFrames,mouse,toggle,loop,loopFrames,panic);
    ok=ok&&gate&&mouse&&toggle&&loop&&panic;
    auto* sliceData=obs_data_create();obs_data_set_string(sliceData,"pad_32",argv[4]);obs_data_set_int(sliceData,"pad_bank",2);
    obs_source_update(source,sliceData);obs_data_release(sliceData);
    for(int i=0;i<100&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto cuts=[&](int slot){calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
        bool called=proc_handler_call(proc,"hyperdsp_pad_slices_v1",&d);const char* text=called?calldata_string(&d,"cuts"):nullptr;
        std::string result=text?text:"";calldata_free(&d);return result;};
    auto plan=cuts(32);bool slice=plan=="100,300,500,1000"&&cuts(0)=="0,1000"&&cuts(33).empty()&&cuts(-1).empty();
    sliceData=obs_data_create();
    for(int i=0;i<3;++i){const auto slot=std::to_string(32+i);obs_data_set_string(sliceData,("pad_"+slot).c_str(),argv[4]);obs_data_set_int(sliceData,("pad_start_"+slot).c_str(),100+200*i);obs_data_set_int(sliceData,("pad_end_"+slot).c_str(),i==2?1000:300+200*i);}
    obs_source_update(source,sliceData);obs_data_release(sliceData);
    for(int i=0;i<100&&(!ready(0)||!ready(1)||!ready(2));++i)std::this_thread::sleep_for(20ms);
    before=c.audible.load();slice=trigger(1)&&slice;std::this_thread::sleep_for(350ms);slice=slice&&c.audible.load()-before>2300&&c.audible.load()-before<=2400;
    std::printf("PAD_SLICE plan=%s audible=%u pass=%d\n",plan.c_str(),c.audible.load()-before,slice);
    ok=ok&&slice;
    // 64 x 10 seconds mono at 48 kHz would consume 122.88 MB if decoded
    // separately, exceeding the unchanged 64 MiB budget.
    auto* shared=obs_data_create();
    for(int i=0;i<64;++i)obs_data_set_string(shared,("pad_"+std::to_string(i)).c_str(),argv[5]);
    obs_source_update(source,shared);obs_data_release(shared);
    changeBank(3);for(int i=0;i<100&&!ready(15);++i)std::this_thread::sleep_for(20ms);
    bool budget=true;
    for(int b=0;b<4;++b){changeBank(b);for(int p=0;p<16;++p)budget=budget&&ready(p);}
    std::printf("PAD_SHARED_BUDGET all_64_ready=%d\n",budget);ok=ok&&budget;

    changeBank(0);mode(0,0);
    auto quantize=[&](int q){auto* data=obs_data_create();obs_data_set_int(data,"pad_quantize",q);obs_source_update(source,data);obs_data_release(data);};
    quantize(2);before=c.audible.load();bool noClock=!trigger(0);std::this_thread::sleep_for(200ms);
    noClock=noClock&&c.audible.load()==before;
    quantize(0);bool restored=trigger(0);std::this_thread::sleep_for(100ms);
    restored=restored&&c.audible.load()>before;
    std::printf("PAD_QUANTIZE no_clock=%d immediate_restored=%d\n",noClock,restored);
    ok=ok&&noClock&&restored;
    auto stretch=[&](int ratio,int trimEnd){
        auto* data=obs_data_create();obs_data_set_string(data,"pad_0",argv[6]);
        obs_data_set_int(data,"pad_start_0",0);obs_data_set_int(data,"pad_end_0",trimEnd);
        obs_data_set_int(data,"pad_stretch_0",ratio);obs_source_update(source,data);obs_data_release(data);
        for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    };
    stretch(150,500);before=c.audible.load();auto cycles=c.crossings.load();
    bool warped=trigger(0);std::this_thread::sleep_for(1000ms);
    auto audible=c.audible.load()-before;auto periods=c.crossings.load()-cycles;
    warped=warped&&audible>27000&&audible<36000&&periods>315&&periods<345;
    stretch(50,1000);before=c.audible.load();cycles=c.crossings.load();bool faster=trigger(0);
    std::this_thread::sleep_for(700ms);faster=faster&&c.audible.load()-before>17500&&c.audible.load()-before<24000&&c.crossings.load()-cycles>205&&c.crossings.load()-cycles<235;
    stretch(100,500);before=c.audible.load();cycles=c.crossings.load();bool dryStretch=trigger(0);
    std::this_thread::sleep_for(700ms);dryStretch=dryStretch&&c.crossings.load()-cycles>=219&&c.crossings.load()-cycles<=221;
    std::printf("PAD_STRETCH slow=%d audible=%u cycles=%u fast=%d unity=%d\n",warped,audible,periods,faster,dryStretch);
    ok=ok&&warped&&faster&&dryStretch;
    auto* masked=obs_data_create();obs_data_set_string(masked,"pad_0",argv[7]);
    obs_data_set_int(masked,"pad_start_0",0);obs_data_set_int(masked,"pad_end_0",1000);
    obs_source_update(source,masked);obs_data_release(masked);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto spectral=[&](int slot,int sensitivity){
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);calldata_set_int(&d,"sensitivity",sensitivity);
        bool called=proc_handler_call(proc,"hyperdsp_pad_spectral_slices_v1",&d);
        const char* text=called?calldata_string(&d,"cuts"):nullptr;
        std::string result=text?text:"";calldata_free(&d);return result;
    };
    auto spectralPlan=spectral(0,1);
    bool spectralOK=cuts(0)=="0,1000"&&spectralPlan=="0,83,250,416,583,750,1000"
        &&spectral(0,0)==spectralPlan&&spectral(0,2)=="83,250,416,583,750,1000"
        &&spectral(-1,1).empty()&&spectral(64,1).empty()&&spectral(0,9).empty();
    std::printf("PAD_SPECTRAL legacy=%s spectral=%s pass=%d\n",cuts(0).c_str(),spectralPlan.c_str(),spectralOK);
    ok=ok&&spectralOK;
    auto tempo=[&](int slot){
        calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
        bool called=proc_handler_call(proc,"hyperdsp_pad_tempo_v1",&d);
        double bpm=called?calldata_float(&d,"bpm"):0;
        calldata_free(&d);return bpm;
    };
    auto* rhythm=obs_data_create();
    obs_data_set_string(rhythm,"pad_0",argv[8]);obs_data_set_string(rhythm,"pad_1",argv[6]);
    obs_source_update(source,rhythm);obs_data_release(rhythm);
    for(int i=0;i<200&&(!ready(0)||!ready(1));++i)std::this_thread::sleep_for(20ms);
    double bpm=tempo(0);bool tempoOK=std::abs(bpm-120)<1&&tempo(1)==0&&tempo(-1)==0&&tempo(64)==0;
    rhythm=obs_data_create();obs_data_set_int(rhythm,"pad_stretch_0",150);obs_data_set_int(rhythm,"pad_end_0",500);
    obs_source_update(source,rhythm);obs_data_release(rhythm);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    tempoOK=tempoOK&&std::abs(tempo(0)-bpm)<.01;
    std::printf("PAD_TEMPO bpm=%.3f source_relative=%.3f tone=%.3f pass=%d\n",bpm,tempo(0),tempo(1),tempoOK);
    ok=ok&&tempoOK;
    auto configureLoop=[&](bool seam,int trim){
        auto* d=obs_data_create();obs_data_set_string(d,"pad_0",argv[9]);
        obs_data_set_int(d,"pad_stretch_0",100);obs_data_set_int(d,"pad_start_0",0);
        obs_data_set_int(d,"pad_end_0",trim);obs_data_set_int(d,"pad_mode_0",3);
        obs_data_set_bool(d,"pad_loop_seam_0",seam);obs_source_update(source,d);obs_data_release(d);
    };
    struct Loop {bool valid=false,enabled=false;int64_t frames=0,end=0,fade=0;double cost=0;};
    auto preview=[&](int slot){
        Loop v;calldata_t d;calldata_init(&d);calldata_set_int(&d,"slot",slot);
        if(proc_handler_call(proc,"hyperdsp_pad_loop_preview_v1",&d)){
            v.valid=calldata_bool(&d,"available");v.enabled=calldata_bool(&d,"enabled");
            v.frames=calldata_int(&d,"frames");v.end=calldata_int(&d,"end");v.fade=calldata_int(&d,"fade");v.cost=calldata_float(&d,"cost");
        }
        calldata_free(&d);return v;
    };
    configureLoop(false,1000);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto planLoop=preview(0);
    bool planOK=planLoop.valid&&!planLoop.enabled&&planLoop.fade==240&&planLoop.frames==planLoop.end&&planLoop.frames>47000&&planLoop.frames<=48144&&planLoop.cost<=.2&&!preview(-1).valid;
    configureLoop(true,1000);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto appliedLoop=preview(0);
    bool loopOK=planOK&&appliedLoop.valid&&appliedLoop.enabled&&appliedLoop.frames==planLoop.frames;
    bool started=trigger(0);std::this_thread::sleep_for(100ms);
    c.captured=0;c.recording=true;std::this_thread::sleep_for(2200ms);c.recording=false;
    trigger(0);std::this_thread::sleep_for(60ms);
    auto got=c.captured.load(std::memory_order_acquire);double error=1.;
    if(planOK&&got>2*planLoop.frames){
        error=0;
        for(unsigned i=0;i+planLoop.frames<got;++i)error=std::max(error,double(std::abs(c.pcm[i]-c.pcm[i+planLoop.frames])));
    }
    loopOK=loopOK&&started&&error<1e-5;
    const auto fullLoopCaptured=got;
    configureLoop(true,500);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto trimmedLoop=preview(0);
    bool trimOK=ready(0)&&trimmedLoop.valid&&trimmedLoop.enabled&&trimmedLoop.frames>23000&&trimmedLoop.frames<24072;
    auto* region=obs_data_create();obs_data_set_int(region,"pad_start_0",250);obs_data_set_int(region,"pad_end_0",750);
    obs_data_set_int(region,"pad_stretch_0",150);obs_source_update(source,region);obs_data_release(region);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto warpedLoop=preview(0);
    bool warpOK=ready(0)&&warpedLoop.valid&&warpedLoop.enabled&&warpedLoop.frames>35300&&warpedLoop.frames<=36108;
    started=trigger(0);std::this_thread::sleep_for(100ms);c.captured=0;c.recording=true;
    std::this_thread::sleep_for(1700ms);c.recording=false;trigger(0);std::this_thread::sleep_for(60ms);
    got=c.captured.load(std::memory_order_acquire);double regionError=1.;
    if(warpOK&&got>2*warpedLoop.frames){
        regionError=0;
        for(unsigned i=0;i+warpedLoop.frames<got;++i)regionError=std::max(regionError,double(std::abs(c.pcm[i]-c.pcm[i+warpedLoop.frames])));
    }
    std::printf("PAD_REGION_LOOP trim=%d warp=%d frames=%lld period_error=%.8f\n",trimOK,warpOK,(long long)warpedLoop.frames,regionError);
    ok=ok&&trimOK&&warpOK&&started&&regionError<1e-5;
    configureLoop(true,1);std::this_thread::sleep_for(400ms);
    bool incompatible=!ready(0)&&!trigger(0);
    configureLoop(false,500);for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    bool recovered=ready(0);
    std::printf("PAD_LOOP_PREP frames=%lld fade=%lld cost=%.6f period_error=%.7f samples=%u incompatible=%d recovered=%d pass=%d\n",(long long)planLoop.frames,(long long)planLoop.fade,planLoop.cost,error,fullLoopCaptured,incompatible,recovered,loopOK&&incompatible&&recovered);
    ok=ok&&loopOK&&incompatible&&recovered;
    configureLoop(true,1000);
    auto* beat=obs_data_create();obs_data_set_int(beat,"pad_loop_beats_0",2);
    obs_data_set_int(beat,"pad_loop_bpm100_0",12000);obs_source_update(source,beat);obs_data_release(beat);
    for(int i=0;i<200&&!ready(0);++i)std::this_thread::sleep_for(20ms);
    auto beatPlan=preview(0);
    bool beatOK=ready(0)&&beatPlan.enabled&&beatPlan.valid&&beatPlan.frames==48000;
    started=trigger(0);std::this_thread::sleep_for(100ms);
    c.captured=0;c.recording=true;std::this_thread::sleep_for(2200ms);c.recording=false;
    trigger(0);std::this_thread::sleep_for(60ms);
    got=c.captured.load(std::memory_order_acquire);double beatError=1.;
    if(beatOK&&got>96000){
        beatError=0;
        for(unsigned i=0;i+48000<got;++i)beatError=std::max(beatError,double(std::abs(c.pcm[i]-c.pcm[i+48000])));
    }
    std::printf("PAD_BEAT_LOOP frames=%lld repeat_error=%.8f pass=%d\n",(long long)beatPlan.frames,beatError,beatOK&&started&&beatError<1e-5);
    ok=ok&&beatOK&&started&&beatError<1e-5;
    obs_source_remove_audio_capture_callback(source,Capture::receive,&c);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_release(source);obs_shutdown();
    std::printf("SOUND_PAD accepted=%d invalid=%d audible=%u pass=%d\n",accepted,invalid,heard,ok);return ok?0:1;
}
