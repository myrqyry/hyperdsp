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
#ifdef HYPERDSP_EXPECT_RUNTIME_BUTTONS
#include "framework/obs/runtime_import.hpp"
#include <QTemporaryDir>
#endif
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
        }else if(std::strcmp(id,"hyperdsp_midi_instrument")==0){obs_data_set_int(settings,"engine",0);obs_data_set_string(settings,"soundfont",(root/"test.sf2").string().c_str());}
        auto* source=obs_source_create_private(id,id,settings);obs_data_release(settings);
        if(!source){ok=false;continue;}
        auto* props=obs_source_properties(source);
        if(!props)ok=false;
        if(std::strcmp(id,"hyperdsp_retro_space_filter")!=0){
            auto* note=props?obs_properties_get(props,"runtime_location"):nullptr;
            if(!note||!obs_property_description(note)||!std::strstr(obs_property_description(note),"Runtime"))ok=false;
#ifdef HYPERDSP_EXPECT_RUNTIME_BUTTONS
            if(!obs_properties_get(props,"runtime_download")||!obs_properties_get(props,"runtime_folder")||!obs_properties_get(props,"runtime_import"))ok=false;
#endif
        }
        if(std::strcmp(id,"hyperdsp_faust_filter")==0||std::strcmp(id,"hyperdsp_csound_filter")==0){
            auto* error=props?obs_properties_get(props,"error"):nullptr;
            if(!error||!obs_property_description(error)||!std::strstr(obs_property_description(error),"Runtime missing"))ok=false;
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
#ifdef HYPERDSP_EXPECT_RUNTIME_BUTTONS
    using namespace hyperdsp::obs_runtime;
    QTemporaryDir files;
    auto input=files.filePath(runtime_filenames("sam").first());
    QFile fixture(input);
    ok=ok&&files.isValid()&&fixture.open(QIODevice::WriteOnly)&&fixture.write("fixture",7)==7;
    fixture.close();
    const auto install=files.filePath("runtimes");
    ok=ok&&import_runtime_file(install,"sam",input).isEmpty();
    QFile result(QDir(install).filePath("sam/"+runtime_filenames("sam").first()));
    ok=ok&&result.open(QIODevice::ReadOnly)&&result.readAll()=="fixture";
    result.close();
    ok=ok&&fixture.open(QIODevice::WriteOnly|QIODevice::Truncate)&&fixture.write("replacement",11)==11;
    fixture.close();
    ok=ok&&!import_runtime_file(install,"sam",input).isEmpty();
    ok=ok&&result.open(QIODevice::ReadOnly)&&result.readAll()=="fixture";
    result.close();
    ok=ok&&!import_runtime_file(install,"faust",input).isEmpty();
    ok=ok&&!import_runtime_file(install,"../outside",input).isEmpty();
    ok=ok&&!import_runtime_file("relative","sam",input).isEmpty();
    QFile disk(files.filePath("textalker.dsk"));
    ok=ok&&disk.open(QIODevice::WriteOnly)&&disk.resize(4ll*1024*1024+1);
    disk.close();
    ok=ok&&!import_runtime_file(install,"echotalk",disk.fileName()).isEmpty();
    ok=ok&&disk.open(QIODevice::WriteOnly|QIODevice::Truncate)&&disk.write("disk",4)==4;
    disk.close();
    ok=ok&&import_runtime_file(install,"echotalk",disk.fileName()).isEmpty();
    QFile helper(files.filePath(runtime_filenames("echotalk").first()));
    ok=ok&&helper.open(QIODevice::WriteOnly)&&helper.write("test",4)==4;
    helper.close();
    ok=ok&&import_runtime_file(install,"echotalk",helper.fileName()).isEmpty();
#ifndef _WIN32
    ok=ok&&QFileInfo(QDir(install).filePath("echotalk/say")).isExecutable();
#endif
    std::printf("RUNTIME_IMPORT copy, duplicate refusal, backend validation, absolute root and disk size cap=%d\n",ok);
#endif
    obs_shutdown();
    std::printf("RUNTIME_MISSING_OBS all source IDs visible without external runtimes=%d\n",ok);
    return ok?0:4;
}
