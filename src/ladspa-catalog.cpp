#include "ladspa-catalog.hpp"
#include "lv2-catalog.hpp"
#include "platform/scan_process.hpp"
#include <mutex>
namespace hyperdsp {
namespace {
std::mutex mutex;
platform::ScanProcess child;
std::string state="Ready to scan trusted installed effects.";
void reap(){
    auto result=child.poll();
    if(result==platform::ScanResult::success)state="Scan finished. Reload catalog to see results.";
    else if(result==platform::ScanResult::failed)state="Scan failed. Previous catalog preserved if available; see OBS log.";
}
}
enum class ScanFormat {ladspa,clap,lv2};
static std::string start_scan(ScanFormat format){
    const bool clap=format==ScanFormat::clap,lv2=format==ScanFormat::lv2;
    std::lock_guard lock(mutex);reap();
    if(child.poll()==platform::ScanResult::running)return state;
    namespace fs=std::filesystem;
    const char* binary=obs_get_module_binary_path(obs_current_module());
    if(!binary)return state="Scanner location unavailable.";
    const fs::path base=platform::native_path(binary).parent_path();
    // Build tree: adjacent tools. OBS33: module-root/tools.
    // Legacy OBS: plugin-root/bin/64bit/module.so and plugin-root/tools.
    std::error_code ec;
    const char* script_name=lv2?"scan-lv2.py":clap?"scan-clap.py":"scan-ladspa.py";
    const char* probe_name=lv2?"hyperdsp-lv2-probe":clap?
#ifdef _WIN32
        "hyperdsp-clap-probe.exe"
#else
        "hyperdsp-clap-probe"
#endif
        :platform::probe_name;
    const auto complete=[&](const fs::path& dir){
        return fs::is_regular_file(dir/script_name,ec)&&fs::is_regular_file(dir/probe_name,ec);
    };
    fs::path tools=base;
    if(!complete(tools))tools=base/"tools";
    if(!complete(tools)&&base.filename()=="64bit"&&base.parent_path().filename()=="bin")
        tools=base.parent_path().parent_path()/"tools";
    if(!complete(tools)&&base.filename()=="MacOS"&&base.parent_path().filename()=="Contents")
        tools=base.parent_path()/"Resources"/"tools";
    const auto script=tools/script_name,probe=tools/probe_name;
    auto output=lv2?lv2_catalog_path():clap?clap_catalog_path():catalog_path();
    if(output.empty()||!fs::is_regular_file(script,ec)||!fs::is_regular_file(probe,ec))
        return state="Scanner files missing; install HyperDSP with its tools.";
#ifdef _WIN32
    const char* python="python";
#else
    const char* python="python3";
#endif
    std::vector<std::string> args{platform::utf8_path(script),"--probe",platform::utf8_path(probe),"--output",output};
    if(clap)args.push_back("--inspect");
    int rc=child.start(python,std::move(args));
    if(rc){blog(LOG_WARNING,"[HyperDSP] External effect scanner launch failed: %d",rc);return state="Could not start scanner (Python 3 required).";}
    return state=lv2?"Qualifying installed LV2 effects. Click Reload catalog when ready.":clap?"Scanning installed CLAP effects. Click Reload catalog when ready.":"Scanning installed effects. Click Reload catalog when ready.";
}
std::string CatalogScan::start(){return start_scan(ScanFormat::ladspa);}
std::string CatalogScan::start_clap(){return start_scan(ScanFormat::clap);}
std::string CatalogScan::start_lv2(){return start_scan(ScanFormat::lv2);}
std::string CatalogScan::status(){std::lock_guard lock(mutex);reap();return state;}
void CatalogScan::stop(){
    std::lock_guard lock(mutex);reap();
    child.stop();
}
}
