#include "framework/dsp/clap_engine.hpp"
#include <array>
#include <chrono>
#include <cstdio>
#include <future>
#include <thread>
using namespace hyperdsp;
using namespace std::chrono_literals;
int main(int argc,char** argv){
    if(argc!=2)return 2;
    auto file=platform::utf8_path(std::filesystem::absolute(platform::native_path(argv[1])));
    auto& service=clap_live::Service::instance();
    ClapEngine unbound;
    if(unbound.open(file,"org.hyperdsp.test.gain",48000,2))return 3;
    if(!service.bind_main_thread())return 4;
    auto wrongOwner=std::async(std::launch::async,[&]{return service.bind_main_thread()||service.pump();});
    if(wrongOwner.get())return 4;
    // Keep an independent reference to the fixture to observe actual OS
    // thread identity, not merely the host's self-reported thread extension.
    auto* lib=platform::open_library(file);
    if(!lib)return 5;
    using Check=bool(CLAP_ABI*)();
    using Count=uint32_t(CLAP_ABI*)();
    auto correct=platform::library_symbol<Check>(lib,"clap_fixture_lifecycle_thread");
    auto callbacks=platform::library_symbol<Count>(lib,"clap_fixture_callback_count");
    auto clean=platform::library_symbol<Count>(lib,"clap_fixture_deinit_count");
    if(!correct||!callbacks||!clean)return 6;
    auto before=clean();
    auto prepared=std::async(std::launch::async,[&]{
        auto engine=std::make_unique<ClapEngine>();
        if(!engine->open(file,"org.hyperdsp.test.gain",48000,2))return std::unique_ptr<ClapEngine>{};
        return engine;
    });
    while(prepared.wait_for(1ms)!=std::future_status::ready)service.pump();
    auto engine=prepared.get();
    if(!engine||!correct()||!callbacks())return 7;
    auto count=callbacks();
    // Audio ownership migrates between serialized worker calls.
    auto run=[&](float expected){
        float l=.4f,r=-.2f;float* p[]={&l,&r};
        std::thread audio([&]{engine->process(p,2,1);});audio.join();
        return std::abs(l-expected)<1e-6&&std::abs(r+expected*.5f)<1e-6;
    };
    engine->set(unsigned(engine->find("param_17")),.5);
    if(!run(.2f)||!run(.2f)||engine->failed())return 8;
    service.pump();
    if(callbacks()<=count||!correct())return 9;
    auto saved=std::async(std::launch::async,[&]{return engine->snapshot();});
    while(saved.wait_for(1ms)!=std::future_status::ready)service.pump();
    auto state=saved.get();double value=0;
    if(!state||state->size()!=sizeof(value))return 10;
    std::memcpy(&value,state->data(),sizeof(value));
    if(value!=.5)return 11;
    auto retired=std::async(std::launch::async,[p=std::move(engine)]()mutable{p.reset();});
    while(retired.wait_for(1ms)!=std::future_status::ready)service.pump();
    retired.get();
    if(!correct()||clean()!=before+1)return 12;
    platform::close_library(lib);
    std::puts("CLAP_MAIN_OWNER_PASS=1");return 0;
}
