#pragma once
#include "platform/runtime_library.hpp"
#include "port_ramp.hpp"
// Csound 6 host API. Trusted local programs only; not a sandbox.
#include <csound.h>
#include <jansson.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
namespace hyperdsp {
struct CsoundRuntime {
    platform::RuntimeLibrary library{"csound",{
#ifdef _WIN32
        "csound64.dll","libcsound64.dll"
#elif defined(__APPLE__)
        "libcsound64.6.0.dylib","libcsound64.dylib"
#else
        "libcsound64.so.6.0","libcsound64.so.6"
#endif
    }};
    decltype(&::csoundCompileCsdText) csoundCompileCsdText=library.required<decltype(&::csoundCompileCsdText)>("csoundCompileCsdText");
    decltype(&::csoundCreate) csoundCreate=library.required<decltype(&::csoundCreate)>("csoundCreate");
    decltype(&::csoundDeleteChannelList) csoundDeleteChannelList=library.required<decltype(&::csoundDeleteChannelList)>("csoundDeleteChannelList");
    decltype(&::csoundDestroy) csoundDestroy=library.required<decltype(&::csoundDestroy)>("csoundDestroy");
    decltype(&::csoundGet0dBFS) csoundGet0dBFS=library.required<decltype(&::csoundGet0dBFS)>("csoundGet0dBFS");
    decltype(&::csoundGetChannelPtr) csoundGetChannelPtr=library.required<decltype(&::csoundGetChannelPtr)>("csoundGetChannelPtr");
    decltype(&::csoundGetKsmps) csoundGetKsmps=library.required<decltype(&::csoundGetKsmps)>("csoundGetKsmps");
    decltype(&::csoundGetNchnls) csoundGetNchnls=library.required<decltype(&::csoundGetNchnls)>("csoundGetNchnls");
    decltype(&::csoundGetNchnlsInput) csoundGetNchnlsInput=library.required<decltype(&::csoundGetNchnlsInput)>("csoundGetNchnlsInput");
    decltype(&::csoundGetSizeOfMYFLT) csoundGetSizeOfMYFLT=library.required<decltype(&::csoundGetSizeOfMYFLT)>("csoundGetSizeOfMYFLT");
    decltype(&::csoundGetSpin) csoundGetSpin=library.required<decltype(&::csoundGetSpin)>("csoundGetSpin");
    decltype(&::csoundGetSpout) csoundGetSpout=library.required<decltype(&::csoundGetSpout)>("csoundGetSpout");
    decltype(&::csoundGetSr) csoundGetSr=library.required<decltype(&::csoundGetSr)>("csoundGetSr");
    decltype(&::csoundGetVersion) csoundGetVersion=library.required<decltype(&::csoundGetVersion)>("csoundGetVersion");
    decltype(&::csoundListChannels) csoundListChannels=library.required<decltype(&::csoundListChannels)>("csoundListChannels");
    decltype(&::csoundPerformKsmps) csoundPerformKsmps=library.required<decltype(&::csoundPerformKsmps)>("csoundPerformKsmps");
    decltype(&::csoundSetHostImplementedAudioIO) csoundSetHostImplementedAudioIO=library.required<decltype(&::csoundSetHostImplementedAudioIO)>("csoundSetHostImplementedAudioIO");
    decltype(&::csoundSetMessageStringCallback) csoundSetMessageStringCallback=library.required<decltype(&::csoundSetMessageStringCallback)>("csoundSetMessageStringCallback");
    decltype(&::csoundSetOption) csoundSetOption=library.required<decltype(&::csoundSetOption)>("csoundSetOption");
    decltype(&::csoundStart) csoundStart=library.required<decltype(&::csoundStart)>("csoundStart");
    static CsoundRuntime& get(){static CsoundRuntime runtime;return runtime;}
};

class CsoundEffect {
public:
    static constexpr unsigned max_controls=64;
    struct Control {std::string name,label;float initial,min,max,step;bool discrete=false;};
private:
    CsoundRuntime& api_=CsoundRuntime::get();
    CSOUND* engine_=nullptr;
    unsigned channels_=0,block_=0,position_=0,rate_=0;
    std::array<PortRamp,max_controls> ramps_{};
    std::array<float,max_controls> held_{};
    bool started_=false,ramping_=false;
    MYFLT scale_=1;
    MYFLT *spin_=nullptr,*spout_=nullptr;
    std::array<float,8*256> output_{};
    bool ended_=false;
    std::vector<Control> controls_;
    std::vector<MYFLT*> zones_;
    CsoundEffect()=default;
    static void quiet(CSOUND*,int,const char*){}
    static float number(json_t* object,const char* key,float fallback){
        auto* n=json_object_get(object,key);
        return json_is_number(n)?float(json_number_value(n)):fallback;
    }
    void add(Control c){
        if(c.name.empty()||c.name.size()>128||!std::isfinite(c.min)||!std::isfinite(c.max)||!std::isfinite(c.initial)||!std::isfinite(c.step)||c.min>=c.max||c.initial<c.min||c.initial>c.max||c.step<=0)throw std::runtime_error("Invalid control metadata");
        c.discrete=c.discrete||integral_control_grid(c.min,c.max,c.step);
        if(auto it=std::find_if(controls_.begin(),controls_.end(),[&](const auto& old){return old.name==c.name;});it!=controls_.end()){
            it->discrete|=c.discrete;return;
        }
        if(controls_.size()>=max_controls)throw std::runtime_error("Too many controls");
        MYFLT* zone=nullptr;
        if(api_.csoundGetChannelPtr(engine_,&zone,c.name.c_str(),CSOUND_CONTROL_CHANNEL|CSOUND_INPUT_CHANNEL)!=0||!zone)throw std::runtime_error("Cannot bind Csound control channel");
        *zone=c.initial;controls_.push_back(std::move(c));zones_.push_back(zone);
    }
public:
    CsoundEffect(const CsoundEffect&)=delete;
    CsoundEffect& operator=(const CsoundEffect&)=delete;
    ~CsoundEffect(){if(engine_)api_.csoundDestroy(engine_);}
    unsigned latency()const noexcept{return block_;}
    const auto& controls()const noexcept{return controls_;}
    static std::unique_ptr<CsoundEffect> compile(std::string source,unsigned rate,unsigned channels){
        if(source.empty()||source.size()>256*1024||source.find('\0')!=source.npos||channels<1||channels>8||rate<8000||rate>192000)throw std::invalid_argument("Invalid Csound source or stream format");
        auto& api=CsoundRuntime::get();
        if(api.csoundGetVersion()/1000!=6||api.csoundGetSizeOfMYFLT()!=sizeof(MYFLT))throw std::runtime_error("Csound 6 runtime/SDK ABI mismatch");
        auto result=std::unique_ptr<CsoundEffect>(new CsoundEffect);
        result->engine_=api.csoundCreate(nullptr);
        if(!result->engine_)throw std::runtime_error("Cannot create Csound");
        auto* engine=result->engine_;
        api.csoundSetMessageStringCallback(engine,quiet);
        api.csoundSetHostImplementedAudioIO(engine,1,0);
        std::unique_ptr<json_t,decltype(&json_decref)> metadata(nullptr,json_decref);
        auto begin=source.find("<Cabbage>");
        if(begin!=source.npos){
            auto end=source.find("</Cabbage>",begin);
            if(end==source.npos)throw std::runtime_error("Unclosed Cabbage section");
            auto json=source.substr(begin+9,end-begin-9);
            json_error_t error{};
            metadata.reset(json_loads(json.c_str(),JSON_REJECT_DUPLICATES,&error));
            if(!json_is_object(metadata.get()))throw std::runtime_error("Only Cabbage 3 JSON metadata is supported");
            source.erase(begin,end+10-begin);
        }
        if(source.find("<CsoundSynthesizer>")==source.npos||source.find("</CsoundSynthesizer>")==source.npos)throw std::runtime_error("Expected a complete Csound document");
        begin=source.find("<CsOptions>");
        if(begin!=source.npos){
            auto end=source.find("</CsOptions>",begin);
            if(end==source.npos)throw std::runtime_error("Unclosed CsOptions");
            source.replace(begin,end+12-begin,"<CsOptions>\n-n -d\n</CsOptions>");
        }
        api.csoundSetOption(engine,"-n");api.csoundSetOption(engine,"-d");
        if(api.csoundCompileCsdText(engine,source.c_str())!=0||api.csoundStart(engine)!=0)throw std::runtime_error("Csound compilation/start failed (check standard opcodes and CSD syntax)");
        result->channels_=channels;result->rate_=rate;result->block_=api.csoundGetKsmps(engine);result->scale_=api.csoundGet0dBFS(engine);
        if(api.csoundGetSr(engine)!=rate||api.csoundGetNchnls(engine)!=channels||api.csoundGetNchnlsInput(engine)!=channels||result->block_<1||result->block_>256||!std::isfinite(result->scale_)||result->scale_<=0)throw std::runtime_error("CSD must match OBS rate and channel counts; ksmps 1..256; finite positive 0dbfs");
        result->spin_=api.csoundGetSpin(engine);result->spout_=api.csoundGetSpout(engine);
        if(!result->spin_||!result->spout_)throw std::runtime_error("Missing host audio buffers");
        auto* widgets=json_object_get(metadata.get(),"widgets");
        size_t wi;json_t* widget;
        json_array_foreach(widgets,wi,widget){
            const char* type=json_string_value(json_object_get(widget,"type"));
            if(!type)continue;
            std::string t=type;
            if(t!="horizontalSlider"&&t!="verticalSlider"&&t!="rotarySlider"&&t!="numberSlider")continue;
            auto* label=json_string_value(json_object_get(json_object_get(widget,"label"),"text"));
            size_t ci;json_t* channel;
            json_array_foreach(json_object_get(widget,"channels"),ci,channel){
                auto* name=json_string_value(json_object_get(channel,"id"));auto* range=json_object_get(channel,"range");
                if(!name||!json_is_object(range))throw std::runtime_error("Invalid Cabbage slider");
                result->add({name,label?label:name,number(range,"defaultValue",0),number(range,"min",0),number(range,"max",1),number(range,"increment",.001f)});
            }
        }
        controlChannelInfo_t* list=nullptr;int count=api.csoundListChannels(engine,&list);
        struct ListGuard {CsoundRuntime& api;CSOUND* engine;controlChannelInfo_t* list;~ListGuard(){if(list)api.csoundDeleteChannelList(engine,list);}} guard{api,engine,list};
        for(int i=0;i<count;++i){
            const auto& c=list[i];
            if((c.type&CSOUND_CHANNEL_TYPE_MASK)!=CSOUND_CONTROL_CHANNEL||!(c.type&CSOUND_INPUT_CHANNEL)||c.hints.behav==CSOUND_CONTROL_CHANNEL_NO_HINTS||c.hints.min>=c.hints.max)continue;
            result->add({c.name,c.name,float(c.hints.dflt),float(c.hints.min),float(c.hints.max),c.hints.behav==CSOUND_CONTROL_CHANNEL_INT?1.f:.001f,c.hints.behav==CSOUND_CONTROL_CHANNEL_INT});
        }
        return result;
    }
    void process(float* const* planes,unsigned channels,unsigned frames,const std::array<float,max_controls>& values) noexcept{
        if(!planes||channels!=channels_||ended_||!frames)return;
        for(unsigned j=0;j<controls_.size();++j){
            const auto& c=controls_[j];
            float v=std::isfinite(values[j])?std::clamp(values[j],c.min,c.max):c.initial;
            auto& ramp=ramps_[j];
            if(!started_||c.discrete)ramp.reset(v);
            else if(ramp.set(v,rate_/100))ramping_=true;
        }
        started_=true;
        for(unsigned offset=0;offset<frames;){
            // Latch continuous values at the input quantum boundary.
            // A callback arriving halfway through ksmps cannot rewrite
            // the already buffered quantum's continuous settings.
            if(!position_)for(unsigned j=0;j<controls_.size();++j)
                held_[j]=ramps_[j].current_after(block_/2); // ksmps midpoint
            const unsigned n=std::min(block_-position_,frames-offset);
            for(unsigned i=0;i<n;++i)for(unsigned c=0;c<channels;++c){
                auto index=(position_+i)*channels+c;
                float v=planes[c]?planes[c][offset+i]:0;
                spin_[index]=(std::isfinite(v)?std::clamp(v,-128.f,128.f):0)*scale_;
                if(planes[c])planes[c][offset+i]=output_[index];
            }
            if(ramping_){
                bool pending=false;
                for(unsigned j=0;j<controls_.size();++j){
                    ramps_[j].advance(n);pending|=ramps_[j].remaining()!=0;
                }
                ramping_=pending;
            }
            position_+=n;offset+=n;
            if(position_!=block_)continue;
            position_=0;
            for(unsigned j=0;j<controls_.size();++j)
                *zones_[j]=controls_[j].discrete?ramps_[j].current():held_[j];
            if(api_.csoundPerformKsmps(engine_)!=0){ended_=true;return;}
            for(unsigned j=0;j<block_*channels;++j){
                float v=float(spout_[j]/scale_);output_[j]=std::isfinite(v)?v:0;
            }
        }
    }
};
}
