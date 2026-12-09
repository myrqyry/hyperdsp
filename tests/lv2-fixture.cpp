#include <lv2/core/lv2.h>
#include <lv2/urid/urid.h>
#include <lv2/options/options.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/atom/atom.h>
#include <lv2/parameters/parameters.h>
#include <cstring>
#include <cmath>
#include <new>
#include <limits>
namespace {
struct Gain {
    float *gain=nullptr,*in=nullptr,*out=nullptr,*meter=nullptr,*fault=nullptr,*freewheel=nullptr,*scaled=nullptr,*mode=nullptr;
    float *cv=nullptr,*cv_out=nullptr,*sidechain=nullptr;
    bool sidechain_connected=false;
    double rate=0;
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
    switch(i){case 0:g.gain=p;break;case 1:g.in=p;break;case 2:g.out=p;break;case 3:g.meter=p;break;case 4:g.fault=p;break;case 5:g.freewheel=p;break;case 6:g.scaled=p;break;case 7:g.mode=p;break;case 8:g.cv=p;break;case 9:g.cv_out=p;break;case 10:g.sidechain=p;g.sidechain_connected=true;break;}
}
void run(LV2_Handle h,uint32_t n){
    auto& g=*static_cast<Gain*>(h);float peak=0;
    auto late=g.map->map(g.map->handle,"urn:fixture:late");
    bool valid=g.cv&&g.cv_out&&g.cv!=g.cv_out&&g.in!=g.out&&g.sidechain_connected&&!g.sidechain&&n>=1&&n<=256&&g.freewheel&&*g.freewheel==0&&late&&late!=g.known&&
        g.map->map(g.map->handle,"urn:fixture:known")==g.known&&
        g.unmap->unmap(g.unmap->handle,g.known)==g.stable&&
        !std::strcmp(g.unmap->unmap(g.unmap->handle,late),"urn:fixture:late")&&
        !g.unmap->unmap(g.unmap->handle,0);
    for(uint32_t j=0;j<n;++j){
        g.cv_out[j]=.9f;
        g.out[j]=(!valid||!g.scaled||!g.mode||*g.fault)?std::numeric_limits<float>::quiet_NaN():g.in[j]* *g.gain*(1+g.cv[j])*float(*g.scaled/(g.rate*.25))*(*g.mode==-1?.5f:*g.mode==2?2.f:1.f);
        peak=std::fmax(peak,std::abs(g.out[j]));
    }
    *g.meter=peak;
}
void dispose(LV2_Handle h){delete static_cast<Gain*>(h);}
const LV2_Descriptor descriptor{"urn:hyperdsp:lv2:gain",create,connect,nullptr,run,nullptr,dispose,nullptr};
}
extern "C" LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index){return index==0?&descriptor:nullptr;}
