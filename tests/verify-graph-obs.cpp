// Actual OBS audio routing test: load the built module, instantiate its
// production native filter, attach it to a synthetic stereo source, and capture
// source output after real filter execution. No fake filter callbacks.
#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <cstring>
#include <atomic>
#include <chrono>
#include <thread>
#include <array>
#include "sound-signal-fixture.hpp"
#include "latency-contention-fixture.hpp"
#include "sight-signal-fixture.hpp"


struct Stats {
    std::atomic<uint64_t> samples{0};
    std::atomic<double> sum_l{0}, sum_r{0};
};
static void add(std::atomic<double>& val, double x) {
    double old = val.load();
    while (!val.compare_exchange_weak(old, old+x)) {}
}
static void capture(void* param, obs_source_t*, const struct audio_data* data, bool) {
    auto& s = *static_cast<Stats*>(param);
    auto* l = reinterpret_cast<float*>(data->data[0]);
    auto* r = reinterpret_cast<float*>(data->data[1]);
    if (!l || !r) return;
    double sl = 0, sr = 0;
    for (unsigned i=0;i<data->frames;++i) {
        sl += l[i]*l[i];
        sr += r[i]*r[i];
    }
    add(s.sum_l, sl); add(s.sum_r, sr);
    s.samples += data->frames;
}
static const char* fixture_name(void*) { return "Verification stereo generator"; }
static void* fixture_create(obs_data_t*,obs_source_t*) { return reinterpret_cast<void*>(1); }
static void fixture_destroy(void*) {}
static obs_source_info fixture_source = {
    .id="test_mic_audio_generator",
    .type=OBS_SOURCE_TYPE_INPUT,
    .output_flags=OBS_SOURCE_AUDIO,
    .get_name=fixture_name,
    .create=fixture_create,
    .destroy=fixture_destroy,
};
static void stream(obs_source_t* source, int rounds, double hz) {
    static constexpr uint32_t FRAMES=480;
    std::array<float, FRAMES> l{},r{};
    const auto release=std::chrono::steady_clock::now();
    uint64_t start=os_gettime_ns();
    for (int k=0;k<rounds;++k) {
        for (unsigned i=0;i<FRAMES;++i) {
            const float phase=float((uint64_t(k)*FRAMES+i)*6.283185307179586*hz/48000.0);
            if(hz<0){
                // Deterministic nonperiodic broad-band signal for deadline admission.
                uint32_t seed=uint32_t(k*FRAMES+i)+1u;
                seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;seed*=0x846ca68bu;seed^=seed>>16;
                l[i]=.4f*float(int(seed>>16)-32768)/32768.f;r[i]=.4f*l[i];
            }else{l[i]=.4f*std::sin(phase);r[i]=.16f*std::sin(phase);}
        }
        obs_source_audio audio{};
        audio.data[0]=reinterpret_cast<uint8_t*>(l.data());
        audio.data[1]=reinterpret_cast<uint8_t*>(r.data());
        audio.frames=FRAMES;
        audio.speakers=SPEAKERS_STEREO;
        audio.format=AUDIO_FORMAT_FLOAT_PLANAR;
        audio.samples_per_sec=48000;
        audio.timestamp=start+uint64_t(k)*10000000ULL;
        obs_source_output_audio(source,&audio);
        std::this_thread::sleep_until(release+std::chrono::milliseconds(10*(k+1)));
    }
}
int main(int argc,char**argv){
    if((argc!=3&&argc!=4)||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    if(!obs_get_source_output_flags("hyperdsp_graph_filter")){obs_shutdown();return 5;}
    obs_register_source(&fixture_source);
    auto* source=obs_source_create("test_mic_audio_generator","tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    const char* serial=R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":-1,"weight":1}]},{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":0,"weight":1}]}],"output":1})";
    const char* parallel=R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_spectral_filter:1","params":{"range":0},"inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":-1},{"source":-1,"weight":1}]}],"output":1})";
    const char* invalid=R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":0})";
    obs_data_set_string(settings,"graph_json",serial);
    auto* filter=obs_source_create("hyperdsp_graph_filter","graph",settings,nullptr);
    if(!source||!filter)return 6;
    auto* props=obs_source_properties(filter);
    bool controls=props&&obs_properties_get(props,"graph_json")&&obs_properties_get(props,"graph_summary")&&obs_properties_get(props,"graph_advanced");
    controls=controls&&obs_properties_get(props,"graph_elastic_transition")&&!obs_data_get_bool(settings,"graph_elastic_transition");
    if(props)obs_properties_destroy(props);
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&](){
        stream(source,30,1500);
        Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,40,1500);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.sum_l.load()/std::max<uint64_t>(1,stats.samples.load())),std::sqrt(stats.sum_r.load()/std::max<uint64_t>(1,stats.samples.load()))};
    };
    auto a=measure();
    const char* mixed=R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_native_filter:1","params":{"frequency":1500,"alignment":1,"stages":2},"inputs":[{"source":-1,"weight":1}]},{"effect":"native:hyperdsp_dynamics_filter:4","params":{"threshold":-20},"inputs":[{"source":0,"weight":1}]},{"effect":"native:hyperdsp_time_filter:1","params":{"delay_ms":2,"feedback":0,"mix":1},"inputs":[{"source":1,"weight":1}]}],"output":2})";
    obs_data_set_string(settings,"graph_json",mixed);obs_source_update(filter,settings);auto chain=measure();
    // Linked limiter caps the wet branch at .1 and preserves the stereo ratio.
    bool mixed_ok=chain[0]>.055&&chain[0]<=.1001&&std::abs(chain[1]/chain[0]-.4)<.003;
    std::printf("GRAPH_MIXED left=%g right=%g pass=%d\n",chain[0],chain[1],mixed_ok);

    obs_data_set_string(settings,"graph_json",parallel);obs_source_update(filter,settings);auto b=measure();
    std::atomic<unsigned> refreshes{0};
    auto refresh=[](void* p,calldata_t*){++*static_cast<std::atomic<unsigned>*>(p);};
    auto* signals=obs_source_get_signal_handler(filter);
    signal_handler_connect(signals,"update_properties",refresh,&refreshes);
    obs_data_set_string(settings,"graph_json",invalid);obs_source_update(filter,settings);auto c=measure();
    controls=controls&&refreshes>0;
    signal_handler_disconnect(signals,"update_properties",refresh,&refreshes);
    props=obs_source_properties(filter);
    auto* warning=props?obs_properties_get(props,"graph_error"):nullptr;
    controls=controls&&warning&&obs_property_visible(warning)&&obs_property_get_type(warning)==OBS_PROPERTY_TEXT;
    if(props)obs_properties_destroy(props);
    obs_data_set_string(settings,"graph_json",R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":99},"inputs":[{"source":-1,"weight":1}]}],"output":0})");obs_source_update(filter,settings);auto d=measure();
    obs_data_set_string(settings,"graph_json",R"({"schema":1,"schema":1,"nodes":[],"output":-1})");obs_source_update(filter,settings);auto duplicate=measure();
    obs_data_set_string(settings,"graph_json",R"({"schema":1,"nodes":[42],"output":0})");obs_source_update(filter,settings);auto malformed=measure();
    obs_data_set_string(settings,"graph_json",R"({"schema":1,"nodes":[],"output":-1})");obs_source_update(filter,settings);auto bypass=measure();
    const char* macro=R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":1,"controls":[{"id":"level","name":"Level","default":0.5,"bindings":[{"node":0,"parameter":"gain_db","low":-12,"high":0},{"node":1,"parameter":"gain_db","low":-12,"high":0}]}]})";
    obs_data_set_string(settings,"graph_json",macro);obs_source_update(filter,settings);auto macro_default=measure();
    props=obs_source_properties(filter);
    auto* slider=props?obs_properties_get(props,"graph_control_level"):nullptr;
    bool macro_ok=slider&&obs_property_get_type(slider)==OBS_PROPERTY_FLOAT&&
        obs_property_float_min(slider)==0&&obs_property_float_max(slider)==1;
    if(props)obs_properties_destroy(props);
    obs_data_set_double(settings,"graph_control_level",1);obs_source_update(filter,settings);auto macro_high=measure();
    obs_data_set_double(settings,"graph_control_level",0);obs_source_update(filter,settings);auto macro_low=measure();
    obs_data_set_double(settings,"graph_control_level",2);obs_source_update(filter,settings);auto macro_bad=measure();
    macro_ok=macro_ok&&std::abs(macro_default[0]-.0710469)<.002&&std::abs(macro_high[0]-.282843)<.002&&
        std::abs(macro_low[0]-.0178462)<.002&&std::abs(macro_bad[0]-macro_low[0])<.002;
    std::printf("GRAPH_MACRO_OBS default=%g high=%g low=%g invalid_retained=%g pass=%d\n",macro_default[0],macro_high[0],macro_low[0],macro_bad[0],macro_ok);
    // Native source properties must route the transition through the real
    // OBS adapter, not only the PreparedGraph unit test.
    props=obs_source_properties(filter);
    auto* transition=props?obs_properties_get(props,"graph_transition_ms"):nullptr;
    bool morph_ok=transition&&obs_property_get_type(transition)==OBS_PROPERTY_INT&&
        obs_property_int_min(transition)==0&&obs_property_int_max(transition)==10000;
    if(props)obs_properties_destroy(props);
    obs_data_set_double(settings,"graph_control_level",0);
    obs_data_set_int(settings,"graph_transition_ms",500);
    obs_source_update(filter,settings);
    stream(source,10,1500);
    auto click=[&](const char* key){
        auto* pr=obs_source_properties(filter);
        auto* button=pr?obs_properties_get(pr,key):nullptr;
        bool result=button&&obs_property_enabled(button)&&obs_property_button_clicked(button,nullptr);
        if(pr)obs_properties_destroy(pr);
        return result;
    };
    auto enabled=[&](const char* key){
        auto* pr=obs_source_properties(filter);
        auto* button=pr?obs_properties_get(pr,key):nullptr;
        bool result=button&&obs_property_enabled(button);
        if(pr)obs_properties_destroy(pr);
        return result;
    };
    auto action=[&](const char* id){
        calldata_t call{};calldata_set_string(&call,"id",id);
        bool ok=proc_handler_call(obs_source_get_proc_handler(filter),"mqr_source_action_v1",&call)&&calldata_bool(&call,"accepted");
        calldata_free(&call);return ok;
    };
    calldata_t manifest{};bool manifest_ok=proc_handler_call(obs_source_get_proc_handler(filter),"mqr_source_actions_v1",&manifest);
    const char* raw=calldata_string(&manifest,"json");
    manifest_ok=manifest_ok&&raw&&std::string_view(raw).find("recall_a")!=std::string_view::npos&&
        std::string_view(raw).find("recall_b")!=std::string_view::npos;
    calldata_free(&manifest);
    morph_ok=morph_ok&&manifest_ok&&!action("recall_a")&&!action("clear_a")&&!action("unknown");
    morph_ok=morph_ok&&!enabled("graph_recall_a")&&!enabled("graph_recall_b");
    morph_ok=click("graph_capture_a")&&morph_ok&&enabled("graph_recall_a");
    obs_data_set_double(settings,"graph_control_level",1);
    obs_source_update(filter,settings);
    Stats early;obs_source_add_audio_capture_callback(source,capture,&early);
    stream(source,10,1500);obs_source_remove_audio_capture_callback(source,capture,&early);
    const double early_rms=std::sqrt(early.sum_l.load()/std::max<uint64_t>(1,early.samples.load()));
    stream(source,50,1500);
    auto morph_end=measure();
    morph_ok=morph_ok&&early.samples>0&&early_rms>.017&&early_rms<.06&&
        std::abs(morph_end[0]-.282843)<.002&&std::abs(morph_end[1]/morph_end[0]-.4)<.003;
    std::printf("GRAPH_MORPH_OBS early=%g settled=%g pass=%d\n",early_rms,morph_end[0],morph_ok);
    morph_ok=click("graph_capture_b")&&morph_ok&&enabled("graph_recall_b");
    obs_source_set_enabled(filter,false);
    morph_ok=!action("recall_a")&&morph_ok;
    obs_source_set_enabled(filter,true);
    morph_ok=action("recall_a")&&morph_ok;
    // Read the normal source settings, not an alternate test-only path.
    auto* recalled=obs_source_get_settings(filter);
    morph_ok=morph_ok&&obs_data_get_double(recalled,"graph_control_level")==0;
    obs_data_release(recalled);
    Stats recall_early;obs_source_add_audio_capture_callback(source,capture,&recall_early);
    stream(source,10,1500);obs_source_remove_audio_capture_callback(source,capture,&recall_early);
    const double recall_rms=std::sqrt(recall_early.sum_l.load()/std::max<uint64_t>(1,recall_early.samples.load()));
    stream(source,50,1500);auto recall_a=measure();
    morph_ok=action("recall_b")&&morph_ok;
    stream(source,50,1500);auto recall_b=measure();
    morph_ok=morph_ok&&recall_early.samples>0&&recall_rms>.12&&recall_rms<.283&&
        std::abs(recall_a[0]-.0178462)<.002&&std::abs(recall_b[0]-.282843)<.002;
    std::printf("GRAPH_AB_OBS early=%g a=%g b=%g pass=%d\n",recall_rms,recall_a[0],recall_b[0],morph_ok);
    macro_ok=macro_ok&&morph_ok;
    // Keep our separately owned test settings in sync with the recalled target.
    obs_data_set_double(settings,"graph_control_level",1);
    obs_data_set_int(settings,"graph_transition_ms",0);
    obs_source_update(filter,settings);
    obs_register_source(&sound_fixture::info);
    obs_register_source(&sight_fixture::info);
    auto* producer=obs_source_create_private("lll.sound.yamnet_classifier_source","classifier",nullptr);
    obs_source_filter_add(source,producer);
    std::string channel=std::string(obs_source_get_uuid(source))+"/"+obs_source_get_uuid(producer);
    const std::string base=R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":1,"controls":[{"id":"reactive","name":"Reactive level","default":0,"bindings":[{"node":0,"parameter":"gain_db","low":-12,"high":0},{"node":1,"parameter":"gain_db","low":-12,"high":0}]}],"routes":[)";
    const std::string sound=base+R"({"control":"reactive","source":6,"amount":1,"channel":")"+channel+R"(","category":"Speech"}]})";
    obs_data_set_string(settings,"graph_json",sound.c_str());obs_source_update(filter,settings);
    macro_ok=macro_ok&&enabled("graph_recall_a")&&enabled("graph_recall_b");
    auto sound_active=measure();
    sound_fixture::available=false;auto sound_fallback=measure();
    const std::string sight=base+R"({"control":"reactive","source":8,"amount":1,"channel":"test-hand"}]})";
    obs_data_set_string(settings,"graph_json",sight.c_str());obs_source_update(filter,settings);
    auto sight_active=measure();
    sight_fixture::available=false;auto sight_fallback=measure();
    obs_source_filter_remove(source,producer);obs_source_release(producer);
    bool reactive_ok=std::abs(sound_active[0]-.0710469)<.002&&std::abs(sound_fallback[0]-.0178462)<.002&&
        std::abs(sight_active[0]-.142014)<.003&&std::abs(sight_fallback[0]-.0178462)<.002&&
        sound_fixture::calls>0&&sight_fixture::calls>0;
    std::printf("GRAPH_REACTIVE_OBS sound=%g fallback=%g sight=%g fallback=%g pass=%d\n",sound_active[0],sound_fallback[0],sight_active[0],sight_fallback[0],reactive_ok);
    auto* side=obs_source_create("test_mic_audio_generator","Graph sidechain",nullptr,nullptr);
    if(!side)return 7;
    const std::string side_id=obs_source_get_uuid(side);
    const std::string side_graph=base+R"({"control":"reactive","source":11,"amount":1,"channel":")"+side_id+R"("}]})";
    obs_data_set_string(settings,"graph_json",side_graph.c_str());obs_source_update(filter,settings);
    auto* weak=obs_source_get_weak_source(side);
    std::thread side_writer([&]{stream(side,100,1000);});
    auto side_active=measure();
    side_writer.join();
    // Destruction without an explicit remove: no retained strong reference
    // from the receiver, and no dangling capture callback.
    obs_source_release(side);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(!obs_weak_source_expired(weak)&&std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    obs_wait_for_destroy_queue();
    const bool expired=obs_weak_source_expired(weak);
    obs_weak_source_release(weak);
    auto side_fallback=measure();
    const double expected=.4/std::sqrt(2.)*std::pow(10.,-24.*(1.-.4)/20.);
    bool side_ok=expired&&std::abs(side_active[0]-expected)<.002&&
        std::abs(side_active[1]/side_active[0]-.4)<.002&&std::abs(side_fallback[0]-.0178462)<.002;
    std::printf("GRAPH_SIDECHAIN_OBS active=%g expected=%g fallback=%g expired=%d pass=%d\n",
        side_active[0],expected,side_fallback[0],expired,side_ok);
    reactive_ok=reactive_ok&&side_ok;
    bool external_ok=true;
    if(argc==4){
        const std::string id=std::string("ladspa:")+argv[3]+"\tamp_mono";
        auto* id_data=obs_data_create();obs_data_set_string(id_data,"effect",id.c_str());
        std::string node=obs_data_get_json(id_data);obs_data_release(id_data);node.pop_back();
        node+=R"(,"params":{"port_0":0.5},"inputs":[{"source":-1,"weight":1}]})";
        std::string graph=R"({"schema":1,"nodes":[)"+node+
            R"(,{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":0,"weight":1}]}],"output":1})";
        obs_data_set_string(settings,"graph_json",graph.c_str());obs_source_update(filter,settings);auto external=measure();
        auto next=graph;auto at=next.find("0.5");next.replace(at,3,"1.0");
        auto patch=[&](const std::string& expected,const std::string& desired){
            calldata_t d{};calldata_set_string(&d,"expected_graph",expected.c_str());
            calldata_set_string(&d,"graph",desired.c_str());
            const bool accepted=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_patch_v1",&d)&&calldata_bool(&d,"ok");
            calldata_free(&d);return accepted;
        };
        const bool admitted=patch(graph,next);
        auto changed=measure();
        const bool stale=!patch(graph,next);
        const bool restored=patch(next,graph);
        auto original=measure();
        const bool live_ok=admitted&&stale&&restored&&std::abs(changed[0]-2*external[0])<.002&&std::abs(original[0]-external[0])<.002;
        std::printf("LADSPA_GRAPH_LIVE_PATCH admitted=%d stale=%d restored=%d gain=%g original=%g pass=%d\n",admitted,stale,restored,changed[0],original[0],live_ok);
        auto unavailable=graph;auto pos=unavailable.find("amp_mono");unavailable.replace(pos,8,"unscanned");
        obs_data_set_string(settings,"graph_json",unavailable.c_str());obs_source_update(filter,settings);auto retained=measure();
        auto bad=graph;pos=bad.find("port_0");bad.replace(pos,6,"port_999");
        obs_data_set_string(settings,"graph_json",bad.c_str());obs_source_update(filter,settings);auto rejected=measure();
        external_ok=live_ok&&std::abs(external[0]-.0708786)<.002&&std::abs(external[1]/external[0]-.4)<.002&&
            std::abs(retained[0]-external[0])<.002&&std::abs(rejected[0]-external[0])<.002;
        std::printf("LADSPA_GRAPH_OBS serial=%g right=%g unscanned_retained=%g invalid_retained=%g pass=%d\n",external[0],external[1],retained[0],rejected[0],external_ok);
    }
    bool presets_ok=true;
    for(auto file:{"parallel-color.json","vowel-space.json"}){
        std::ifstream input(std::string(argv[2])+"/examples/graphs/"+file);
        std::string json((std::istreambuf_iterator<char>(input)),{});
        if(json.empty()){presets_ok=false;continue;}
        obs_data_set_string(settings,"graph_json",json.c_str());obs_source_update(filter,settings);
        props=obs_source_properties(filter);
        const char* key=std::string_view(file)=="parallel-color.json"?"graph_control_color":"graph_control_vowel";
        presets_ok=presets_ok&&props&&obs_properties_get(props,key);
        if(props)obs_properties_destroy(props);
        auto result=measure();presets_ok=presets_ok&&std::isfinite(result[0])&&result[0]>.001;
    }
    bool ok=reactive_ok&&presets_ok&&macro_ok&&external_ok&&mixed_ok&&controls&&std::abs(a[0]-.071046)<.002&&std::abs(a[1]/a[0]-.4)<.001&&b[0]<1e-5&&c[0]<1e-5&&d[0]<1e-5&&duplicate[0]<1e-5&&malformed[0]<1e-5&&std::abs(bypass[0]-.282843)<.002;
    std::printf("GRAPH_OBS serial=%g parallel=%g invalid=%g invalid_param=%g bypass=%g pass=%d\n",a[0],b[0],c[0],d[0],bypass[0],ok);
    // Aligned structural transition: old gain graph and new spectral
    // dry path have different declared latency. Both use a fixed budget.
    const char* cross_old=R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-12},"inputs":[{"source":-1,"weight":1}]}],"output":0})";
    const char* cross_new=R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_spectral_filter:1","params":{"mix":0},"inputs":[{"source":-1,"weight":1}]}],"output":0})";
    obs_data_set_int(settings,"graph_latency_samples",1024);
    obs_data_set_int(settings,"graph_crossfade_ms",500);
    obs_data_set_string(settings,"graph_json",cross_old);obs_source_update(filter,settings);
    auto cross_a=measure();
    obs_data_set_string(settings,"graph_json",cross_new);obs_source_update(filter,settings);
    Stats cross_early;obs_source_add_audio_capture_callback(source,capture,&cross_early);
    stream(source,10,1500);obs_source_remove_audio_capture_callback(source,capture,&cross_early);
    const double cross_rms=std::sqrt(cross_early.sum_l.load()/std::max<uint64_t>(1,cross_early.samples.load()));
    auto validate=[&](const char* raw){
        calldata_t call{};
        calldata_set_string(&call,"graph",raw);calldata_set_bool(&call,"validate_only",true);
        const bool found=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_apply_v1",&call);
        const bool accepted=found&&calldata_bool(&call,"ok");
        calldata_free(&call);return accepted;
    };
    // A structural edit during the active fade is not admitted, even in
    // the Builder's validate-only operation.
    const bool busy_rejected=!validate(cross_old);
    stream(source,60,1500);auto cross_b=measure();
    bool cross_ok=busy_rejected&&std::abs(cross_a[0]-.0710469)<.002&&cross_early.samples>0&&
        cross_rms>.070&&cross_rms<.13&&std::abs(cross_b[0]-.282843)<.002;
    std::printf("GRAPH_STRUCTURAL_XFADE old=%g early=%g new=%g pass=%d\n",cross_a[0],cross_rms,cross_b[0],cross_ok);
    ok=ok&&cross_ok;
    obs_data_set_int(settings,"graph_latency_samples",0);
    obs_data_set_int(settings,"graph_crossfade_ms",0);
    obs_data_set_string(settings,"graph_json",cross_old);obs_source_update(filter,settings);
    stream(source,10,1500);
    obs_data_set_int(settings,"graph_crossfade_ms",500);
    obs_source_update(filter,settings);
    const bool incompatible_rejected=!validate(cross_new);
    obs_data_set_string(settings,"graph_json",cross_new);obs_source_update(filter,settings);
    auto incompatible_audio=measure();
    ok=ok&&incompatible_rejected&&std::abs(incompatible_audio[0]-.0710469)<.002;
    std::printf("GRAPH_XFADE_REJECTION busy=%d incompatible=%d retained=%g\n",busy_rejected,incompatible_rejected,incompatible_audio[0]);
    // Native latency, opt-in: validate/apply both directions on the real
    // OBS filter, keep pending structural recalls rejected until settled.
    obs_data_set_bool(settings,"graph_elastic_transition",true);
    obs_data_set_int(settings,"graph_crossfade_ms",40);
    obs_data_set_string(settings,"graph_json",cross_old);obs_source_update(filter,settings);
    auto elastic_status=[&](unsigned latency,bool pending){
        calldata_t call{};
        bool found=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_status_v1",&call);
        bool good=found&&calldata_bool(&call,"available")&&calldata_bool(&call,"latency_known")&&
           calldata_bool(&call,"crossfade_pending")==pending&&calldata_int(&call,"latency_samples")==latency;
        calldata_free(&call);return good;
    };
    bool elastic_ok=validate(cross_new);
    obs_data_set_string(settings,"graph_json",cross_new);obs_source_update(filter,settings);
    elastic_ok&=elastic_status(1024,true)&&!validate(cross_old);
    stream(source,135,1500);auto elastic_high=measure();
    elastic_ok&=elastic_status(1024,false)&&validate(cross_old);
    obs_data_set_string(settings,"graph_json",cross_old);obs_source_update(filter,settings);
    elastic_ok&=elastic_status(0,true)&&!validate(cross_new);
    stream(source,135,1500);auto elastic_low=measure();
    elastic_ok&=elastic_status(0,false)&&std::abs(elastic_high[0]-.282843)<.002&&
        std::abs(elastic_low[0]-.0710469)<.002&&std::abs(elastic_low[1]/elastic_low[0]-.4)<.003;
    // An aperiodic stream must finish on its declared sample-clock budget,
    // with the fallback trace visible rather than claiming a perfect lock.
    obs_data_set_string(settings,"graph_json",cross_new);obs_source_update(filter,settings);
    bool noise_pending=elastic_status(1024,true)&&!validate(cross_old);
    stream(source,40,-1);
    stream(source,100,-1);
    calldata_t elastic_diag{};
    bool diagnostic=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_status_v1",&elastic_diag);
    const char* last=calldata_string(&elastic_diag,"last_error");
    diagnostic&=last&&std::strstr(last,"unlocked splice")&&!calldata_bool(&elastic_diag,"crossfade_pending");
    calldata_free(&elastic_diag);
    elastic_ok&=noise_pending&&diagnostic;
    if(argc==4){
        // The plugin is really present in the approved local fixture catalog;
        // unknown latency, rather than missing plugin resolution, rejects it.
        const std::string id=std::string("ladspa:")+argv[3]+"\tamp_mono";
        auto* id_data=obs_data_create();obs_data_set_string(id_data,"effect",id.c_str());
        std::string node=obs_data_get_json(id_data);obs_data_release(id_data);node.pop_back();
        node+=R"(,"params":{"port_0":0.5},"inputs":[{"source":-1,"weight":1}]})";
        std::string unknown=R"({"schema":1,"nodes":[)"+node+R"(],"output":0})";
        calldata_t call{};calldata_set_string(&call,"graph",unknown.c_str());calldata_set_bool(&call,"validate_only",true);
        bool called=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_apply_v1",&call);
        const char* reason=calldata_string(&call,"status");
        bool rejected=called&&!calldata_bool(&call,"ok")&&reason&&std::strstr(reason,"known output latency");
        calldata_free(&call);
        elastic_ok&=rejected&&elastic_status(1024,false);
        std::printf("GRAPH_ELASTIC_UNKNOWN_LATENCY rejected=%d\n",rejected);
    }
    std::printf("GRAPH_ELASTIC_OBS high=%g low=%g busy=%d deadline=%d pass=%d\n",elastic_high[0],elastic_low[0],noise_pending,diagnostic,elastic_ok);
    ok&=elastic_ok;
    obs_data_set_bool(settings,"graph_elastic_transition",false);
    obs_data_set_int(settings,"graph_crossfade_ms",0);
    const char* latency_graph=R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_spectral_filter:1","params":{"mix":0},"inputs":[{"source":-1,"weight":1}]}],"output":0,"controls":[{"id":"threshold","name":"Threshold","default":0.5,"bindings":[{"node":0,"parameter":"threshold","low":-50,"high":-30}]}]})";
    obs_data_set_string(settings,"graph_json",latency_graph);obs_source_update(filter,settings);
    bool continuous=latency_contention::verify(source,filter,settings,1024,"graph_control_threshold",0,1,true);
    ok=ok&&continuous;
    // Production patch transaction: a delayed impulse survives two
    // accepted edits before the next packet, and stale/structural requests
    // must not overwrite accepted settings.
    const std::string patch_base=R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_time_filter:1","params":{"delay_ms":20,"feedback":0,"mix":1},"inputs":[{"source":-1,"weight":1}]},{"effect":"gain","inputs":[{"source":0,"weight":1}]}],"output":1})";
    auto patch_one=patch_base;patch_one.replace(patch_one.find("\"feedback\":0"),std::strlen("\"feedback\":0"),"\"feedback\":0.5");
    auto patch_two=patch_one;patch_two.replace(patch_two.find("\"effect\":\"gain\""),std::strlen("\"effect\":\"gain\""),"\"effect\":\"gain\",\"params\":{\"gain_db\":-6}");
    auto patch=[&](const std::string& expected,const std::string& next){
        calldata_t d{};calldata_set_string(&d,"expected_graph",expected.c_str());calldata_set_string(&d,"graph",next.c_str());
        const bool called=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_patch_v1",&d);
        const bool accepted=called&&calldata_bool(&d,"ok");calldata_free(&d);return accepted;
    };
    obs_data_set_string(settings,"graph_json",patch_base.c_str());obs_source_update(filter,settings);
    // A real libobs filter positioned after the graph observes packet output
    // before any output mixing/resampling. Use the existing capture probe's
    // deterministic input helper, but an impulse-specific probe.
    struct EchoProbe {unsigned samples=0;float first=0,second=0;};
    static EchoProbe probe{};
    obs_source_info echo_info{.id="hyperdsp_patch_echo_probe",.type=OBS_SOURCE_TYPE_FILTER,.output_flags=OBS_SOURCE_AUDIO,
        .get_name=[](void*)->const char*{return "Patch echo probe";},
        .create=[](obs_data_t*,obs_source_t*)->void*{return &probe;},.destroy=[](void*){},
        .filter_audio=[](void* ptr,obs_audio_data* audio)->obs_audio_data*{
            auto& p=*static_cast<EchoProbe*>(ptr);auto* l=reinterpret_cast<float*>(audio->data[0]);
            for(unsigned j=0;j<audio->frames;++j,++p.samples){if(p.samples==960)p.first=l[j];if(p.samples==1920)p.second=l[j];}
            return audio;
        }};
    obs_register_source(&echo_info);
    auto* echo=obs_source_create_private(echo_info.id,"echo probe",nullptr);
    bool patch_ok=echo!=nullptr;
    if(echo){
        obs_source_filter_add(source,echo);obs_source_filter_set_order(source,filter,OBS_ORDER_MOVE_TOP);
        auto start=os_gettime_ns();
        for(unsigned k=0;k<10;++k){
            std::array<float,240> l{},r{};if(k==0)l[0]=.5f;
            obs_source_audio a{};a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
            a.frames=240;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;
            a.timestamp=start+k*5000000ULL;obs_source_output_audio(source,&a);
            if(k==0){
                patch_ok&=patch(patch_base,patch_one)&&patch(patch_one,patch_two);
                patch_ok&=!patch(patch_base,patch_one)&&!patch(patch_two,serial);
                auto* accepted_settings=obs_source_get_settings(filter);
                patch_ok&=patch_two==obs_data_get_string(accepted_settings,"graph_json");obs_data_release(accepted_settings);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        float amp=std::pow(10.f,-6.f/20);
        patch_ok&=probe.samples==2400&&std::abs(probe.first-.5f*amp)<1e-5f&&std::abs(probe.second-.25f*amp)<1e-5f;
        obs_source_filter_remove(source,echo);obs_source_release(echo);
    }
    std::printf("GRAPH_PATCH_OBS samples=%u first=%g second=%g pass=%d\n",probe.samples,probe.first,probe.second,patch_ok);
    ok&=patch_ok;
    obs_set_output_source(1,nullptr);obs_source_dec_active(source);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();return ok?0:1;
}
