#include <obs.h>
#include "retro-lpc.hpp"
#include "retro-tract.hpp"
#include <obs-module.h>
#include <callback/proc.h>
#include <callback/calldata.h>
#include <atomic>
#include <array>
#include <cstdint>
#include <chrono>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
using namespace std::chrono_literals;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"RETRO_FAIL line=%d: %s\n",__LINE__,#x);return 1;}}while(0)
struct Capture{
    std::atomic<unsigned> frames{0},nonzero{0},invalid{0};
    std::atomic<uint64_t> fingerprint{14695981039346656037ULL};
};
void capture(void* p,obs_source_t*,const audio_data* a,bool){
    auto& c=*static_cast<Capture*>(p);
    auto* samples=reinterpret_cast<const float*>(a->data[0]);
    if(!samples)return;
    unsigned nonzero=0,invalid=0;
    auto hash=c.fingerprint.load();
    for(unsigned i=0;i<a->frames;++i){
        if(!std::isfinite(samples[i])||std::abs(samples[i])>1.01f)++invalid;
        else if(std::abs(samples[i])>.01f)++nonzero;
        // Capture quantized waveform fingerprint, not just duration.
        uint32_t bits=0;std::memcpy(&bits,samples+i,sizeof(bits));
        hash=(hash^bits)*1099511628211ULL;
    }
    c.fingerprint=hash;c.nonzero+=nonzero;c.invalid+=invalid;c.frames+=a->frames;
}
std::string status(obs_source_t* s){
    calldata_t d;calldata_init(&d);
    std::string result;
    if(proc_handler_call(obs_source_get_proc_handler(s),"hyperdsp_retro_speech_status_v1",&d))
        if(auto* v=calldata_string(&d,"status"))result=v;
    calldata_free(&d);return result;
}
std::string actions(obs_source_t* s){
    calldata_t d;calldata_init(&d);
    std::string result;
    if(proc_handler_call(obs_source_get_proc_handler(s),"mqr_source_actions_v1",&d))
        if(auto* v=calldata_string(&d,"json"))result=v;
    calldata_free(&d);return result;
}
bool action(obs_source_t* s,const char* id){
    calldata_t d;calldata_init(&d);calldata_set_string(&d,"id",id);
    bool ok=proc_handler_call(obs_source_get_proc_handler(s),"mqr_source_action_v1",&d)&&calldata_bool(&d,"accepted");
    calldata_free(&d);return ok;
}
bool click(obs_source_t* s,const char* key){
    auto* p=obs_source_properties(s);if(!p)return false;
    auto* b=obs_properties_get(p,key);
    if(b)obs_property_button_clicked(b,nullptr);
    obs_properties_destroy(p);return b!=nullptr;
}
template<class F> bool wait_for(F f){
    const auto deadline=std::chrono::steady_clock::now()+5s;
    do{if(f())return true;std::this_thread::sleep_for(5ms);}while(std::chrono::steady_clock::now()<deadline);
    return false;
}
int main(int argc,char** argv){
    CHECK(argc==5);bool backend=std::string(argv[3])=="ON";
    CHECK(obs_startup("en-US",nullptr,nullptr));
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    CHECK(obs_reset_audio(&ai));
    obs_module_t* m=nullptr;CHECK(obs_open_module(&m,argv[1],argv[2])==MODULE_SUCCESS&&obs_init_module(m));
    CHECK(obs_get_source_output_flags("hyperdsp_retro_speech")==OBS_SOURCE_AUDIO);
    auto* d=obs_data_create();obs_data_set_string(d,"text","HELLO THERE");
    auto* s=obs_source_create("hyperdsp_retro_speech","Retro speech test",d,nullptr);CHECK(s);
    if(std::string(argv[4])=="ON"){
        auto* actual=obs_source_get_settings(s);
        const bool defaultVoice=std::string(obs_data_get_string(actual,"engine"))=="klatt1";
        obs_data_release(actual);CHECK(defaultVoice);
    }
    obs_data_set_string(d,"engine","sam");obs_source_update(s,d);
    auto* p=obs_source_properties(s);
    for(auto key:{"engine","text","pitch","speed","mouth","throat","sing","phonetic","speak","stop","replay","status","repeat_count","repeat_gap","tract_expression","espeak_range","espeak_gap","dac_bits","sample_hold","volume","sequence_mode","sequence","klatt80_script","klatt80_mode","klatt80_pitch_scale","klatt80_rate","klatt80_breathiness","klatt80_preset","klatt80_apply_preset","sc01_script","sc01_pitch","sc01_rate","sc01_formant_shift","sc01_smooth","sc01_inflection_depth","sc01_insert_sample","sp0256_script","sp0256_pitch","sp0256_rate","sp0256_formant_shift","sp0256_bandwidth_scale","sp0256_noise_level","sp0256_insert_sample"})CHECK(obs_properties_get(p,key));
    CHECK(obs_properties_get(p,"sam_runtime_location"));
    CHECK(obs_properties_get(p,"echo_runtime_location"));
#ifdef HYPERDSP_EXPECT_RUNTIME_BUTTONS
    CHECK(obs_properties_get(p,"sam_runtime_import")&&obs_properties_get(p,"echo_runtime_import"));
    CHECK(!obs_properties_get(p,"sam_runtime_download")&&obs_properties_get(p,"echo_runtime_download"));
#endif
    auto* engineList=obs_properties_get(p,"engine");
    bool echoListed=false,klatt80Listed=false,sc01Listed=false,sp0256Listed=false;
    for(size_t i=0;i<obs_property_list_item_count(engineList);++i){
        const std::string id=obs_property_list_item_string(engineList,i);
        echoListed|=id=="echo_ii";
        klatt80Listed|=id=="klatt80";
        sc01Listed|=id=="sc01_style";
        sp0256Listed|=id=="sp0256_style";
    }
    CHECK(echoListed&&klatt80Listed&&sc01Listed&&sp0256Listed);
    auto* cold=obs_get_source_defaults("hyperdsp_retro_speech");
    CHECK(std::string(obs_data_get_string(cold,"text"))=="Hello from HyperDSP.");
    auto visible=[&](const char* key){auto* v=obs_properties_get(p,key);return v&&obs_property_visible(v);};
    obs_data_set_string(cold,"engine","klatt1");obs_properties_apply_settings(p,cold);
    CHECK(visible("text")&&visible("espeak_range")&&!visible("mouth")&&!visible("sam_runtime_location")&&!visible("lpc_frames")&&!visible("tract_voice")&&!visible("sequence"));
    obs_data_set_bool(cold,"sequence_mode",true);obs_properties_apply_settings(p,cold);
    CHECK(visible("sequence")&&!visible("text"));
    obs_data_set_string(cold,"engine","tms5220_lpc");obs_properties_apply_settings(p,cold);
    CHECK(visible("lpc_frames")&&!visible("klatt80_script")&&!visible("sequence")&&!visible("text")&&visible("speech_mode_conflict"));
    obs_data_set_bool(cold,"sequence_mode",false);obs_data_set_string(cold,"engine","klatt80");obs_properties_apply_settings(p,cold);
    CHECK(visible("klatt80_script")&&visible("klatt80_mode")&&visible("klatt80_pitch_scale")&&visible("klatt80_rate")&&visible("klatt80_breathiness")&&visible("klatt80_preset")&&visible("klatt80_apply_preset")&&!visible("sc01_script")&&!visible("sc01_formant_shift")&&!visible("sp0256_bandwidth_scale")&&!visible("text")&&!visible("sequence")&&!visible("sequence_mode")&&!visible("sing")&&!visible("phonetic")&&!visible("lpc_frames")&&!visible("tract_score")&&!visible("speech_mode_conflict"));
    obs_data_set_string(cold,"engine","sc01_style");obs_properties_apply_settings(p,cold);
    CHECK(visible("sc01_script")&&visible("sc01_pitch")&&visible("sc01_rate")&&visible("sc01_formant_shift")&&visible("sc01_smooth")&&visible("sc01_inflection_depth")&&visible("sc01_insert_sample")&&!visible("sp0256_script")&&!visible("klatt80_script")&&!visible("klatt80_mode")&&!visible("text")&&!visible("sequence")&&!visible("sequence_mode")&&!visible("sing")&&!visible("phonetic")&&!visible("lpc_frames")&&!visible("tract_score")&&!visible("speech_mode_conflict"));
    obs_data_set_string(cold,"engine","sp0256_style");obs_properties_apply_settings(p,cold);
    CHECK(visible("sp0256_script")&&visible("sp0256_pitch")&&visible("sp0256_rate")&&visible("sp0256_formant_shift")&&visible("sp0256_bandwidth_scale")&&visible("sp0256_noise_level")&&visible("sp0256_insert_sample")&&!visible("sc01_script")&&!visible("klatt80_script")&&!visible("klatt80_mode")&&!visible("text")&&!visible("sequence")&&!visible("sequence_mode")&&!visible("sing")&&!visible("phonetic")&&!visible("lpc_frames")&&!visible("tract_score")&&!visible("speech_mode_conflict"));
    obs_data_set_string(cold,"engine","sam");obs_properties_apply_settings(p,cold);
    CHECK(visible("mouth")&&visible("sam_runtime_location")&&!visible("klatt80_script")&&!visible("klatt80_mode")&&!visible("sc01_script")&&!visible("sc01_formant_shift")&&!visible("sp0256_script")&&!visible("sp0256_bandwidth_scale")&&!visible("speech_mode_conflict")&&!visible("echo_runtime_location"));
    obs_data_release(cold);
    obs_properties_destroy(p);
    CHECK(actions(s).find("speak")!=std::string::npos);
    CHECK(!action(s,"speak")&&!action(s,"replay")&&!action(s,"unknown"));
    Capture c;
    obs_set_output_source(1,s);obs_source_set_audio_mixers(s,1);
    obs_source_inc_active(s);obs_source_set_audio_active(s,true);
    obs_source_add_audio_capture_callback(s,capture,&c);
    std::this_thread::sleep_for(100ms);CHECK(c.frames==0); // never speak on load
    // Default package has neither historical helper nor proprietary disk.
    obs_data_set_string(d,"engine","echo_ii");obs_source_update(s,d);
    std::atomic<unsigned> refreshes{0};
    auto refresh=[](void* p,calldata_t*){++*static_cast<std::atomic<unsigned>*>(p);};
    auto* signals=obs_source_get_signal_handler(s);
    signal_handler_connect(signals,"update_properties",refresh,&refreshes);
    CHECK(click(s,"speak"));
    CHECK(wait_for([&]{return status(s)=="Echo II helper unavailable"||status(s)=="Echo II Textalker disk required";}));
    CHECK(wait_for([&]{return refreshes>0;}));
    signal_handler_disconnect(signals,"update_properties",refresh,&refreshes);
    CHECK(c.frames==0);
    obs_data_set_string(d,"engine","sam");obs_source_update(s,d);
    CHECK(!action(s,"replay")&&!action(s,"unknown"));
    CHECK(click(s,"speak"));
    if(!backend){
        CHECK(wait_for([&]{return status(s)=="SAM backend unavailable";}));
        CHECK(c.frames==0);
    }else{
        CHECK(wait_for([&]{return status(s)=="Finished";}));
        std::fprintf(stderr,"RETRO_FIRST frames=%u nonzero=%u invalid=%u\n",c.frames.load(),c.nonzero.load(),c.invalid.load());
        CHECK(c.frames>30000&&c.frames<37000&&c.nonzero>10000&&c.invalid==0);
        // Verify both features together through a real OBS filter chain.
        auto* vd=obs_data_create();obs_data_set_double(vd,"output_db",-12);
        auto* vocoder=obs_source_create("hyperdsp_vocoder_filter","Retro vocoder",vd,nullptr);
        CHECK(vocoder);obs_data_release(vd);
        Capture combined;
        obs_source_remove_audio_capture_callback(s,capture,&c);
        obs_source_filter_add(s,vocoder);
        obs_source_add_audio_capture_callback(s,capture,&combined);
        CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(combined.frames>30000&&combined.frames<37000&&combined.nonzero>1000&&combined.invalid==0);
        std::printf("RETRO_VOCODER_OBS frames=%u nonzero=%u invalid=%u pass=1\n",combined.frames.load(),combined.nonzero.load(),combined.invalid.load());
        obs_source_remove_audio_capture_callback(s,capture,&combined);
        obs_source_filter_remove(s,vocoder);obs_source_release(vocoder);
        obs_source_add_audio_capture_callback(s,capture,&c);
        auto first=c.frames.load();
        CHECK(click(s,"replay"));CHECK(wait_for([&]{return c.frames>first+2000;}));
        CHECK(click(s,"stop"));CHECK(wait_for([&]{return status(s)=="Stopped";}));
        std::this_thread::sleep_for(50ms);auto stopped=c.frames.load();
        std::this_thread::sleep_for(150ms);CHECK(c.frames==stopped&&stopped<first*2);
        obs_data_set_string(d,"text",std::string(81,'A').c_str());obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid text (1-80 supported ASCII characters required)";}));
        CHECK(c.frames==stopped);
        obs_data_set_string(d,"text","HELLO THERE");obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>stopped+30000&&c.invalid==0);
        auto before_repeat=c.frames.load();
        obs_data_set_int(d,"repeat_count",2);obs_data_set_int(d,"repeat_gap",120);
        obs_data_set_int(d,"dac_bits",4);obs_data_set_int(d,"sample_hold",3);
        obs_source_update(s,d);
        const auto repeat_start=std::chrono::steady_clock::now();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto repeat_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-repeat_start).count();
        auto repeated=c.frames.load()-before_repeat;
        CHECK(repeated>60000&&repeated<75000&&repeat_ms>=1500&&c.invalid==0);
        // A replay in a long inter-repeat gap must be cancellable.
        obs_data_set_int(d,"repeat_gap",2000);obs_source_update(s,d);
        CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Repeat gap";}));
        CHECK(click(s,"stop"));CHECK(wait_for([&]{return status(s)=="Stopped";}));
        auto gap_stopped=c.frames.load();std::this_thread::sleep_for(150ms);CHECK(c.frames==gap_stopped);
        obs_data_set_int(d,"repeat_count",1);obs_data_set_int(d,"repeat_gap",0);
        obs_data_set_int(d,"dac_bits",8);obs_data_set_int(d,"sample_hold",1);
        obs_source_update(s,d);
        std::printf("RETRO_REPEAT frames=%u elapsed_ms=%lld gap_stop=1\n",repeated,(long long)repeat_ms);
        // Replay can apply new playback controls to cached reference PCM
        // without re-rendering, even when the edited text is invalid.
        auto before_mute=c.frames.load(),before_nonzero=c.nonzero.load();
        obs_data_set_string(d,"text","");obs_data_set_double(d,"volume",0);
        obs_source_update(s,d);
        CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>before_mute+30000&&c.nonzero-before_nonzero<100&&c.invalid==0);
        obs_data_set_string(d,"text","HELLO THERE");obs_data_set_double(d,"volume",1);
        obs_source_update(s,d);
        auto finished=c.frames.load();
        obs_data_set_string(d,"engine","missing-engine");obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Unknown speech engine";}));
        CHECK(c.frames==finished);
        obs_data_set_string(d,"engine","sam");obs_source_update(s,d);

        // Two active sources use the reference concurrently, not separate
        // processes. Releasing a source during playback must join its worker.
        auto* other=obs_source_create("hyperdsp_retro_speech","Second retro speech",d,nullptr);
        CHECK(other);
        Capture second;
        obs_set_output_source(2,other);obs_source_set_audio_mixers(other,1);
        obs_source_inc_active(other);obs_source_set_audio_active(other,true);
        obs_source_add_audio_capture_callback(other,capture,&second);
        CHECK(click(s,"speak")&&click(other,"speak"));
        CHECK(wait_for([&]{return c.frames>finished+2000&&second.frames>2000;}));
        CHECK(wait_for([&]{return status(s)=="Finished"&&status(other)=="Finished";}));
        CHECK(second.frames>30000&&second.frames<37000&&second.invalid==0);
        auto secondFinished=second.frames.load();
        CHECK(click(other,"replay"));CHECK(wait_for([&]{return second.frames>secondFinished+2000;}));
        obs_source_remove_audio_capture_callback(other,capture,&second);
        obs_source_dec_active(other);obs_set_output_source(2,nullptr);
        obs_source_release(other);obs_wait_for_destroy_queue();
        CHECK(c.invalid==0);
        // Compare an actual two-phrase sequence against separately
        // rendered phrases, with a 200 ms silence between them.
        auto before=c.frames.load();
        obs_data_set_int(d,"pitch",100);obs_data_set_int(d,"speed",60);obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto second_voice=c.frames.load()-before;
        obs_data_set_int(d,"pitch",64);obs_data_set_int(d,"speed",72);obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto first_voice=c.frames.load()-before;
        obs_data_set_bool(d,"sequence_mode",true);
        obs_data_set_string(d,"sequence","HELLO THERE\n@pause 200\n@voice 100 60 128 128\nHELLO THERE");
        obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto sequence_frames=c.frames.load()-before;
        CHECK(std::abs(double(sequence_frames)-first_voice-second_voice-9600)<250&&c.invalid==0);
        // Reject the whole malformed score before emitting any phrase;
        // the previous successful render remains available for replay.
        obs_data_set_string(d,"sequence","HELLO THERE\n@voice 999 72 128 128\nHELLO THERE");obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid speech sequence";}));
        CHECK(c.frames==before);
        CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(std::abs(double(c.frames.load()-before)-sequence_frames)<250);
        // Reject excessive aggregate duration without losing the cache.
        obs_data_set_string(d,"sequence","HELLO THERE\n@pause 5000\n@pause 5000\n@pause 5000\n@pause 5000");obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Speech sequence render rejected or too long";}));
        CHECK(c.frames==before);
        // Tempo-based rests and rhythmic retriggers share the same
        // bounded sequence cache. 4 sixteenth notes at 240 BPM = 250 ms.
        obs_data_set_string(d,"sequence","@tempo 240\n@repeat 2\nHELLO THERE\n@rest 4");
        obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto rhythmic=c.frames.load()-before;
        CHECK(std::abs(double(rhythmic)-2*first_voice-12000)<250&&c.invalid==0);
        obs_data_set_string(d,"sequence","HELLO THERE\n@repeat 2\n@rest 4");obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid speech sequence";}));
        CHECK(c.frames==before);
        std::printf("RETRO_RHYTHM frames=%u pass=1\n",rhythmic);
        std::printf("RETRO_SEQUENCE first=%u second=%u sequence=%u pass=1\n",first_voice,second_voice,sequence_frames);
    }
    // A separate actual text-to-speech backend, never a SAM fallback.
    obs_data_set_bool(d,"sequence_mode",false);
    obs_data_set_string(d,"text","HELLO THERE");
    obs_data_set_string(d,"engine","klatt1");
    obs_data_set_int(d,"dac_bits",16);
    obs_source_update(s,d);
    auto voiceBefore=c.frames.load(),voiceNonzero=c.nonzero.load();
    CHECK(click(s,"speak"));
    const bool klatt=std::string(argv[4])=="ON";
    if(klatt){
        CHECK(wait_for([&]{return status(s)=="Finished";}));
        auto firstKlatt=c.frames.load()-voiceBefore;
        obs_data_set_int(d,"espeak_gap",20);obs_data_set_int(d,"espeak_range",0);
        obs_source_update(s,d);
        auto spacedBefore=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>spacedBefore+firstKlatt+2000&&c.invalid==0);
        obs_data_set_int(d,"espeak_gap",0);obs_data_set_int(d,"espeak_range",50);
        obs_source_update(s,d);
        std::printf("RETRO_KLATT_PROSODY pass=1\n");

        CHECK(firstKlatt>10000&&firstKlatt<150000&&c.nonzero>voiceNonzero+1000&&c.invalid==0);
        obs_data_set_string(d,"engine","espeak_robot");obs_data_set_string(d,"text","SYSTEM READY");
        obs_source_update(s,d);voiceBefore=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>voiceBefore+10000&&c.invalid==0);
        const char* voices[]={"klatt1","klatt2","klatt3","klatt4","klatt5","espeak","espeak_robot"};
        std::array<uint64_t,7> hashes{};
        for(unsigned v=0;v<7;++v){
            obs_data_set_string(d,"engine",voices[v]);
            obs_data_set_string(d,"text","HELLO");obs_source_update(s,d);
            const auto before=c.frames.load(),nz=c.nonzero.load();
            c.fingerprint=14695981039346656037ULL;
            CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
            CHECK(c.frames>before+5000&&c.nonzero>nz+500&&c.invalid==0);
            hashes[v]=c.fingerprint.load();
            for(unsigned i=0;i<v;++i)CHECK(hashes[i]!=hashes[v]);
        }
        std::printf("RETRO_ESPEAK_VARIANTS distinct=7 pass=1\n");
        auto prior=c.frames.load();
        obs_data_set_bool(d,"sing",true);obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="eSpeak voices do not support SAM singing or phonetic input";}));
        CHECK(c.frames==prior);
        CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>prior+10000);
        std::printf("RETRO_KLATT first=%u total=%u pass=1\n",firstKlatt,c.frames.load()-voiceBefore);
    }else{
        CHECK(wait_for([&]{return status(s)=="eSpeak NG backend unavailable";}));
        CHECK(c.frames==voiceBefore);
    }
    // Clean-room Klatt-80 cascade/parallel frame synthesizer (10 kHz native rate).
    obs_data_set_string(d,"engine","klatt80");
    obs_data_set_bool(d,"sequence_mode",false);obs_data_set_bool(d,"sing",false);obs_data_set_bool(d,"phonetic",false);
    obs_data_set_int(d,"dac_bits",16);obs_data_set_int(d,"sample_hold",1);
    obs_data_set_int(d,"repeat_count",1);obs_data_set_double(d,"volume",1);
    {const std::string script=obs_data_get_default_string(d,"klatt80_script");obs_data_set_string(d,"klatt80_script",script.c_str());} // copy first: aliased set is a heap-UAF in libobs
    obs_source_update(s,d);
    auto k80Before=c.frames.load(),k80Nonzero=c.nonzero.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    auto k80Frames=c.frames.load()-k80Before;
    // Default script is 690 ms -> ~33120 frames at 48 kHz.
    CHECK(k80Frames>31000&&k80Frames<35500&&c.nonzero>k80Nonzero+5000&&c.invalid==0);
    // Malformed script must reject cleanly without replacing cached Klatt-80 audio.
    obs_data_set_string(d,"klatt80_script","dur=100 badparam=42\n");obs_source_update(s,d);
    auto k80BadBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid Klatt-80 frame script";}));
    CHECK(c.frames==k80BadBefore);
    CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(std::abs(double(c.frames.load()-k80BadBefore)-k80Frames)<300);
    // Non-default Klatt-80 chip tweaks & explicit preset button produce valid audio.
    obs_data_set_int(d,"klatt80_mode",1);
    obs_data_set_double(d,"klatt80_pitch_scale",1.25);
    obs_data_set_double(d,"klatt80_rate",1.2);
    obs_data_set_double(d,"klatt80_breathiness",8.0);
    obs_data_set_int(d,"klatt80_preset",2);
    obs_source_update(s,d);
    CHECK(click(s,"klatt80_apply_preset"));
    auto k80TweakBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.frames>k80TweakBefore+15000&&c.invalid==0);
    obs_data_set_int(d,"klatt80_mode",-1);
    obs_data_set_double(d,"klatt80_pitch_scale",1.0);
    obs_data_set_double(d,"klatt80_rate",1.0);
    obs_data_set_double(d,"klatt80_breathiness",0.0);
    std::printf("RETRO_KLATT80_OBS frames=%u pass=1\n",k80Frames);
    // Clean-room SC-01-style analog formant synthesizer (10 kHz native rate).
    obs_data_set_string(d,"engine","sc01_style");
    obs_data_set_bool(d,"sequence_mode",false);obs_data_set_bool(d,"sing",false);obs_data_set_bool(d,"phonetic",false);
    obs_data_set_int(d,"dac_bits",16);obs_data_set_int(d,"sample_hold",1);
    obs_data_set_int(d,"repeat_count",1);obs_data_set_double(d,"volume",1);
    obs_data_set_double(d,"sc01_pitch",110.0);obs_data_set_double(d,"sc01_rate",1.0);
    obs_data_set_double(d,"sc01_formant_shift",1.0);obs_data_set_double(d,"sc01_smooth",1.0);obs_data_set_double(d,"sc01_inflection_depth",1.0);
    {const std::string script=obs_data_get_default_string(d,"sc01_script");obs_data_set_string(d,"sc01_script",script.c_str());} // copy first: aliased set is a heap-UAF in libobs
    obs_source_update(s,d);
    auto sc01Before=c.frames.load(),sc01Nonzero=c.nonzero.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    auto sc01Frames=c.frames.load()-sc01Before;
    // Default script is 920 ms -> ~44160 frames at 48 kHz.
    CHECK(sc01Frames>41500&&sc01Frames<47000&&c.nonzero>sc01Nonzero+5000&&c.invalid==0);
    // Malformed script must reject cleanly without replacing cached SC-01-style audio.
    obs_data_set_string(d,"sc01_script","NO_SUCH_PHONEME:9");obs_source_update(s,d);
    auto sc01BadBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid SC-01-style phoneme script";}));
    CHECK(c.frames==sc01BadBefore);
    CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(std::abs(double(c.frames.load()-sc01BadBefore)-sc01Frames)<300);
    // Non-default SC-01 chip tweaks + sample-script button produce valid audio.
    CHECK(click(s,"sc01_insert_sample"));
    obs_data_set_double(d,"sc01_formant_shift",1.15);
    obs_data_set_double(d,"sc01_smooth",0.5);
    obs_data_set_double(d,"sc01_inflection_depth",1.5);
    obs_source_update(s,d);
    auto sc01TweakBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.frames>sc01TweakBefore+35000&&c.invalid==0);
    obs_data_set_double(d,"sc01_formant_shift",1.0);obs_data_set_double(d,"sc01_smooth",1.0);obs_data_set_double(d,"sc01_inflection_depth",1.0);
    std::printf("RETRO_SC01_OBS frames=%u pass=1\n",sc01Frames);
    // Clean-room SP0256-style 12-pole LPC allophone synthesizer (10 kHz native rate).
    obs_data_set_string(d,"engine","sp0256_style");
    obs_data_set_bool(d,"sequence_mode",false);obs_data_set_bool(d,"sing",false);obs_data_set_bool(d,"phonetic",false);
    obs_data_set_int(d,"dac_bits",16);obs_data_set_int(d,"sample_hold",1);
    obs_data_set_int(d,"repeat_count",1);obs_data_set_double(d,"volume",1);
    obs_data_set_double(d,"sp0256_pitch",115.0);obs_data_set_double(d,"sp0256_rate",1.0);
    obs_data_set_double(d,"sp0256_formant_shift",1.0);obs_data_set_double(d,"sp0256_bandwidth_scale",1.0);obs_data_set_double(d,"sp0256_noise_level",1.0);
    {const std::string script=obs_data_get_default_string(d,"sp0256_script");obs_data_set_string(d,"sp0256_script",script.c_str());} // copy first: aliased set is a heap-UAF in libobs
    obs_source_update(s,d);
    auto sp0256Before=c.frames.load(),sp0256Nonzero=c.nonzero.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    auto sp0256Frames=c.frames.load()-sp0256Before;
    // Default script is 675 ms -> ~32400 frames at 48 kHz.
    CHECK(sp0256Frames>30000&&sp0256Frames<35000&&c.nonzero>sp0256Nonzero+5000&&c.invalid==0);
    // Malformed script must reject cleanly without replacing cached SP0256-style audio.
    obs_data_set_string(d,"sp0256_script","NO_SUCH_ALLOPHONE:9.0");obs_source_update(s,d);
    auto sp0256BadBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid SP0256-style allophone script";}));
    CHECK(c.frames==sp0256BadBefore);
    CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(std::abs(double(c.frames.load()-sp0256BadBefore)-sp0256Frames)<300);
    // Non-default SP0256 chip tweaks + sample-script button produce valid audio.
    CHECK(click(s,"sp0256_insert_sample"));
    obs_data_set_double(d,"sp0256_formant_shift",1.2);
    obs_data_set_double(d,"sp0256_bandwidth_scale",0.65);
    obs_data_set_double(d,"sp0256_noise_level",1.6);
    obs_source_update(s,d);
    auto sp0256TweakBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.frames>sp0256TweakBefore+28000&&c.invalid==0);
    obs_data_set_double(d,"sp0256_formant_shift",1.0);obs_data_set_double(d,"sp0256_bandwidth_scale",1.0);obs_data_set_double(d,"sp0256_noise_level",1.0);
    std::printf("RETRO_SP0256_OBS frames=%u pass=1\n",sp0256Frames);
    // Original synthetic LPC frames (no historical vocabulary ROM).
    const char* fixture="c328263cdc1c4f631ad398c634a6318d694c631ad398c634a6118062c223108108442002f0";
    std::vector<int16_t> native;
    CHECK(hyperdsp::render_tms5220(fixture,native)&&native.size()==4801);
    uint64_t referenceHash=14695981039346656037ULL;
    for(uint16_t x:native){referenceHash=(referenceHash^(x&255))*1099511628211ULL;referenceHash=(referenceHash^(x>>8))*1099511628211ULL;}
    CHECK(referenceHash==0xf34a0e686d649aefULL);
    CHECK(!hyperdsp::render_tms5220("c328",native)&&native.size()==4801);
    CHECK(!hyperdsp::render_tms5220("xyz",native)&&native.size()==4801);
    CHECK(!hyperdsp::render_tms5220(std::string(fixture)+"00",native));
    obs_data_set_string(d,"engine","tms5220_lpc");obs_data_set_string(d,"lpc_frames",fixture);
    obs_data_set_bool(d,"sing",false);obs_data_set_bool(d,"phonetic",false);
    obs_data_set_bool(d,"sequence_mode",false);obs_data_set_int(d,"dac_bits",16);
    obs_data_set_int(d,"repeat_count",1);obs_data_set_int(d,"sample_hold",1);
    obs_source_update(s,d);
    auto lpcBefore=c.frames.load(),lpcNonzero=c.nonzero.load();
    CHECK(action(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    auto lpcFrames=c.frames.load()-lpcBefore;
    CHECK(lpcFrames>28500&&lpcFrames<29100&&c.nonzero>lpcNonzero+10000&&c.invalid==0);
    // Malformed/truncated input must not replace the valid LPC cache.
    obs_data_set_string(d,"lpc_frames","c328");obs_source_update(s,d);
    auto lpcPrior=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid TMS5220 LPC frame stream";}));
    CHECK(c.frames==lpcPrior);
    CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(std::abs(double(c.frames.load()-lpcPrior)-lpcFrames)<250);
    auto actionPrior=c.frames.load();
    CHECK(action(s,"replay"));CHECK(wait_for([&]{return c.frames>actionPrior+2000;}));
    CHECK(action(s,"stop"));CHECK(wait_for([&]{return status(s)=="Stopped";}));
    std::this_thread::sleep_for(80ms);auto actionStopped=c.frames.load();
    std::this_thread::sleep_for(150ms);CHECK(c.frames==actionStopped);
    CHECK(action(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(std::abs(double(c.frames.load()-actionStopped)-lpcFrames)<250);
    obs_source_set_enabled(s,false);
    CHECK(!action(s,"speak")&&!action(s,"replay"));
    obs_source_set_enabled(s,true);
    std::printf("RETRO_NATIVE_ACTIONS pass=1\n");
    std::printf("RETRO_TMS5220 frames=%u pass=1\n",lpcFrames);
    // Analyze original voiced / unvoiced / silent material, then actually
    // decode the resulting native chip frames. No external ROM or decoder.
    std::vector<int16_t> signal(4800);
    uint32_t rng=12345;
    for(size_t i=0;i<signal.size();++i){
        rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
        if(i<2400)signal[i]=int16_t(8000*std::sin(2*std::numbers::pi*200*i/8000.));
        else if(i<4000)signal[i]=int16_t(int(rng%6000)-3000);
    }
    std::string encoded;
    CHECK(hyperdsp::encode_tms5220_pcm(signal,8000,encoded));
    CHECK(hyperdsp::render_tms5220(encoded,native));
    CHECK(native.size()>4700&&native.size()<5600);
    unsigned voiced=0,unvoiced=0,silence=0;
    size_t bit=0;
    auto get=[&](unsigned n){
        unsigned value=0;
        for(unsigned j=0;j<n;++j,++bit){
            auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
            unsigned byte=digit(encoded[2*(bit/8)])*16+digit(encoded[2*(bit/8)+1]);
            value=(value<<1)|((byte>>(bit%8))&1);
        }
        return value;
    };
    for(unsigned i=0;i<24;++i){
        unsigned energy=get(4);CHECK(energy!=15);
        if(!energy){++silence;continue;}
        CHECK(get(1)==0);
        unsigned pitch=get(6);
        if(pitch){++voiced;CHECK(pitch>=23&&pitch<=29);get(25);get(14);}
        else{++unvoiced;get(18);}
    }
    CHECK(get(4)==15&&voiced>=9&&unvoiced>=5&&silence>=2);
    const auto previousEncoded=encoded;
    CHECK(!hyperdsp::encode_tms5220_pcm(signal,44100,encoded)&&encoded==previousEncoded);
    CHECK(!hyperdsp::encode_tms5220_pcm({},8000,encoded)&&encoded==previousEncoded);
    std::printf("RETRO_LPC_ENCODER voiced=%u unvoiced=%u silence=%u samples=%zu pass=1\n",voiced,unvoiced,silence,native.size());
    // Text uses our packaged speech front end but final sound comes only
    // from the actual chip, at its own sample rate.
    obs_data_set_string(d,"engine","tms5220_text");
    obs_data_set_string(d,"text","HELLO THERE");obs_source_update(s,d);
    const auto textBefore=c.frames.load(),textNz=c.nonzero.load();
    CHECK(click(s,"speak"));
    if(klatt){
        CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>textBefore+15000&&c.frames<textBefore+80000&&c.nonzero>textNz+3000&&c.invalid==0);
        auto textFrames=c.frames.load()-textBefore;
        auto before=c.frames.load();
        obs_data_set_bool(d,"sequence_mode",true);
        obs_data_set_string(d,"sequence","HELLO THERE\n@pause 200\nHELLO THERE");
        obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto seqFrames=c.frames.load()-before;
        CHECK(std::abs(double(seqFrames)-2*textFrames-9600)<300&&c.invalid==0);
        obs_data_set_bool(d,"sequence_mode",false);
        obs_data_set_string(d,"text","SYSTEM READY");obs_source_update(s,d);
        before=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        auto other=c.frames.load()-before;
        CHECK(other>10000&&other!=textFrames&&c.invalid==0);
        std::printf("RETRO_TMS5220_TEXT frames=%u sequence=%u other=%u pass=1\n",textFrames,seqFrames,other);
    }else{
        CHECK(wait_for([&]{return status(s)=="eSpeak NG backend unavailable";}));
        CHECK(c.frames==textBefore);
    }

    // A uniform 17.15 cm closed/open acoustic tube should resonate
    // near 500, 1500 and 2500 Hz, not at arbitrary formant constants.
    hyperdsp::VocalTract tract;
    std::array<double,10> tube{};tube.fill(1);
    tract.set_areas(tube);
    std::array<double,2000> impulse{};
    for(size_t j=0;j<impulse.size();++j)impulse[j]=tract.step(j==0?1:0);
    auto response=[&](double hz){
        double re=0,im=0;
        for(size_t j=0;j<impulse.size();++j){
            const double phase=2*std::numbers::pi*hz*j/hyperdsp::tract_rate;
            re+=impulse[j]*std::cos(phase);im+=impulse[j]*std::sin(phase);
        }
        return std::hypot(re,im);
    };
    CHECK(response(500)>3*response(1000)&&response(1500)>3*response(1000)&&response(2500)>3*response(2000));
    // Closing the velum must preserve the original oral-only response.
    hyperdsp::VocalTract closed,opened;
    closed.set_areas(tube);opened.set_areas(tube);
    closed.set_velum(0);opened.set_velum(1.5);
    double oralEnergy=0,nasalEnergy=0,difference=0;
    for(unsigned j=0;j<2000;++j){
        double a=closed.step(j==0?1:0),b=opened.step(j==0?1:0);
        CHECK(a==impulse[j]&&closed.nasal_output()==0);
        oralEnergy+=a*a;nasalEnergy+=opened.nasal_output()*opened.nasal_output();
        difference+=(a-b)*(a-b);
    }
    CHECK(nasalEnergy>.01&&difference>.01&&std::isfinite(nasalEnergy));
    // Close an oral constriction and open the velum: nasal radiation
    // must dominate, not a filtered copy of the oral output.
    auto blocked=tube;blocked[9]=.05;
    hyperdsp::VocalTract nasal;nasal.set_areas(blocked);nasal.set_velum(1.5);
    double mouth=0,nose=0;
    for(unsigned j=0;j<2000;++j){
        double a=nasal.step(j==0?1:0);
        mouth+=a*a;nose+=nasal.nasal_output()*nasal.nasal_output();
    }
    CHECK(nose>mouth*2);
    std::vector<std::vector<int16_t>> newPhones;
    for(const char* name:{"M","N","NG","Z","ZH","V","TH","DH","P","B","T","D","K","G"}){
        std::vector<int16_t> phone;
        CHECK(hyperdsp::render_tract_score(std::string(name)+":200:125",phone)&&phone.size()==4000);
        for(const auto& prior:newPhones)CHECK(phone!=prior);
        newPhones.push_back(std::move(phone));
    }
    std::vector<int16_t> nasalPcm,stopPcm;
    CHECK(hyperdsp::render_tract_score("M:180:125 AE:200:125 N:180:125 NG:180:125",nasalPcm)&&nasalPcm.size()==14800);
    CHECK(hyperdsp::render_tract_score("P:120:125 AA:200:125 T:120:125 AA:200:125 K:120:125 AA:200:125",stopPcm)&&stopPcm.size()==19200);
    // A plosive must have closure and release, not steady white noise.
    double closure=0,release=0;
    for(unsigned j=300;j<1200;++j)closure+=double(stopPcm[j])*stopPcm[j];
    for(unsigned j=1800;j<2300;++j)release+=double(stopPcm[j])*stopPcm[j];
    CHECK(release>100*closure&&release>10000);
    std::printf("RETRO_TRACT_NASAL nose=%g mouth=%g coupling=%g release=%g pass=1\n",nose,mouth,difference,release);
    std::vector<int16_t> tractPcm,otherPcm;
    CHECK(hyperdsp::render_tract_score("AA:300:125 IY:300:125",tractPcm));
    CHECK(tractPcm.size()==12000);
    // Fundamental follows the explicit score independently of area.
    std::vector<int16_t> lowVoice,highVoice;
    CHECK(hyperdsp::render_tract_score("AA:400:125",lowVoice));
    CHECK(hyperdsp::render_tract_score("AA:400:250",highVoice));
    auto spectral=[&](const std::vector<int16_t>& data,double freq){
        double re=0,im=0;
        for(size_t j=2000;j<6000;++j){
            double phase=2*std::numbers::pi*freq*j/hyperdsp::tract_rate;
            re+=data[j]*std::cos(phase);im+=data[j]*std::sin(phase);
        }
        return std::hypot(re,im);
    };
    CHECK(spectral(lowVoice,125)>1000&&spectral(highVoice,250)>1000);
    CHECK(spectral(highVoice,250)>20*spectral(highVoice,125));
    CHECK(spectral(lowVoice,125)>20*spectral(lowVoice,187.5));
    const double lowFundamental=spectral(lowVoice,125),highFundamental=spectral(highVoice,250);
    CHECK(hyperdsp::render_tract_score("AA:100:125 SIL:300:125",highVoice));
    for(size_t j=7500;j<highVoice.size();++j)CHECK(std::abs(int(highVoice[j]))<=2);
    std::printf("RETRO_TRACT_PITCH low=%g high=%g pass=1\n",lowFundamental,highFundamental);

    CHECK(hyperdsp::render_tract_score("AA:300:125 IY:300:125",otherPcm)&&tractPcm==otherPcm);
    CHECK(hyperdsp::render_tract_score("IY:300:125 AA:300:125",otherPcm)&&tractPcm!=otherPcm);
    CHECK(!hyperdsp::render_tract_score("AA:300:125 BAD:200:125",otherPcm)&&otherPcm.size()==12000);
    CHECK(!hyperdsp::render_tract_score("AA:1000000:125",otherPcm));
    CHECK(!hyperdsp::render_tract_score("AA:100:0",otherPcm));
    CHECK(hyperdsp::render_tract_score("HH:100:125 EH:180:125 L:80:125 OW:250:125",otherPcm));
    CHECK(otherPcm.size()==12200);
    // Real OBS, without dependence on either text helper.
    obs_data_set_string(d,"engine","kelly_lochbaum");
    obs_data_set_string(d,"tract_score","HH:100:125 EH:180:125 L:80:125 OW:250:125");
    obs_data_set_bool(d,"sequence_mode",false);obs_source_update(s,d);
    auto tractBefore=c.frames.load(),tractNz=c.nonzero.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    auto tractFrames=c.frames.load()-tractBefore;
    CHECK(tractFrames>28500&&tractFrames<29600&&c.nonzero>tractNz+3000&&c.invalid==0);
    obs_data_set_string(d,"tract_score","UNKNOWN:100:125");obs_source_update(s,d);
    auto badBefore=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Invalid vocal tract score";}));
    CHECK(c.frames==badBefore);
    CHECK(click(s,"replay"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(std::abs(double(c.frames.load()-badBefore)-tractFrames)<250);
    obs_data_set_string(d,"tract_score","M:180:125 AE:200:125 N:180:125 NG:180:125");
    obs_source_update(s,d);
    auto nasalBefore=c.frames.load(),nasalNz=c.nonzero.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.frames>nasalBefore+35000&&c.frames<nasalBefore+36000&&c.nonzero>nasalNz+3000&&c.invalid==0);
    // Explicit token boundaries: no guessing within an unknown phone.
    std::string generated;
    CHECK(hyperdsp::tract_score_from_espeak("h_@_l_'oU D_e@\n",64,72,generated));
    CHECK(generated.find("HH:")!=std::string::npos&&generated.find("DH:")!=std::string::npos);
    CHECK(generated.find("OW:")!=std::string::npos&&generated.find("EH:")!=std::string::npos);
    const auto originalScore=generated;
    CHECK(!hyperdsp::tract_score_from_espeak("h_FAKE",64,72,generated)&&generated==originalScore);
    CHECK(!hyperdsp::tract_score_from_espeak("",64,72,generated)&&generated==originalScore);
    CHECK(hyperdsp::render_tract_score(generated,otherPcm));
    CHECK(hyperdsp::tract_score_from_espeak("d_'eI_z_i d_'eI_z_i",64,72,generated));
    CHECK(hyperdsp::render_tract_score(generated,otherPcm));
    CHECK(hyperdsp::tract_score_from_espeak("D_@2 k_w_'I_k b_r_'aU_n f_'0_k_s dZ_'V_m_p_s ,oU_v_3 D_@2 l_'eI_z_i d_'u:",64,72,generated));
    CHECK(hyperdsp::render_tract_score(generated,otherPcm));
    CHECK(hyperdsp::tract_score_from_espeak("h_@_l_'oU D_e@",64,144,generated));
    CHECK(hyperdsp::render_tract_score(generated,otherPcm)&&otherPcm.size()>10000);
    obs_data_set_string(d,"engine","kelly_lochbaum_text");
    obs_data_set_string(d,"text","Hello there");obs_source_update(s,d);
    auto physicalBefore=c.frames.load(),physicalNz=c.nonzero.load();
    CHECK(click(s,"speak"));
    if(klatt){
        CHECK(wait_for([&]{return status(s)=="Finished";}));
        const auto frames=c.frames.load()-physicalBefore;
        CHECK(frames>15000&&frames<100000&&c.nonzero>physicalNz+3000&&c.invalid==0);
        auto secondBefore=c.frames.load();
        obs_data_set_string(d,"text","Daisy daisy");obs_source_update(s,d);
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>secondBefore+15000&&c.invalid==0);
        std::printf("RETRO_TRACT_TEXT frames=%u second=%u pass=1\n",frames,c.frames.load()-secondBefore);
        obs_data_set_int(d,"tract_expression",100);
        obs_data_set_string(d,"text","Hello there.");
        obs_source_update(s,d);
        c.fingerprint=14695981039346656037ULL;
        auto start=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        auto statementHash=c.fingerprint.load();auto statementFrames=c.frames.load()-start;
        obs_data_set_string(d,"text","Hello there?");obs_source_update(s,d);
        c.fingerprint=14695981039346656037ULL;start=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.fingerprint!=statementHash&&std::abs(double(c.frames.load()-start)-statementFrames)<250&&c.invalid==0);
        obs_data_set_int(d,"tract_expression",0);
        obs_source_update(s,d);
        std::printf("RETRO_EXPRESSION_OBS pass=1\n");

    }else{
        CHECK(wait_for([&]{return status(s)=="eSpeak NG backend unavailable";}));
        CHECK(c.frames==physicalBefore);
    }
    // Compare native acoustic response to the recorded formants in
    // Story, Titze & Hoffman (1996), Table 4, not a synthetic target.
    using Geometry=hyperdsp::TractGeometry;
    auto formants=[&](const std::array<double,10>& areas){
        hyperdsp::VocalTract model;model.set_areas(areas);
        std::array<double,1600> wave{};
        for(size_t i=0;i<wave.size();++i)wave[i]=model.step(i==0?1.:0.);
        std::array<double,3> result{};
        double prev=0,peak=0;unsigned found=0;
        for(unsigned hz=50;hz<=5000&&found<3;hz+=5){
            double re=0,im=0;
            for(size_t i=0;i<wave.size();++i){
                double angle=2*std::numbers::pi*hz*i/hyperdsp::tract_rate;
                re+=wave[i]*std::cos(angle);im+=wave[i]*std::sin(angle);
            }
            const double value=std::hypot(re,im);
            if(peak>prev&&peak>=value)result[found++]=hz-5;
            prev=peak;peak=value;
        }
        return result;
    };
    struct Anchor{const char* name;std::array<double,3> measured;};
    const Anchor anchors[]={{"IY",{333,2332,2986}},{"AA",{754,1195,2685}},{"UW",{389,987,2299}}};
    double oldError=0,newError=0;
    for(const auto& anchor:anchors){
        std::array<double,10> original{},mri{};
        CHECK(hyperdsp::tract_phone_areas(anchor.name,Geometry::Illustrative,original));
        CHECK(hyperdsp::tract_phone_areas(anchor.name,Geometry::MeasuredAnchors,mri)&&original!=mri);
        const auto before=formants(original),after=formants(mri);
        for(unsigned j=0;j<3;++j){
            CHECK(before[j]>0&&after[j]>0);
            oldError+=std::abs(before[j]-anchor.measured[j])/anchor.measured[j];
            newError+=std::abs(after[j]-anchor.measured[j])/anchor.measured[j];
        }
        std::printf("RETRO_MRI %s old=%g,%g,%g measured-derived=%g,%g,%g\n",anchor.name,before[0],before[1],before[2],after[0],after[1],after[2]);
    }
    CHECK(newError<oldError);
    std::array<double,10> original{},mri{};
    CHECK(hyperdsp::tract_phone_areas("EH",Geometry::Illustrative,original));
    CHECK(hyperdsp::tract_phone_areas("EH",Geometry::MeasuredAnchors,mri)&&original==mri);
    CHECK(!hyperdsp::tract_phone_areas("UNKNOWN",Geometry::MeasuredAnchors,mri)&&original==mri);
    CHECK(hyperdsp::render_tract_score("IY:200:125 AA:200:125 UW:200:125",tractPcm));
    CHECK(hyperdsp::render_tract_score("IY:200:125 AA:200:125 UW:200:125",otherPcm,Geometry::Illustrative)&&tractPcm==otherPcm);
    CHECK(hyperdsp::render_tract_score("IY:200:125 AA:200:125 UW:200:125",otherPcm,Geometry::MeasuredAnchors)&&tractPcm.size()==otherPcm.size()&&tractPcm!=otherPcm);
    // Exercise the actual source property and selected renderer.
    obs_data_set_string(d,"engine","kelly_lochbaum");
    obs_data_set_string(d,"tract_score","IY:200:125 AA:200:125 UW:200:125");
    obs_data_set_string(d,"tract_geometry","illustrative");obs_source_update(s,d);
    auto* geometryProps=obs_source_properties(s);
    CHECK(obs_properties_get(geometryProps,"tract_geometry"));
    obs_properties_destroy(geometryProps);
    c.fingerprint=14695981039346656037ULL;
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    auto originalHash=c.fingerprint.load();
    obs_data_set_string(d,"tract_geometry","measured_anchors");obs_source_update(s,d);
    c.fingerprint=14695981039346656037ULL;
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.fingerprint!=originalHash&&c.invalid==0);
    // Higher-resolution acoustic solver: 4x spatial and temporal
    // resolution at the same nominal tract length, with a 20 kHz output.
    double highError=0;
    for(const auto& anchor:anchors){
        std::array<double,40> areas{};
        CHECK(hyperdsp::tract_phone_areas_high_resolution(anchor.name,areas));
        hyperdsp::HighResolutionVocalTract model;model.set_areas(areas);
        std::array<double,6400> wave{};
        for(size_t i=0;i<wave.size();++i)wave[i]=model.step(i==0?1.:0.);
        std::array<double,3> peaks{};
        double prev=0,peak=0;unsigned found=0;
        for(unsigned hz=50;hz<=5000&&found<3;hz+=5){
            double re=0,im=0;
            for(size_t i=0;i<wave.size();++i){
                double angle=2*std::numbers::pi*hz*i/hyperdsp::HighResolutionVocalTract::rate;
                re+=wave[i]*std::cos(angle);im+=wave[i]*std::sin(angle);
            }
            const double value=std::hypot(re,im);
            if(peak>prev&&peak>=value)peaks[found++]=hz-5;
            prev=peak;peak=value;
        }
        CHECK(found==3);
        for(unsigned j=0;j<3;++j)highError+=std::abs(peaks[j]-anchor.measured[j])/anchor.measured[j];
        if(std::string_view(anchor.name)=="AA")CHECK(std::abs(peaks[0]-754)<std::abs(875-754));
        std::printf("RETRO_MRI_HIRES %s peaks=%g,%g,%g\n",anchor.name,peaks[0],peaks[1],peaks[2]);
    }
    CHECK(highError/9<.15);
    std::vector<int16_t> highPcm,highRepeat;
    const auto high=Geometry::MeasuredHighResolution;
    const auto score="IY:200:125 AA:200:125 UW:200:125 M:150:125 S:100:125 T:100:125";
    CHECK(hyperdsp::render_tract_score(score,highPcm,high)&&highPcm.size()==19000);
    CHECK(hyperdsp::render_tract_score(score,highRepeat,high)&&highPcm==highRepeat);
    CHECK(hyperdsp::render_tract_score(score,otherPcm,Geometry::MeasuredAnchors)&&otherPcm.size()==highPcm.size()&&otherPcm!=highPcm);
    CHECK(!hyperdsp::render_tract_score("BOGUS:200:125",highRepeat,high)&&highRepeat==highPcm);
    // A stopped/replaced generation must never replace successful PCM.
    for(const auto profile:{Geometry::Illustrative,Geometry::MeasuredAnchors,high}){
        unsigned polls=0;
        CHECK(!hyperdsp::render_tract_score("AA:2000:125 AA:2000:125",highRepeat,profile,[&]{return ++polls<8;}));
        CHECK(polls==8&&highRepeat==highPcm);
    }
    CHECK(!hyperdsp::tract_phone_areas("AA",high,mri));
    std::array<double,40> extended{};
    CHECK(hyperdsp::tract_phone_areas_high_resolution("EH",extended));
    for(unsigned i=0;i<40;++i)CHECK(extended[i]==original[i/4]);
    const auto unchanged=extended;
    CHECK(!hyperdsp::tract_phone_areas_high_resolution("UNKNOWN",extended)&&extended==unchanged);
    // 20 ms at 80 kHz polls 7 times in synthesis plus the initial
    // poll, then one kernel preparation poll. Cancel at the second
    // decimation check, before PCM commit.
    unsigned decimationPolls=0;
    CHECK(!hyperdsp::render_tract_score("AA:20:125",highRepeat,high,[&]{return ++decimationPolls<11;}));
    CHECK(decimationPolls==11&&highRepeat==highPcm);
    // Explicit endpoints control a phase-continuous within-phone pitch
    // glide; the old three-field syntax keeps its short boundary ramp.
    for(const auto profile:{Geometry::Illustrative,Geometry::MeasuredAnchors,high}){
        std::vector<int16_t> glide,down;
        CHECK(hyperdsp::render_tract_score("AA:2000:100:300",glide,profile)&&glide.size()==40000);
        CHECK(hyperdsp::render_tract_score("AA:2000:300:100",down,profile)&&down.size()==40000);
        auto correlation=[](const std::vector<int16_t>& pcm,unsigned center,unsigned lag){
            double ab=0,aa=0,bb=0;
            for(unsigned i=center-300;i<center+300;++i){
                double a=pcm[i-lag/2],b=pcm[i+(lag+1)/2];
                ab+=a*b;aa+=a*a;bb+=b*b;
            }
            return ab/std::sqrt(aa*bb);
        };
        const double early=correlation(glide,5000,160),late=correlation(glide,35000,73);
        const double reverseEarly=correlation(down,5000,73),reverseLate=correlation(down,35000,160);
        CHECK(early>.8&&late>.8&&reverseEarly>.8&&reverseLate>.8);
        CHECK(early>correlation(glide,5000,73)+.15&&late>correlation(glide,35000,160)+.15);
        CHECK(!hyperdsp::render_tract_score("AA:200:100:501",glide,profile)&&glide.size()==40000);
        CHECK(!hyperdsp::render_tract_score("AA:200:100:200:300",glide,profile)&&glide.size()==40000);
        std::printf("RETRO_TRACT_GLIDE early=%g late=%g reverse=%g,%g pass=1\n",early,late,reverseEarly,reverseLate);
    }
    // Independent source and boundary controls. Fixed-area termination
    // must reflect less high-frequency energy and remain bounded.
    using hyperdsp::TractVoice;
    using hyperdsp::TractRadiation;
    auto reflect=[&](double area,double hz){
        TractRadiation boundary;
        boundary.configure(area,80000,.92);
        double input=0,output=0;
        for(unsigned i=0;i<8000;++i){
            const double x=std::sin(2*std::numbers::pi*hz*i/80000);
            const double y=boundary.step(x);
            if(i>=4000){input+=x*x;output+=y*y;}
        }
        return std::sqrt(output/input);
    };
    const double low=reflect(5,200),bright=reflect(5,6000),narrow=reflect(.2,6000);
    CHECK(low>.85&&low<=.921&&bright<low*.8&&narrow>bright+.15&&narrow<=.921);
    std::printf("RETRO_RADIATION low=%g high=%g narrow=%g pass=1\n",low,bright,narrow);
    TractVoice voice;
    voice.radiation=true;
    std::vector<int16_t> adjusted;
    CHECK(hyperdsp::render_tract_score(score,adjusted,high,{},voice)&&adjusted.size()==highPcm.size()&&adjusted!=highPcm);
    const auto loaded=adjusted;
    voice.open_quotient=.4;
    CHECK(hyperdsp::render_tract_score(score,adjusted,high,{},voice)&&adjusted!=loaded);
    const auto pressed=adjusted;
    voice.aspiration=.1;
    CHECK(hyperdsp::render_tract_score(score,adjusted,high,{},voice)&&adjusted!=pressed);
    const auto breath=adjusted;
    voice.nasal_scale=0;
    CHECK(hyperdsp::render_tract_score(score,adjusted,high,{},voice)&&adjusted!=breath);
    const auto closedNose=adjusted;
    voice.open_quotient=0;
    CHECK(!hyperdsp::render_tract_score(score,adjusted,high,{},voice)&&adjusted==closedNose);
    voice.open_quotient=.6;
    voice.aspiration=0;
    voice.radiation=false;
    // Nasal coupling strength must affect nasal phones without altering oral-only vowels.
    std::vector<int16_t> dryNose,normalNose,plainVowel,closedVowel;
    CHECK(hyperdsp::render_tract_score("M:500:125",dryNose,high,{},voice));
    voice.nasal_scale=1;
    CHECK(hyperdsp::render_tract_score("M:500:125",normalNose,high,{},voice)&&dryNose!=normalNose);
    CHECK(hyperdsp::render_tract_score("AA:500:125",plainVowel,high,{},voice));
    voice.nasal_scale=0;
    CHECK(hyperdsp::render_tract_score("AA:500:125",closedVowel,high,{},voice)&&closedVowel==plainVowel);
    // Physical length changes the tube propagation time, not oscillator
    // pitch, score duration or the source's 20 kHz output clock.
    auto resonance=[](double length){
        hyperdsp::HighResolutionVocalTract model;
        if(!model.set_length(length))return 0.;
        std::vector<double> impulse(model.simulation_rate()/10);
        for(size_t i=0;i<impulse.size();++i)impulse[i]=model.step(i==0?1.:0.);
        double best=0,fundamental=0;
        for(unsigned hz=300;hz<=750;hz+=5){
            double re=0,im=0;
            for(size_t j=0;j<impulse.size();++j){
                double angle=2*std::numbers::pi*hz*j/model.simulation_rate();
                re+=impulse[j]*std::cos(angle);im+=impulse[j]*std::sin(angle);
            }
            const double strength=std::hypot(re,im);
            if(strength>best){best=strength;fundamental=hz;}
        }
        return fundamental;
    };
    const double shortFormant=resonance(14),normalFormant=resonance(17.15),longFormant=resonance(22);
    CHECK(std::abs(shortFormant-612.5)<15&&std::abs(normalFormant-500)<15&&std::abs(longFormant-389.77)<15);
    std::printf("RETRO_TRACT_LENGTH short=%g normal=%g long=%g pass=1\n",shortFormant,normalFormant,longFormant);
    voice=TractVoice{};
    for(const auto profile:{Geometry::Illustrative,Geometry::MeasuredAnchors,high}){
        for(double length:{14.,17.15,22.}){
            voice.length_cm=length;
            std::vector<int16_t> stretched;
            CHECK(hyperdsp::render_tract_score("AA:401:125 IY:201:125",stretched,profile,{},voice)&&stretched.size()==12040);
            double ab=0,aa=0,bb=0;
            for(unsigned i=2000;i<6000;++i){
                const double a=stretched[i],b=stretched[i+160];
                ab+=a*b;aa+=a*a;bb+=b*b;
            }
            CHECK(ab/std::sqrt(aa*bb)>.97);
            voice.length_cm=23;
            CHECK(!hyperdsp::render_tract_score("AA:401:125",stretched,profile,{},voice)&&stretched.size()==12040);
        }
    }
    // Lateral articulation is an actual parallel acoustic path that
    // rejoins the mouth, not nasal radiation or an EQ preset.
    hyperdsp::HighResolutionVocalTract bypass,blockedL;
    std::array<double,40> occluded{};occluded.fill(1);
    for(unsigned j=28;j<32;++j)occluded[j]=.05;
    bypass.set_areas(occluded);blockedL.set_areas(occluded);
    bypass.set_lateral(.8);
    double bypassEnergy=0,blockedEnergy=0,bypassDifference=0;
    for(unsigned i=0;i<8000;++i){
        const double a=bypass.step(i==0?1.:0.),b=blockedL.step(i==0?1.:0.);
        bypassEnergy+=a*a;blockedEnergy+=b*b;bypassDifference+=(a-b)*(a-b);
        CHECK(bypass.nasal_output()==0&&blockedL.nasal_output()==0);
    }
    CHECK(std::isfinite(bypassEnergy)&&bypassEnergy>blockedEnergy&&bypassDifference>.01);
    voice=TractVoice{};
    std::vector<int16_t> conventionalL,lateralL,lateralRepeat,lateralVowel;
    CHECK(hyperdsp::render_tract_score("AA:200:125 L:400:125 AA:200:125",conventionalL,high));
    voice.lateral=true;
    CHECK(hyperdsp::render_tract_score("AA:200:125 L:400:125 AA:200:125",lateralL,high,{},voice)&&lateralL.size()==conventionalL.size()&&lateralL!=conventionalL);
    CHECK(hyperdsp::render_tract_score("AA:200:125 L:400:125 AA:200:125",lateralRepeat,high,{},voice)&&lateralRepeat==lateralL);
    CHECK(hyperdsp::render_tract_score("AA:500:125",lateralVowel,high,{},voice)&&lateralVowel==plainVowel);
    std::printf("RETRO_LATERAL blocked=%g bypass=%g difference=%g pass=1\n",blockedEnergy,bypassEnergy,bypassDifference);
    const auto coarseHash=c.fingerprint.load();
    obs_data_set_string(d,"tract_geometry","measured_high_resolution");obs_source_update(s,d);
    c.fingerprint=14695981039346656037ULL;
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.fingerprint!=coarseHash&&c.invalid==0);
    const auto highHash=c.fingerprint.load();
    obs_data_set_string(d,"tract_score","IY:200:100:175 AA:200:175:250 UW:200:250:100");obs_source_update(s,d);
    c.fingerprint=14695981039346656037ULL;
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.fingerprint!=highHash&&c.invalid==0);
    auto* voiceProps=obs_source_properties(s);
    auto* voiceGroup=obs_properties_get(voiceProps,"tract_voice");
    CHECK(voiceGroup&&obs_property_get_type(voiceGroup)==OBS_PROPERTY_GROUP);
    auto* voiceFields=obs_property_group_content(voiceGroup);
    CHECK(obs_properties_get(voiceFields,"tract_radiation")&&obs_properties_get(voiceFields,"tract_open_quotient")&&
          obs_properties_get(voiceFields,"tract_aspiration")&&obs_properties_get(voiceFields,"tract_nasal_scale")&&
          obs_properties_get(voiceFields,"tract_length")&&obs_properties_get(voiceFields,"tract_lateral"));
    obs_properties_destroy(voiceProps);
    obs_data_set_bool(d,"tract_radiation",true);
    obs_data_set_int(d,"tract_open_quotient",40);
    obs_data_set_int(d,"tract_aspiration",50);
    obs_data_set_int(d,"tract_nasal_scale",150);
    obs_data_set_double(d,"tract_length",19.5);
    obs_data_set_bool(d,"tract_lateral",true);
    obs_source_update(s,d);
    obs_data_set_string(d,"tract_score","IY:200:100:175 L:200:175:250 UW:200:250:100");obs_source_update(s,d);
    auto customStart=c.frames.load();
    CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
    CHECK(c.frames>customStart+27000&&c.invalid==0);
    if(klatt){
        obs_data_set_string(d,"engine","kelly_lochbaum_text");
        obs_data_set_string(d,"text","Daisy daisy");obs_source_update(s,d);
        auto start=c.frames.load();
        CHECK(click(s,"speak"));CHECK(wait_for([&]{return status(s)=="Finished";}));
        CHECK(c.frames>start+15000&&c.invalid==0);
    }
    std::printf("RETRO_MRI_HIRES_ERROR coarse=%g high=%g pass=1\n",newError/9,highError/9);
    std::printf("RETRO_MRI_ERROR old=%g new=%g pass=1\n",oldError/9,newError/9);
    std::printf("RETRO_TRACT peaks=%g,%g,%g frames=%u pass=1\n",response(500),response(1500),response(2500),tractFrames);
    std::printf("RETRO_SPEECH_OBS backend=%d frames=%u nonzero=%u invalid=%u pass=1\n",backend,c.frames.load(),c.nonzero.load(),c.invalid.load());
    obs_source_remove_audio_capture_callback(s,capture,&c);
    obs_source_dec_active(s);obs_set_output_source(1,nullptr);obs_source_release(s);obs_data_release(d);
    obs_wait_for_destroy_queue();obs_shutdown();return 0;
}
