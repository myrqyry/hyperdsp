#include <obs.h>
#include <obs-module.h>
#include <callback/calldata.h>
#include <cstdio>
#include <cstring>
#include <thread>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
// The test runner provides an empty, exclusive runtime directory.
// Every source must still be present without any third-party binaries.
int main(int argc,char** argv){
    if(argc!=3||!obs_startup("en-US",nullptr,nullptr))return 1;
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;if(!obs_reset_audio(&ai))return 2;
    obs_module_t* module=nullptr;
    if(obs_open_module(&module,argv[1],argv[2])!=MODULE_SUCCESS||!obs_init_module(module))return 3;
    bool ok=(obs_get_source_output_flags("hyperdsp_opus_lab_filter")&OBS_SOURCE_AUDIO)!=0;
    auto root=std::filesystem::temp_directory_path()/("hyperdsp-runtime-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if(!std::filesystem::create_directory(root))return 5;
    struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{root};
    {std::ofstream(root/"gain.dsp")<<"process = _ * 0.5;";
     std::ofstream(root/"gain.csd")<<"<CsoundSynthesizer>\n</CsoundSynthesizer>";
     std::ofstream(root/"test.sf2")<<"fixture (runtime must fail before reading)";}

    for(auto id:{"hyperdsp_retro_space_filter","hyperdsp_faust_filter","hyperdsp_csound_filter","hyperdsp_midi_instrument"}){
        if(!(obs_get_source_output_flags(id)&OBS_SOURCE_AUDIO)){ok=false;continue;}
        auto* settings=obs_data_create();
        if(std::strcmp(id,"hyperdsp_faust_filter")==0||std::strcmp(id,"hyperdsp_csound_filter")==0){
            auto file=root/(std::strcmp(id,"hyperdsp_faust_filter")==0?"gain.dsp":"gain.csd");
            obs_data_set_bool(settings,"trusted",true);obs_data_set_string(settings,"path",file.string().c_str());
        }else if(std::strcmp(id,"hyperdsp_midi_instrument")==0)obs_data_set_string(settings,"soundfont",(root/"test.sf2").string().c_str());
        auto* source=obs_source_create_private(id,id,settings);obs_data_release(settings);
        if(!source){ok=false;continue;}
        auto* props=obs_source_properties(source);
        if(!props)ok=false;
        if(std::strcmp(id,"hyperdsp_retro_space_filter")!=0){
            auto* note=props?obs_properties_get(props,"runtime_location"):nullptr;
            if(!note||!obs_property_description(note)||!std::strstr(obs_property_description(note),"Runtime"))ok=false;
#ifdef HYPERDSP_EXPECT_RUNTIME_BUTTONS
            if(!obs_properties_get(props,"runtime_download")||!obs_properties_get(props,"runtime_folder"))ok=false;
#endif
        }
        if(std::strcmp(id,"hyperdsp_faust_filter")==0||std::strcmp(id,"hyperdsp_csound_filter")==0){
            auto* error=props?obs_properties_get(props,"error"):nullptr;
            if(!error||!obs_property_long_description(error)||!std::strstr(obs_property_long_description(error),"Runtime missing"))ok=false;
        }
        if(std::strcmp(id,"hyperdsp_midi_instrument")==0){
            bool missing=false;
            for(unsigned i=0;i<200&&!missing;++i){
                calldata_t data;calldata_init(&data);
                proc_handler_call(obs_source_get_proc_handler(source),"hyperdsp_instrument_status_v1",&data);
                auto* status=calldata_string(&data,"status");
                missing=!calldata_bool(&data,"ready")&&status&&std::strstr(status,"Runtime missing");
                calldata_free(&data);
                if(!missing)std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            ok=ok&&missing;
        }
        if(props)obs_properties_destroy(props);
        obs_source_release(source);
    }
    obs_shutdown();
    std::printf("RUNTIME_MISSING_OBS all source IDs visible without external runtimes=%d\n",ok);
    return ok?0:4;
}
