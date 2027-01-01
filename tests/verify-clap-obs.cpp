#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <cstdlib>

struct Stats {
    std::atomic<unsigned> frames{0};
    std::atomic<double> left{0},right{0};
};
static void capture(void* opaque,obs_source_t*,const audio_data* data,bool){
    auto& s=*static_cast<Stats*>(opaque);
    auto* l=reinterpret_cast<const float*>(data->data[0]);
    auto* r=reinterpret_cast<const float*>(data->data[1]);
    if(!l||!r)return;
    double a=0,b=0;
    for(unsigned i=0;i<data->frames;++i){a+=l[i]*l[i];b+=r[i]*r[i];}
    s.left.fetch_add(a);s.right.fetch_add(b);s.frames.fetch_add(data->frames);
}
static const char* name(void*){return "CLAP test tone";}
static void* create(obs_data_t*,obs_source_t*){return reinterpret_cast<void*>(1);}
static void destroy(void*){}
static obs_source_info generator={
    .id="hyperdsp_clap_test_tone",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy
};
static void stream(obs_source_t* source,unsigned rounds){
    std::array<float,480> left{},right{};
    auto start=std::chrono::steady_clock::now();
    const auto ns=os_gettime_ns();
    for(unsigned k=0;k<rounds;++k){
        for(unsigned i=0;i<left.size();++i){left[i]=.4f*std::sin((k*480+i)*6.283185307179586*1000/48000);right[i]=left[i]*.4f;}
        obs_source_audio a{};
        a.data[0]=reinterpret_cast<uint8_t*>(left.data());a.data[1]=reinterpret_cast<uint8_t*>(right.data());
        a.frames=480;a.speakers=SPEAKERS_STEREO;a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.samples_per_sec=48000;
        a.timestamp=ns+uint64_t(k)*10000000;
        obs_source_output_audio(source,&a);
        std::this_thread::sleep_until(start+std::chrono::milliseconds(10*(k+1)));
    }
}
static std::string graph(const std::string& id,double value,const char* param="param_17",const char* state=nullptr){
    auto* root=obs_data_create();auto* nodes=obs_data_array_create();auto* node=obs_data_create();
    auto* params=obs_data_create();auto* edges=obs_data_array_create();auto* edge=obs_data_create();
    obs_data_set_int(root,"schema",1);obs_data_set_int(root,"output",0);
    obs_data_set_string(node,"effect",id.c_str());if(state)obs_data_set_string(node,"clap_state",state);else obs_data_set_double(params,param,value);obs_data_set_obj(node,"params",params);
    obs_data_set_int(edge,"source",-1);obs_data_set_double(edge,"weight",1);obs_data_array_push_back(edges,edge);
    obs_data_set_array(node,"inputs",edges);obs_data_array_push_back(nodes,node);obs_data_set_array(root,"nodes",nodes);
    std::string out=obs_data_get_json(root);
    obs_data_release(edge);obs_data_array_release(edges);obs_data_release(params);obs_data_release(node);
    obs_data_array_release(nodes);obs_data_release(root);return out;
}
int main(int argc,char** argv){
    if((argc!=4&&argc!=7)||!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    if(!obs_reset_audio(&ai))return 3;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 4;
    obs_register_source(&generator);
    auto* source=obs_source_create(generator.id,"CLAP tone",nullptr,nullptr);
    auto* settings=obs_data_create();
    const bool fixture=argc==4;
    std::string id=std::string("clap:")+argv[3]+"\t"+(fixture?"org.hyperdsp.test.gain":argv[4]);
    const char* parameter=fixture?"param_17":argv[5];
    const double first=fixture?.5:std::stod(argv[6]);
    obs_data_set_string(settings,"graph_json",graph(id,first,parameter).c_str());
    auto* filter=obs_source_create("hyperdsp_graph_filter","CLAP graph",settings,nullptr);
    if(!source||!filter)return 5;
    obs_source_filter_add(source,filter);obs_set_output_source(1,source);
    obs_source_set_audio_mixers(source,1);obs_source_inc_active(source);obs_source_set_audio_active(source,true);
    auto measure=[&]{
        stream(source,20);Stats stats;obs_source_add_audio_capture_callback(source,capture,&stats);
        stream(source,30);obs_source_remove_audio_capture_callback(source,capture,&stats);
        return std::array<double,2>{std::sqrt(stats.left.load()/std::max(1u,stats.frames.load())),std::sqrt(stats.right.load()/std::max(1u,stats.frames.load()))};
    };
    auto half=measure();
    if(!fixture){
        bool ok=std::abs(half[0]-.141757)<.003&&std::abs(half[1]/half[0]-.4)<.01;
        std::printf("CLAP_THIRD_PARTY_OBS half=%g right=%g pass=%d\n",half[0],half[1],ok);
        obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_filter_remove(source,filter);
        obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();
        return ok?0:1;
    }
    obs_data_set_string(settings,"graph_json",graph(id,1.5).c_str());obs_source_update(filter,settings);
    auto gain=measure();
    obs_data_set_string(settings,"graph_json",graph(id,9).c_str());obs_source_update(filter,settings);
    auto retained=measure();
    bool ok=std::abs(half[0]-.141421)<.003&&std::abs(gain[0]-.424264)<.003&&std::abs(retained[0]-gain[0])<.003&&
        std::abs(half[1]/half[0]-.4)<.01;
    obs_data_set_string(settings,"graph_json",graph(id,1,"param_18").c_str());obs_source_update(filter,settings);
    auto stopped=measure();
    calldata_t data{};calldata_init(&data);
    bool reported=proc_handler_call(obs_source_get_proc_handler(filter),"hyperdsp_graph_status_v1",&data)&&
        std::string(calldata_string(&data,"last_error")).find("requested restart")!=std::string::npos;
    calldata_free(&data);
    obs_data_set_string(settings,"graph_json",graph(id,.5).c_str());obs_source_update(filter,settings);
    auto recovered=measure();
    ok=ok&&std::abs(stopped[0]-.282843)<.003&&reported&&std::abs(recovered[0]-.141421)<.003; // restart is graceful, not silence
    // Same-JSON preset recall must recreate a faulted plugin. The fixture
    // requests one restart across both instances, then processes normally.
    setenv("HYPERDSP_TEST_CLAP_RESTART_ONCE","1",1);
    auto faultGraph=graph(id,1,"param_18");
    obs_data_set_string(settings,"graph_json",faultGraph.c_str());obs_source_update(filter,settings);
    auto faulted=measure();
    auto* props=obs_source_properties(filter);
    auto* button=props?obs_properties_get(props,"graph_capture_a"):nullptr;
    bool saved=button&&obs_property_button_clicked(button,nullptr);
    if(props)obs_properties_destroy(props);
    calldata_t recall{};calldata_init(&recall);calldata_set_string(&recall,"id","recall_a");
    bool recalled=proc_handler_call(obs_source_get_proc_handler(filter),"mqr_source_action_v1",&recall)&&calldata_bool(&recall,"accepted");
    calldata_free(&recall);
    auto afterRecall=measure();unsetenv("HYPERDSP_TEST_CLAP_RESTART_ONCE");
    bool recoveryOk=saved&&recalled&&std::abs(faulted[0]-.282843)<.003&&std::abs(afterRecall[0]-.282843)<.003;
    std::printf("CLAP_SAME_PRESET_RECOVERY fault=%g recovered=%g pass=%d\n",faulted[0],afterRecall[0],recoveryOk);
    ok=ok&&recoveryOk;
    // Fixture state format is its native double, streamed byte by byte.
    auto hex=[](double value){
        std::string state;constexpr char digits[]="0123456789abcdef";
        auto* bytes=reinterpret_cast<const unsigned char*>(&value);
        for(unsigned i=0;i<sizeof(value);++i){state+=digits[bytes[i]>>4];state+=digits[bytes[i]&15];}
        return state;
    };
    auto state=hex(.25);
    obs_data_set_string(settings,"graph_json",graph(id,0,"param_17",state.c_str()).c_str());obs_source_update(filter,settings);
    auto frozen=measure();
    state=hex(.75);
    obs_data_set_string(settings,"graph_json",graph(id,0,"param_17",state.c_str()).c_str());obs_source_update(filter,settings);
    auto replaced=measure();
    obs_data_set_string(settings,"graph_json",graph(id,0,"param_17","626164").c_str());obs_source_update(filter,settings);
    auto stateRetained=measure();
    ok=ok&&std::abs(frozen[0]-.0707107)<.003&&std::abs(replaced[0]-.212132)<.003&&std::abs(stateRetained[0]-replaced[0])<.003;
    auto wetGraph=graph(id,0,"param_17",state.c_str());
    auto dryGraph=wetGraph;dryGraph.insert(dryGraph.rfind('}'),",\"bypass_racks\":[[0]]");
    obs_data_set_string(settings,"graph_json",dryGraph.c_str());obs_source_update(filter,settings);
    auto bypassed=measure();
    auto invalidRack=wetGraph;invalidRack.insert(invalidRack.rfind('}'),",\"bypass_racks\":[[1]]");
    obs_data_set_string(settings,"graph_json",invalidRack.c_str());obs_source_update(filter,settings);
    auto dryRetained=measure();
    obs_data_set_string(settings,"graph_json",wetGraph.c_str());obs_source_update(filter,settings);
    auto enabled=measure();
    ok=ok&&std::abs(bypassed[0]-.2828427)<.003&&std::abs(dryRetained[0]-bypassed[0])<.003&&std::abs(enabled[0]-replaced[0])<.003;
    std::printf("RACK_BYPASS_OBS dry=%g retained=%g enabled=%g\n",bypassed[0],dryRetained[0],enabled[0]);
    std::printf("CLAP_STATE_OBS quarter=%g replacement=%g retained=%g\n",frozen[0],replaced[0],stateRetained[0]);
    std::printf("CLAP_OBS stopped=%g reported=%d recovered=%g\n",stopped[0],reported,recovered[0]);
    std::printf("CLAP_OBS half=%g gain=%g retained=%g pass=%d\n",half[0],gain[0],retained[0],ok);
    obs_source_dec_active(source);obs_set_output_source(1,nullptr);obs_source_filter_remove(source,filter);
    obs_source_release(filter);obs_source_release(source);obs_data_release(settings);obs_shutdown();
    return ok?0:1;
}
