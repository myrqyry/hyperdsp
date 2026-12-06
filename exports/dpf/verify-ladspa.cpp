#include <ladspa.h>
#include <dlfcn.h>
#include "framework/dsp/parameter_schema.hpp"
#include <array>
#include <vector>
#include <cmath>
#include <iostream>
int main(int argc,char** argv){
 if(argc!=2)return 2;
 void* lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!lib){std::cerr<<dlerror();return 2;}
 auto entry=reinterpret_cast<const LADSPA_Descriptor*(*)(unsigned long)>(dlsym(lib,"ladspa_descriptor"));
 if(!entry)return 2;const auto* d=entry(0);if(!d)return 2;
 auto instance=d->instantiate(d,48000);if(!instance)return 2;
 constexpr unsigned frames=256;std::array<float,frames> l{},r{},ol{},orr{},ref_l{},ref_r{};
 std::vector<float> params(d->PortCount);
 hyperdsp::TimeSettings settings;settings.delay_ms=1;settings.feedback=0;settings.wet=1;
 unsigned input=0,output=0,controls=0;
 for(unsigned p=0;p<d->PortCount;++p){
   auto kind=d->PortDescriptors[p];
   if(LADSPA_IS_PORT_AUDIO(kind)){
     float* b=nullptr;
     if(LADSPA_IS_PORT_INPUT(kind)){if(input>=2)return 2;b=input++?r.data():l.data();}
     else{if(output>=2)return 2;b=output++?orr.data():ol.data();}
     d->connect_port(instance,p,b);
   }else{
     if(controls<std::size(hyperdsp::time_parameters))params[p]=hyperdsp::time_parameters[controls].get(settings);
     else if(controls==std::size(hyperdsp::time_parameters))params[p]=1;
     else params[p]=0;
     ++controls;d->connect_port(instance,p,&params[p]);
   }
 }
 if(input!=2||output!=2||controls!=std::size(hyperdsp::time_parameters)+2)return 2;
 if(d->activate)d->activate(instance);
 hyperdsp::TimeEffect reference;reference.reset(48000,2,hyperdsp::TimeSettings{});reference.set(settings);
 double max_error=0,energy=0;
 for(unsigned block=0;block<8;++block){
   for(unsigned i=0;i<frames;++i){unsigned n=block*frames+i;l[i]=ref_l[i]=.3f*std::sin(n*.11f);r[i]=ref_r[i]=.2f*std::cos(n*.07f);}
   d->run(instance,frames);float* ptr[]={ref_l.data(),ref_r.data()};reference.process(ptr,2,frames);
   for(unsigned i=0;i<frames;++i){max_error=std::max({max_error,double(std::abs(ol[i]-ref_l[i])),double(std::abs(orr[i]-ref_r[i]))});energy+=ol[i]*ol[i]+orr[i]*orr[i];}
 }
 if(d->deactivate)d->deactivate(instance);d->cleanup(instance);dlclose(lib);
 std::cout<<"DPF_LADSPA max_error="<<max_error<<" energy="<<energy<<"\n";
 return max_error<1e-5&&energy>1?0:1;
}
