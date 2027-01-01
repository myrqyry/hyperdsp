#pragma once
#include "platform/runtime_library.hpp"
#include "port_ramp.hpp"
// Optional trusted-local Faust interpreter backend; requires matching libfaust SDK.
#include <faust/dsp/interpreter-dsp-c.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
namespace hyperdsp {
struct FaustRuntime {
    platform::RuntimeLibrary library{"faust",{
#ifdef _WIN32
        "libfaust.dll","faust.dll"
#elif defined(__APPLE__)
        "libfaust.2.dylib","libfaust.dylib"
#else
        "libfaust.so.2"
#endif
    }};
    decltype(&::createCInterpreterDSPFactoryFromString) createCInterpreterDSPFactoryFromString=library.required<decltype(&::createCInterpreterDSPFactoryFromString)>("createCInterpreterDSPFactoryFromString");
    decltype(&::createCInterpreterDSPInstance) createCInterpreterDSPInstance=library.required<decltype(&::createCInterpreterDSPInstance)>("createCInterpreterDSPInstance");
    decltype(&::deleteCInterpreterDSPInstance) deleteCInterpreterDSPInstance=library.required<decltype(&::deleteCInterpreterDSPInstance)>("deleteCInterpreterDSPInstance");
    decltype(&::deleteCInterpreterDSPFactory) deleteCInterpreterDSPFactory=library.required<decltype(&::deleteCInterpreterDSPFactory)>("deleteCInterpreterDSPFactory");
    decltype(&::getNumInputsCInterpreterDSPInstance) getNumInputsCInterpreterDSPInstance=library.required<decltype(&::getNumInputsCInterpreterDSPInstance)>("getNumInputsCInterpreterDSPInstance");
    decltype(&::getNumOutputsCInterpreterDSPInstance) getNumOutputsCInterpreterDSPInstance=library.required<decltype(&::getNumOutputsCInterpreterDSPInstance)>("getNumOutputsCInterpreterDSPInstance");
    decltype(&::buildUserInterfaceCInterpreterDSPInstance) buildUserInterfaceCInterpreterDSPInstance=library.required<decltype(&::buildUserInterfaceCInterpreterDSPInstance)>("buildUserInterfaceCInterpreterDSPInstance");
    decltype(&::initCInterpreterDSPInstance) initCInterpreterDSPInstance=library.required<decltype(&::initCInterpreterDSPInstance)>("initCInterpreterDSPInstance");
    decltype(&::computeCInterpreterDSPInstance) computeCInterpreterDSPInstance=library.required<decltype(&::computeCInterpreterDSPInstance)>("computeCInterpreterDSPInstance");
    decltype(&::getCLibFaustVersion) getCLibFaustVersion=library.required<decltype(&::getCLibFaustVersion)>("getCLibFaustVersion");
    static FaustRuntime& get(){static FaustRuntime runtime;return runtime;}
};

class FaustEffect {
public:
    static constexpr unsigned max_controls=64;
    struct Control {std::string label;float initial,min,max,step;bool button=false;};
private:
    struct Instance {interpreter_dsp* dsp=nullptr;std::vector<float*> zones;};
    struct Collector {
        std::vector<Control> controls;
        std::vector<float*> zones;
        bool invalid=false;
        static void box(void*,const char*){}
        static void close(void*){}
        static void declare(void*,float*,const char*,const char*){}
        static void meter(void*,const char*,float*,float,float){}
        static void soundfile(void* p,const char*,const char*,Soundfile**){static_cast<Collector*>(p)->invalid=true;}
        static void add(void* ptr,const char* label,float* zone,float init,float min,float max,float step,bool button) noexcept {
            auto& c=*static_cast<Collector*>(ptr);
            if(!zone||!label||c.zones.size()>=max_controls||!std::isfinite(init)||!std::isfinite(min)||!std::isfinite(max)||!std::isfinite(step)||min>max||step<0||init<min||init>max){c.invalid=true;return;}
            try{c.controls.push_back({std::string(label).substr(0,128),init,min,max,step,button});c.zones.push_back(zone);}
            catch(...){c.invalid=true;}
        }
        static void slider(void* p,const char* l,float* z,float i,float n,float x,float s){add(p,l,z,i,n,x,s,false);}
        static void button(void* p,const char* l,float* z){add(p,l,z,0,0,1,1,true);}
        UIGlue glue(){return {this,box,box,box,close,button,button,slider,slider,slider,meter,meter,soundfile,declare};}
    };
    static inline std::recursive_mutex compiler_mutex_;
    FaustRuntime& api_=FaustRuntime::get();
    interpreter_dsp_factory* factory_=nullptr;
    std::vector<Instance> instances_;
    std::vector<Control> controls_;
    unsigned channels_=0,instance_channels_=0,rate_=0;
    std::array<PortRamp,max_controls> ramps_{};
    bool started_=false,ramping_=false;
    unsigned quantum_left_=0;
    void write(unsigned j,float value)noexcept{
        for(auto& instance:instances_)*instance.zones[j]=value;
    }
    static constexpr unsigned chunk=256;
    std::array<std::array<float,chunk>,8> input_{},output_{};
    FaustEffect()=default;
public:
    FaustEffect(const FaustEffect&)=delete;
    FaustEffect& operator=(const FaustEffect&)=delete;
    ~FaustEffect(){
        std::lock_guard lock(compiler_mutex_);
        for(auto& i:instances_)if(i.dsp)api_.deleteCInterpreterDSPInstance(i.dsp);
        if(factory_)api_.deleteCInterpreterDSPFactory(factory_);
    }
    const std::vector<Control>& controls()const noexcept{return controls_;}
    static std::unique_ptr<FaustEffect> compile(const std::string& source,const std::string& include_dir,unsigned rate,unsigned channels){
        if(source.empty()||source.size()>256*1024||source.find('\0')!=source.npos||channels<1||channels>8||rate<8000||rate>192000)throw std::invalid_argument("Invalid Faust source or stream format");
        std::lock_guard lock(compiler_mutex_);
        auto result=std::unique_ptr<FaustEffect>(new FaustEffect);
        auto& api=result->api_;
        const char* version=api.getCLibFaustVersion();
        if(!version||std::string_view(version).substr(0,2)!="2.")throw std::runtime_error("Faust 2.x runtime required");
        char error[4096]{};
        const char* options[]={"-single","-I",include_dir.c_str()};
        result->factory_=api.createCInterpreterDSPFactoryFromString("HyperDSP",source.c_str(),include_dir.empty()?1:3,options,error);
        if(!result->factory_)throw std::runtime_error(std::string(error,std::find(error,error+sizeof(error),char(0))));
        result->instances_.reserve(channels);
        auto instance=[&](){
            auto* dsp=api.createCInterpreterDSPInstance(result->factory_);
            if(!dsp)throw std::runtime_error("Faust instance creation failed");
            result->instances_.push_back({dsp,{}});
            return dsp;
        };
        auto* first=instance();
        int inputs=api.getNumInputsCInterpreterDSPInstance(first),outputs=api.getNumOutputsCInterpreterDSPInstance(first);
        if(inputs!=outputs||(inputs!=1&&inputs!=int(channels)))throw std::runtime_error("Faust DSP must be 1-in/1-out or match stream channel count");
        result->channels_=channels;result->instance_channels_=unsigned(inputs);result->rate_=rate;
        while(result->instances_.size()<channels/result->instance_channels_)instance();
        for(auto& i:result->instances_){
            Collector c;auto ui=c.glue();api.buildUserInterfaceCInterpreterDSPInstance(i.dsp,&ui);
            if(c.invalid)throw std::runtime_error("Unsupported Faust controls, soundfile widget, or control limit exceeded");
            if(&i==&result->instances_.front())result->controls_=c.controls;
            else if(c.controls.size()!=result->controls_.size())throw std::runtime_error("Inconsistent Faust instance controls");
            i.zones=std::move(c.zones);
            api.initCInterpreterDSPInstance(i.dsp,int(rate));
        }
        return result;
    }
    void process(float* const* planes,unsigned channels,unsigned frames,const std::array<float,max_controls>& values) noexcept {
        if(channels!=channels_||!planes||!frames)return;
        for(unsigned j=0;j<controls_.size();++j){
            const auto& c=controls_[j];
            float v=std::isfinite(values[j])?std::clamp(values[j],c.min,c.max):c.initial;
            if(c.button)v=v>=.5f?1.f:0.f;
            auto& ramp=ramps_[j];
            if(!started_||c.button||integral_control_grid(c.min,c.max,c.step)){
                ramp.reset(v);write(j,v);
            }else if(ramp.set(v,rate_/100)){
                ramping_=true;quantum_left_=0;
            }
        }
        started_=true;
        for(unsigned offset=0;offset<frames;){
            unsigned n=std::min(chunk,frames-offset);
            if(ramping_){
                if(!quantum_left_){
                    quantum_left_=port_control_quantum;
                    for(unsigned j=0;j<controls_.size();++j)if(auto left=ramps_[j].remaining())
                        quantum_left_=std::min(quantum_left_,left);
                    // Quantum midpoint value: no half-quantum lag.
                    for(unsigned j=0;j<controls_.size();++j)if(ramps_[j].remaining())
                        write(j,ramps_[j].current_after(quantum_left_/2));
                }
                n=std::min(n,quantum_left_);
            }
            for(unsigned c=0;c<channels;++c)for(unsigned j=0;j<n;++j){
                float v=planes[c]?planes[c][offset+j]:0;
                input_[c][j]=std::isfinite(v)?std::clamp(v,-128.f,128.f):0;
            }
            for(unsigned k=0;k<instances_.size();++k){
                std::array<float*,8> in{},out{};
                for(unsigned c=0;c<instance_channels_;++c){in[c]=input_[k*instance_channels_+c].data();out[c]=output_[k*instance_channels_+c].data();}
                api_.computeCInterpreterDSPInstance(instances_[k].dsp,int(n),in.data(),out.data());
            }
            for(unsigned c=0;c<channels;++c)if(planes[c])for(unsigned j=0;j<n;++j){
                float v=output_[c][j];planes[c][offset+j]=std::isfinite(v)?v:input_[c][j];
            }
            if(ramping_){
                quantum_left_-=n;bool pending=false;
                for(unsigned j=0;j<controls_.size();++j){
                    auto& ramp=ramps_[j];if(!ramp.remaining())continue;
                    ramp.advance(n);pending|=ramp.remaining()!=0;
                    if(!ramp.remaining())write(j,ramp.current());
                }
                ramping_=pending;
            }
            offset+=n;
        }
    }
};
}
