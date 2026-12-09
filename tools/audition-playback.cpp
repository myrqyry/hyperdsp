// Explicit input and output only. No default device, device settings change, OBS
// audio output, file decode, network, or allocation in the PCM callback.
#include "miniaudio.h"
#include "native-capture-queue.hpp"
#include <jansson.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
namespace {
constexpr unsigned max_seconds=8;
#if defined(_WIN32)
constexpr ma_backend backend=ma_backend_wasapi;
#elif defined(__APPLE__)
constexpr ma_backend backend=ma_backend_coreaudio;
#else
constexpr ma_backend backend=ma_backend_pulseaudio;
#endif
unsigned number(const char* s,unsigned lo,unsigned hi){
    unsigned n=0;auto* end=s+std::strlen(s);
    auto [p,ec]=std::from_chars(s,end,n);
    if(ec!=std::errc{}||p!=end||n<lo||n>hi)throw std::invalid_argument("Invalid PCM format");
    return n;
}
template<size_t N>std::string bounded_string(const char (&v)[N]){
    auto end=std::find(v,v+N,'\0');return end==v+N?std::string{}:std::string(v,end);
}
std::string identity(const ma_device_id& id){
#ifdef _WIN32
    // ASCII hex of the actual endpoint ID, independent of the console codepage.
    std::string out;constexpr char digits[]="0123456789abcdef";
    auto end=std::find(std::begin(id.wasapi),std::end(id.wasapi),0);
    if(end==std::end(id.wasapi))return {};
    for(auto p=std::begin(id.wasapi);p!=end;++p){
        auto unit=uint16_t(*p);
        for(int shift:{12,8,4,0})out+=digits[(unit>>shift)&15];
    }
    return out;
#elif defined(__APPLE__)
    return bounded_string(id.coreaudio);
#else
    return bounded_string(id.pulse);
#endif
}
struct Context {
    ma_context value{};
    Context(){
        auto config=ma_context_config_init();
        config.pulse.pApplicationName="HyperDSP audition";
        if(ma_context_init(&backend,1,&config,&value)!=MA_SUCCESS)throw std::runtime_error("Native audio backend unavailable");
    }
    ~Context(){ma_context_uninit(&value);}
    std::vector<ma_device_info> devices(bool capture=false){
        ma_device_info* info=nullptr;ma_uint32 count=0;
        if((capture?ma_context_get_devices(&value,nullptr,nullptr,&info,&count):ma_context_get_devices(&value,&info,&count,nullptr,nullptr))!=MA_SUCCESS||count>1024)
            throw std::runtime_error("Device enumeration failed");
        if(!count)return {};
        return {info,info+count};
    }
};
struct Pcm {
    std::vector<int16_t> data;
    unsigned channels=1;
    size_t offset=0,drain=0;
    std::atomic<bool> finished{false},failed{false};
    void fill(int16_t* out,size_t frames)noexcept{
        const auto samples=frames*channels;
        std::fill_n(out,samples,int16_t(0));
        if(failed.load(std::memory_order_relaxed)||finished.load(std::memory_order_relaxed))return;
        const size_t count=std::min(samples,data.size()-offset);
        if(count)std::memcpy(out,data.data()+offset,count*sizeof(int16_t));
        offset+=count;
        // Supply silence for a bounded drain interval, then let the owner
        // stop the device. No device calls from the callback.
        if(offset==data.size()){
            const auto extra=(samples-count)/channels;
            if(extra>=drain){drain=0;finished.store(true,std::memory_order_release);}
            else drain-=extra;
        }
    }
    static void callback(ma_device* d,void* out,const void*,ma_uint32 frames){
        if(out)static_cast<Pcm*>(d->pUserData)->fill(static_cast<int16_t*>(out),frames);
    }
    static void notify(const ma_device_notification* n){
        auto& p=*static_cast<Pcm*>(n->pDevice->pUserData);
        if(n->type==ma_device_notification_type_rerouted||n->type==ma_device_notification_type_interruption_began||
           (n->type==ma_device_notification_type_stopped&&!p.finished.load(std::memory_order_acquire)))
            p.failed.store(true,std::memory_order_release);
    }
};
void read_pcm(Pcm& pcm,unsigned rate,unsigned channels){
    pcm.channels=channels;
    const size_t max=size_t(rate)*max_seconds*channels*2;
    std::vector<unsigned char> bytes(max+1);
    std::cin.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()));
    auto count=size_t(std::cin.gcount());
    if(std::cin.bad()||count==0||count>max||count%(channels*2))throw std::invalid_argument("Invalid PCM length (complete frames, at most 8 seconds)");
    pcm.data.resize(count/2);
    for(size_t i=0;i<pcm.data.size();++i){
        unsigned v=unsigned(bytes[2*i])|(unsigned(bytes[2*i+1])<<8);
        pcm.data[i]=int16_t(v>=32768?int(v)-65536:int(v));
    }
    pcm.drain=rate/4;
}
void list(bool capture=false){
    Context c;auto items=c.devices(capture);
    std::unique_ptr<json_t,decltype(&json_decref)> array(json_array(),json_decref);
    if(!array)throw std::bad_alloc();
    std::vector<std::string> seen;
    for(auto& d:items){
        auto id=identity(d.id);
        if(id.empty()||std::find(seen.begin(),seen.end(),id)!=seen.end())continue;
        auto name=bounded_string(d.name);
        auto* entry=json_pack("{s:s,s:s}","id",id.c_str(),"name",name.empty()?id.c_str():name.c_str());
        if(entry&&json_array_append_new(array.get(),entry)==0)seen.push_back(std::move(id));
    }
    if(json_dumpf(array.get(),stdout,JSON_COMPACT|JSON_ENSURE_ASCII)!=0)throw std::runtime_error("Output list serialization failed");
    std::puts("");
}
void play(const std::string& id,unsigned rate,unsigned channels){
    if(id.empty()||id.size()>1024)throw std::invalid_argument("Select an explicit output device");
    Pcm pcm;read_pcm(pcm,rate,channels);
    Context c;auto items=c.devices();
    auto it=std::find_if(items.begin(),items.end(),[&](const auto& d){return identity(d.id)==id;});
    if(it==items.end())throw std::runtime_error("Selected output is unavailable; refresh devices");
    auto config=ma_device_config_init(ma_device_type_playback);
    config.playback.pDeviceID=&it->id;config.playback.format=ma_format_s16;
    config.playback.channels=channels;config.sampleRate=rate;
    config.periodSizeInMilliseconds=20;config.periods=3;
    config.wasapi.noAutoStreamRouting=MA_TRUE;
    config.coreaudio.allowNominalSampleRateChange=MA_FALSE;
    config.pulse.pStreamNamePlayback="HyperDSP isolated audition";
    config.dataCallback=Pcm::callback;config.notificationCallback=Pcm::notify;config.pUserData=&pcm;
    ma_device device{};
    if(ma_device_init(&c.value,&config,&device)!=MA_SUCCESS)throw std::runtime_error("Cannot open selected output");
    struct Guard{ma_device* d;~Guard(){ma_device_uninit(d);}} guard{&device};
    ma_device_info actual{};
    if(ma_device_get_info(&device,ma_device_type_playback,&actual)!=MA_SUCCESS||identity(actual.id)!=id)
        throw std::runtime_error("Selected output identity could not be confirmed");
    if(ma_device_start(&device)!=MA_SUCCESS)throw std::runtime_error("Cannot start selected output");
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(max_seconds+5);
    while(!pcm.finished.load(std::memory_order_acquire)&&!pcm.failed.load(std::memory_order_acquire)&&
          std::chrono::steady_clock::now()<deadline&&ma_device_get_state(&device)==ma_device_state_started)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    bool ok=pcm.finished.load(std::memory_order_acquire)&&!pcm.failed.load(std::memory_order_acquire);
    if(ma_device_stop(&device)!=MA_SUCCESS||!ok)throw std::runtime_error("Playback stopped before completion or output changed");
}
struct Capture {
    NativeCaptureQueue queue;
    std::atomic<bool> failed{false};
    static void callback(ma_device* d,void*,const void* in,ma_uint32 frames){
        static_cast<Capture*>(d->pUserData)->queue.push(static_cast<const int16_t*>(in),frames);
    }
    static void notify(const ma_device_notification* n){
        if(n->type==ma_device_notification_type_rerouted||
           n->type==ma_device_notification_type_interruption_began||
           n->type==ma_device_notification_type_stopped)
            static_cast<Capture*>(n->pDevice->pUserData)->failed.store(true,std::memory_order_release);
    }
};
bool write_u32(uint32_t x){
    unsigned char b[4]={static_cast<unsigned char>(x),static_cast<unsigned char>(x>>8),static_cast<unsigned char>(x>>16),static_cast<unsigned char>(x>>24)};
    return std::fwrite(b,1,4,stdout)==4;
}
void capture(const std::string& id){
    if(id.empty()||id.size()>1024)throw std::invalid_argument("Select an explicit input device");
    Context c;auto items=c.devices(true);
    auto it=std::find_if(items.begin(),items.end(),[&](const auto& d){return identity(d.id)==id;});
    if(it==items.end())throw std::runtime_error("Selected input is unavailable; refresh devices");
    Capture state;
    auto config=ma_device_config_init(ma_device_type_capture);
    config.capture.pDeviceID=&it->id;config.capture.format=ma_format_s16;
    config.capture.channels=1;config.sampleRate=16000;
    config.periodSizeInMilliseconds=20;config.periods=3;
    config.wasapi.noAutoStreamRouting=MA_TRUE;
    config.coreaudio.allowNominalSampleRateChange=MA_FALSE;
    config.pulse.pStreamNameCapture="MQR isolated PCM capture";
    config.dataCallback=Capture::callback;config.notificationCallback=Capture::notify;config.pUserData=&state;
    ma_device device{};
    if(ma_device_init(&c.value,&config,&device)!=MA_SUCCESS)throw std::runtime_error("Cannot open selected input");
    struct Guard{ma_device* d;~Guard(){ma_device_uninit(d);}} guard{&device};
    ma_device_info actual{};
    if(ma_device_get_info(&device,ma_device_type_capture,&actual)!=MA_SUCCESS||identity(actual.id)!=id)
        throw std::runtime_error("Selected input identity could not be confirmed");
    if(ma_device_start(&device)!=MA_SUCCESS)throw std::runtime_error("Cannot start selected input");
    if(std::fwrite("MQRPCM1\n",1,8,stdout)!=8||std::fflush(stdout))throw std::runtime_error("Capture transport closed");
    std::array<unsigned char,NativeCaptureQueue::block_samples*2> bytes{};
    while(!state.failed.load(std::memory_order_acquire)&&ma_device_get_state(&device)==ma_device_state_started){
        if(const auto* b=state.queue.front()){
            for(unsigned i=0;i<b->count;++i){const auto x=uint16_t(b->pcm[i]);bytes[i*2]=static_cast<unsigned char>(x);bytes[i*2+1]=static_cast<unsigned char>(x>>8);}
            if(!write_u32(b->count*2)||!write_u32(b->gap)||std::fwrite(bytes.data(),1,b->count*2,stdout)!=b->count*2||std::fflush(stdout))
                throw std::runtime_error("Capture transport closed");
            state.queue.pop();
        }else std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("Capture interrupted or input changed");
}
bool self_test(){
    NativeCaptureQueue q;
    int16_t v=7;
    for(unsigned i=0;i<NativeCaptureQueue::slots-1;++i)q.push(&v,1);
    q.push(&v,1);
    for(unsigned i=0;i<NativeCaptureQueue::slots-1;++i){auto b=q.front();if(!b||b->count!=1||b->gap||b->pcm[0]!=7)return false;q.pop();}
    if(q.front())return false;
    q.push(&v,1);if(!q.front()||q.front()->gap!=1)return false;q.pop();
    Pcm p;p.channels=2;p.data={1,2,3,4,5,6};p.drain=3;
    int16_t out[4]{};
    p.fill(out,2);if(out[0]!=1||out[1]!=2||out[2]!=3||out[3]!=4||p.finished)return false;
    p.fill(out,2);if(out[0]!=5||out[1]!=6||out[2]||out[3]||p.finished)return false;
    p.fill(out,2);if(out[0]||out[1]||out[2]||out[3]||!p.finished)return false;
    Pcm stopped;stopped.data={99};stopped.failed=true;stopped.fill(out,1);
    return out[0]==0&&stopped.offset==0;
}
}
int main(int argc,char** argv){
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    try{
        if(argc==2&&std::string(argv[1])=="--self-test")return self_test()?0:1;
        if(argc==2&&std::string(argv[1])=="--version"){std::cout<<ma_version_string()<<"\n";return 0;}
        if(argc==2&&std::string(argv[1])=="--list"){list();return 0;}
        if(argc==2&&std::string(argv[1])=="--list-inputs"){list(true);return 0;}
        if(argc==3&&std::string(argv[1])=="--capture"){capture(argv[2]);return 0;}
        if(argc==5&&std::string(argv[1])=="--play"){play(argv[2],number(argv[3],8000,192000),number(argv[4],1,2));return 0;}
        throw std::invalid_argument("Usage: --list | --list-inputs | --play DEVICE RATE CHANNELS < PCM16LE | --capture DEVICE | --self-test | --version");
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
