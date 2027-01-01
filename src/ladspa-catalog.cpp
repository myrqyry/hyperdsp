#include "ladspa-catalog.hpp"
#include "lv2-catalog.hpp"
#include "platform/scan_process.hpp"
#include <mutex>
#include <thread>
#include <condition_variable>
#include <chrono>
namespace hyperdsp {
enum class ScanFormat {ladspa,clap,lv2};
namespace {
std::mutex mutex;
// Serializes start_scan against stop() so the monitor jthread is
// never created, joined, or observed joinable concurrently (the
// stop/start race: a scan could run with no monitor, or stop could
// join a monitor a concurrent start had just created).
std::mutex lifecycle_mutex;
std::condition_variable cv;
platform::ScanProcess child;
std::string state="Ready to scan trusted installed effects.";
uint64_t revision=0;
bool running=false;
ScanFormat activeFormat=ScanFormat::ladspa;
std::vector<obs_weak_source_t*> watchers;
std::jthread monitor;
void watch(obs_source_t* source){
    if(!source)return;
    auto* weak=obs_source_get_weak_source(source);
    if(!weak)return;
    if(std::find(watchers.begin(),watchers.end(),weak)!=watchers.end())obs_weak_source_release(weak);
    else watchers.push_back(weak);
}
void monitor_scans(std::stop_token stop){
    using namespace std::chrono_literals;
    try{
    std::unique_lock lock(mutex);
    while(!stop.stop_requested()){
        cv.wait_for(lock,100ms,[&]{return stop.stop_requested()||running;});
        if(stop.stop_requested())break;
        if(!running)continue;
        auto result=child.poll();
        if(result==platform::ScanResult::running){
            cv.wait_for(lock,100ms,[&]{return stop.stop_requested();});continue;
        }
        running=false;++revision;
        state=result==platform::ScanResult::success?"Scan finished. Catalog updated.":"Scan failed. Previous catalog preserved if available; see OBS log.";
        auto notify=std::move(watchers);watchers.clear();
        lock.unlock();
        for(auto* weak:notify){
            if(auto* source=obs_weak_source_get_source(weak)){
                if(!obs_source_removed(source))obs_source_update_properties(source);
                obs_source_release(source);
            }
            obs_weak_source_release(weak);
        }
        lock.lock();
    }
    }catch(...){
        // Top-level guard: a throwing poll/notify must not terminate
        // OBS. Mark the scan finished so a later start can retry.
        std::lock_guard lock(mutex);
        if(running){running=false;++revision;state="Scan monitor failed. Previous catalog preserved if available; see OBS log.";}
    }
}
}
static std::string start_scan(ScanFormat format,obs_source_t* source=nullptr){
    const bool clap=format==ScanFormat::clap,lv2=format==ScanFormat::lv2;
    std::lock_guard lifecycle(lifecycle_mutex);
    std::lock_guard lock(mutex);
    if(running){if(format==activeFormat)watch(source);return state;}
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
    running=true;activeFormat=format;watch(source);
    if(!monitor.joinable()){
        try{monitor=std::jthread(monitor_scans);}
        catch(...){child.stop();running=false;for(auto* weak:watchers)obs_weak_source_release(weak);watchers.clear();return state="Could not start scan monitor.";}
    }
    cv.notify_all();
    return state=lv2?"Qualifying installed LV2 effects.":clap?"Scanning installed CLAP effects.":"Scanning installed effects.";
}
std::string CatalogScan::start(obs_source_t* source){return start_scan(ScanFormat::ladspa,source);}
std::string CatalogScan::start_clap(obs_source_t* source){return start_scan(ScanFormat::clap,source);}
std::string CatalogScan::start_lv2(){return start_scan(ScanFormat::lv2);}
CatalogScan::Snapshot CatalogScan::snapshot(){std::lock_guard lock(mutex);return {revision,running,state};}
std::string CatalogScan::status(){return snapshot().status;}
void CatalogScan::stop(){
    // Join bound: the monitor wakes within 100 ms of stop; after that
    // it can only block in one watcher notification (OBS property
    // update, host-controlled) and child.stop() kill/wait. There is
    // no safe way to abandon the jthread, so the join is documented
    // rather than timed out into a use-after-free.
    std::lock_guard lifecycle(lifecycle_mutex);
    if(monitor.joinable()){monitor.request_stop();cv.notify_all();monitor.join();}
    std::lock_guard lock(mutex);
    child.stop();
    if(running){running=false;++revision;state="Scan stopped.";}
    for(auto* weak:watchers)obs_weak_source_release(weak);
    watchers.clear();
}
}
