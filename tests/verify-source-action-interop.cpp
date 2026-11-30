// Optional cross-repository test: actual HyperDSP provider + production
// Timeline binding and Aftermarket catalog, through actual libobs audio.
#include <obs-module.h>
#include <util/platform.h>
#include <QCoreApplication>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include "source-action.h"
#include "source-actions.h"

using namespace std::chrono_literals;
#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"ACTION_INTEROP_FAIL line=%d: %s\n",__LINE__,#x);return 1;} } while(false)
namespace {
const char* name(void*){return "Graph action audio fixture";}
void* create(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
void destroy(void*){}
struct Capture {std::atomic<double> sum{0};std::atomic<unsigned> count{0};};
void capture(void* ptr,obs_source_t*,const audio_data* data,bool){
    auto& c=*static_cast<Capture*>(ptr);
    const auto* p=reinterpret_cast<const float*>(data->data[0]);
    if(!p)return;
    double sum=0;
    for(unsigned i=0;i<data->frames;++i)sum+=double(p[i])*p[i];
    c.sum.fetch_add(sum);c.count.fetch_add(data->frames);
}
double measure(obs_source_t* source){
    Capture result;
    const auto start=os_gettime_ns();
    const auto wall=std::chrono::steady_clock::now();
    std::array<float,480> l{},r{};
    for(unsigned i=0;i<l.size();++i){l[i]=.4f*std::sin(float(i)*.1963495408f);r[i]=l[i]*.4f;}
    for(unsigned i=0;i<50;++i){
        if(i==20)obs_source_add_audio_capture_callback(source,capture,&result);
        obs_source_audio a{};
        a.data[0]=reinterpret_cast<uint8_t*>(l.data());a.data[1]=reinterpret_cast<uint8_t*>(r.data());
        a.frames=l.size();a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;
        a.samples_per_sec=48000;a.timestamp=start+uint64_t(i)*10000000;
        obs_source_output_audio(source,&a);
        std::this_thread::sleep_until(wall+10ms*(i+1));
    }
    obs_source_remove_audio_capture_callback(source,capture,&result);
    return result.count?std::sqrt(result.sum.load()/result.count.load()):-1;
}
bool button(obs_source_t* filter,const char* key){
    auto* props=obs_source_properties(filter);
    auto* p=props?obs_properties_get(props,key):nullptr;
    bool result=p&&obs_property_enabled(p)&&obs_property_button_clicked(p,nullptr);
    if(props)obs_properties_destroy(props);
    return result;
}
void active(obs_source_t* s,bool yes){
    if(yes){obs_set_output_source(1,s);obs_source_set_audio_mixers(s,1);obs_source_inc_active(s);obs_source_set_audio_active(s,true);}
    else{obs_set_output_source(1,nullptr);obs_source_dec_active(s);}
}
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    CHECK(argc==3&&obs_startup("en-US",nullptr,nullptr));
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    CHECK(obs_reset_audio(&ai));
    obs_module_t* module=nullptr;
    CHECK(obs_open_module(&module,argv[1],argv[2])==MODULE_SUCCESS&&obs_init_module(module));
    obs_source_info info{};info.id="graph_action_fixture";info.type=OBS_SOURCE_TYPE_INPUT;
    info.output_flags=OBS_SOURCE_AUDIO;info.get_name=name;info.create=create;info.destroy=destroy;
    obs_register_source(&info);
    auto* source=obs_source_create(info.id,"Action microphone",nullptr,nullptr);
    auto* settings=obs_data_create();
    obs_data_set_string(settings,"graph_json",R"({"schema":1,"nodes":[{"effect":"gain","inputs":[{"source":-1,"weight":1}]}],"output":0,"controls":[{"id":"level","name":"Level","default":0,"bindings":[{"node":0,"parameter":"gain_db","low":-12,"high":0}]}]})");
    auto* filter=obs_source_create("hyperdsp_graph_filter","Action graph",settings,nullptr);
    CHECK(source&&filter);
    obs_source_filter_add(source,filter);active(source,true);
    CHECK(button(filter,"graph_capture_a"));
    obs_data_set_double(settings,"graph_control_level",1);obs_source_update(filter,settings);
    CHECK(button(filter,"graph_capture_b"));
    obs_data_release(settings);
    using namespace NativeSourceAction;
    const auto list=choices();
    auto chosen=std::find_if(list.cbegin(),list.cend(),[](const Choice& c){
        return c.name=="Action microphone / Action graph"&&c.binding.id=="recall_a";
    });
    CHECK(chosen!=list.cend());
    auto binding=decode(encode(chosen->binding));
    CHECK(binding&&binding->parentUuid==QString::fromUtf8(obs_source_get_uuid(source)));
    CHECK(dispatch(*binding));
    double a=measure(source);
    augment::SourceActionCatalog catalog;
    auto commands=catalog.discover("test collection");
    auto command=std::find_if(commands.cbegin(),commands.cend(),[](const augment::CommandChoice& c){
        return c.group.contains("Action microphone / Action graph")&&c.label=="Recall preset B";
    });
    CHECK(command!=commands.cend());
    const auto token=command->id;
    CHECK(catalog.run(token,"test collection"));
    double b=measure(source);
    CHECK(std::abs(a-.0710469)<.002&&std::abs(b-.282843)<.002);
    obs_source_set_name(filter,"Renamed graph");
    CHECK(dispatch(*binding)&&catalog.run(token,"test collection"));
    // Scene/source serialization must preserve the parent + private filter
    // UUID and both presets, unlike a transient command token.
    auto* saved=obs_save_source(source);
    auto* roundtrip=obs_data_create_from_json(obs_data_get_json(saved));
    obs_data_release(saved);
    active(source,false);
    obs_source_filter_remove(source,filter);
    CHECK(!dispatch(*binding)&&!catalog.run(token,"test collection"));
    obs_source_release(filter);obs_source_release(source);
    obs_wait_for_destroy_queue();
    source=obs_load_source(roundtrip);obs_data_release(roundtrip);
    CHECK(source);
    active(source,true);
    CHECK(dispatch(*binding)&&!catalog.run(token,"test collection"));
    double restored=measure(source);
    CHECK(std::abs(restored-a)<.002);
    std::printf("GRAPH_ACTION_INTEROP timeline_A=%g aftermarket_B=%g restored_A=%g pass=1\n",a,b,restored);
    active(source,false);catalog.clear();obs_source_release(source);
    obs_wait_for_destroy_queue();obs_shutdown();return 0;
}
