#include <lv2/core/lv2.h>
#include <cmath>
#include <new>
#include <limits>
namespace {
struct Gain {float *gain=nullptr,*in=nullptr,*out=nullptr,*meter=nullptr,*fault=nullptr;};
LV2_Handle create(const LV2_Descriptor*,double,const char*,const LV2_Feature* const*){return new(std::nothrow) Gain;}
void connect(LV2_Handle h,uint32_t i,void* data){
    auto& g=*static_cast<Gain*>(h);auto* p=static_cast<float*>(data);
    switch(i){case 0:g.gain=p;break;case 1:g.in=p;break;case 2:g.out=p;break;case 3:g.meter=p;break;case 4:g.fault=p;break;}
}
void run(LV2_Handle h,uint32_t n){
    auto& g=*static_cast<Gain*>(h);float peak=0;
    for(uint32_t j=0;j<n;++j){
        g.out[j]=*g.fault?std::numeric_limits<float>::quiet_NaN():g.in[j]* *g.gain;
        peak=std::fmax(peak,std::abs(g.out[j]));
    }
    *g.meter=peak;
}
void dispose(LV2_Handle h){delete static_cast<Gain*>(h);}
const LV2_Descriptor descriptor{"urn:hyperdsp:lv2:gain",create,connect,nullptr,run,nullptr,dispose,nullptr};
}
extern "C" LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index){return index==0?&descriptor:nullptr;}
