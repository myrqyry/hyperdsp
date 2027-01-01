#include <lv2/core/lv2.h>
#include <lv2/urid/urid.h>
#include <lv2/options/options.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/atom/atom.h>
#include <lv2/state/state.h>
#include <lv2/parameters/parameters.h>
#include <cstring>
#include <cmath>
#include <new>
#include <limits>
#include <array>
namespace {
struct Gain {
    float *gain=nullptr,*in=nullptr,*out=nullptr,*meter=nullptr,*fault=nullptr,*freewheel=nullptr,*scaled=nullptr,*mode=nullptr;
    float *cv=nullptr,*cv_out=nullptr,*sidechain=nullptr,*latch=nullptr;
    bool sidechain_connected=false;
    double rate=0;
    float hidden=1;
    const LV2_URID_Map* map=nullptr;
    const LV2_URID_Unmap* unmap=nullptr;
    LV2_URID known=0;
    const char* stable=nullptr;
};
LV2_Handle create(const LV2_Descriptor*,double rate,const char*,const LV2_Feature* const* features){
    if(!features)return nullptr;
    const LV2_URID_Map* map=nullptr;const LV2_URID_Unmap* unmap=nullptr;
    const LV2_Options_Option* opts=nullptr;bool bounded=false,separate=false;
    for(auto f=features;*f;++f){
        if(!std::strcmp((*f)->URI,LV2_URID__map))map=static_cast<const LV2_URID_Map*>((*f)->data);
        else if(!std::strcmp((*f)->URI,LV2_URID__unmap))unmap=static_cast<const LV2_URID_Unmap*>((*f)->data);
        else if(!std::strcmp((*f)->URI,LV2_OPTIONS__options))opts=static_cast<const LV2_Options_Option*>((*f)->data);
        else if(!std::strcmp((*f)->URI,LV2_CORE__inPlaceBroken))separate=true;
        else if(!std::strcmp((*f)->URI,LV2_BUF_SIZE__boundedBlockLength))bounded=true;
        else if(!std::strcmp((*f)->URI,LV2_BUF_SIZE__fixedBlockLength)||!std::strcmp((*f)->URI,LV2_BUF_SIZE__powerOf2BlockLength))return nullptr;
    }
    if(!map||!unmap||!opts||!bounded||!separate)return nullptr;
    auto id=[&](const char* uri){return map->map(map->handle,uri);};
    auto integer=id(LV2_ATOM__Int),real=id(LV2_ATOM__Float);
    auto min=id(LV2_BUF_SIZE__minBlockLength),max=id(LV2_BUF_SIZE__maxBlockLength),nom=id(LV2_BUF_SIZE__nominalBlockLength),sr=id(LV2_PARAMETERS__sampleRate);
    bool minOk=false,maxOk=false,nomOk=false,rateOk=false;
    for(auto o=opts;o->key;++o){
        if(o->context!=LV2_OPTIONS_INSTANCE||!o->value)return nullptr;
        if(o->type==integer&&o->size==sizeof(int32_t)){
            int32_t v=*static_cast<const int32_t*>(o->value);
            if(o->key==min)minOk=v==1;
            if(o->key==max)maxOk=v==256;
            if(o->key==nom)nomOk=v==256;
        }
        if(o->key==sr&&o->type==real&&o->size==sizeof(float))rateOk=*static_cast<const float*>(o->value)==rate;
    }
    if(!minOk||!maxOk||!nomOk||!rateOk)return nullptr;
    auto* g=new(std::nothrow) Gain;
    if(!g)return nullptr;
    g->rate=rate;g->map=map;g->unmap=unmap;g->known=id("urn:fixture:known");
    g->stable=unmap->unmap(unmap->handle,g->known);
    if(!g->known||!g->stable||std::strcmp(g->stable,"urn:fixture:known")){delete g;return nullptr;}
    return g;
}
void connect(LV2_Handle h,uint32_t i,void* data){
    auto& g=*static_cast<Gain*>(h);auto* p=static_cast<float*>(data);
    switch(i){case 0:g.gain=p;break;case 1:g.in=p;break;case 2:g.out=p;break;case 3:g.meter=p;break;case 4:g.fault=p;break;case 5:g.freewheel=p;break;case 6:g.scaled=p;break;case 7:g.mode=p;break;case 8:g.cv=p;break;case 9:g.cv_out=p;break;case 10:g.sidechain=p;g.sidechain_connected=true;break;case 11:g.latch=p;break;}
}
void run(LV2_Handle h,uint32_t n){
    auto& g=*static_cast<Gain*>(h);float peak=0;
    auto late=g.map->map(g.map->handle,"urn:fixture:late");
    bool valid=g.cv&&g.cv_out&&g.cv!=g.cv_out&&g.in!=g.out&&g.sidechain_connected&&!g.sidechain&&n>=1&&n<=256&&g.freewheel&&*g.freewheel==0&&late&&late!=g.known&&
        g.map->map(g.map->handle,"urn:fixture:known")==g.known&&
        g.unmap->unmap(g.unmap->handle,g.known)==g.stable&&
        !std::strcmp(g.unmap->unmap(g.unmap->handle,late),"urn:fixture:late")&&
        !g.unmap->unmap(g.unmap->handle,0);
    if(n&&g.latch&&*g.latch>0)g.hidden=*g.latch;
    for(uint32_t j=0;j<n;++j){
        g.cv_out[j]=.9f;
        g.out[j]=(!valid||!g.scaled||!g.mode||*g.fault)?std::numeric_limits<float>::quiet_NaN():g.in[j]* *g.gain*g.hidden*(1+g.cv[j])*float(*g.scaled/(g.rate*.25))*(*g.mode==-1?.5f:*g.mode==2?2.f:1.f);
        peak=std::fmax(peak,std::abs(g.out[j]));
    }
    *g.meter=peak;
}
void dispose(LV2_Handle h){delete static_cast<Gain*>(h);}
LV2_State_Status save(LV2_Handle h,LV2_State_Store_Function store,LV2_State_Handle data,uint32_t,const LV2_Feature* const*){
    auto& g=*static_cast<Gain*>(h);
    auto key=g.map->map(g.map->handle,"urn:fixture:hidden");
    auto type=g.map->map(g.map->handle,LV2_ATOM__Float);
    float value=g.hidden;
    if(g.hidden==2){
        const char path[]="/fixture/path";
        return store(data,key,path,sizeof(path),g.map->map(g.map->handle,LV2_ATOM__Path),LV2_STATE_IS_POD);
    }
    return store(data,key,&value,sizeof(value),type,LV2_STATE_IS_POD|LV2_STATE_IS_PORTABLE);
}
LV2_State_Status restore(LV2_Handle h,LV2_State_Retrieve_Function retrieve,LV2_State_Handle data,uint32_t,const LV2_Feature* const*){
    auto& g=*static_cast<Gain*>(h);
    // Map an unrelated URI first to prove persistence does not depend on numeric URIDs.
    g.map->map(g.map->handle,"urn:fixture:restore-first");
    size_t size=0;uint32_t type=0,flags=0;
    auto* value=retrieve(data,g.map->map(g.map->handle,"urn:fixture:hidden"),&size,&type,&flags);
    if(!value||size!=sizeof(float)||type!=g.map->map(g.map->handle,LV2_ATOM__Float))return LV2_STATE_ERR_BAD_TYPE;
    std::memcpy(&g.hidden,value,sizeof(float));
    return g.hidden>=0&&g.hidden<=2?LV2_STATE_SUCCESS:LV2_STATE_ERR_BAD_TYPE;
}
const LV2_State_Interface state_interface{save,restore};
const void* extension(const char* uri){return !std::strcmp(uri,LV2_STATE__interface)?&state_interface:nullptr;}
const LV2_Descriptor descriptor{"urn:hyperdsp:lv2:gain",create,connect,nullptr,run,nullptr,dispose,extension};
struct Delay {
    float *in=nullptr,*out=nullptr,*delay=nullptr,*latency=nullptr,*drift=nullptr;
    std::array<float,16385> history{};unsigned cursor=0;
};
LV2_Handle delay_create(const LV2_Descriptor*,double,const char*,const LV2_Feature* const*){return new(std::nothrow) Delay;}
void delay_connect(LV2_Handle h,uint32_t i,void* data){
    auto& d=*static_cast<Delay*>(h);auto* p=static_cast<float*>(data);
    switch(i){case 0:d.in=p;break;case 1:d.out=p;break;case 2:d.delay=p;break;case 3:d.latency=p;break;case 4:d.drift=p;break;}
}
void delay_run(LV2_Handle h,uint32_t n){
    auto& d=*static_cast<Delay*>(h);
    unsigned samples=unsigned(*d.delay);
    *d.latency=float(samples)+(n&&*d.drift>.5f?1.f:0.f);
    for(unsigned j=0;j<n;++j){
        d.history[d.cursor]=d.in[j];
        d.out[j]=d.history[(d.cursor+d.history.size()-samples)%d.history.size()];
        d.cursor=(d.cursor+1)%d.history.size();
    }
}
void delay_dispose(LV2_Handle h){delete static_cast<Delay*>(h);}
const LV2_Descriptor delay_descriptor{"urn:hyperdsp:lv2:delay",delay_create,delay_connect,nullptr,delay_run,nullptr,delay_dispose,nullptr};
}
extern "C" LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index){return index==0?&descriptor:index==1?&delay_descriptor:nullptr;}
