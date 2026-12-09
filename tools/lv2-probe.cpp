// Separate-process LV2 metadata and bounded offline PCM qualification.
#include "framework/dsp/lv2_engine.hpp"
#include <jansson.h>
#include <cstdio>
#include <cstring>
#include <numbers>
using namespace hyperdsp;
using Json=std::unique_ptr<json_t,decltype(&json_decref)>;
static int fail(const std::string& reason){std::fprintf(stderr,"LV2: %s\n",reason.c_str());return 1;}
static int emit(json_t* obj){
    Json result(obj,json_decref);
    if(!result||json_dumpf(result.get(),stdout,JSON_COMPACT|JSON_ENSURE_ASCII))return fail("JSON serialization failed");
    std::puts("");return 0;
}
static json_t* controls(const lv2_live::Layout& layout){
    auto* params=json_array();
    for(auto& c:layout.controls){
        auto* p=json_pack("{s:s,s:s,s:f,s:f,s:f,s:b,s:b,s:b}",
            "key",c.key.c_str(),"name",c.name.c_str(),"min",double(c.lo),"max",double(c.hi),"default",double(c.initial),
            "stepped",c.stepped,"sample_scaled",c.sample_scaled,"cv",c.cv);
        if(!c.choices.empty()){
            auto* choices=json_array();
            for(auto& choice:c.choices)json_array_append_new(choices,json_pack("{s:f,s:s}","value",double(choice.value),"label",choice.label.c_str()));
            json_object_set_new(p,"choices",choices);
        }
        json_array_append_new(params,p);
    }
    return params;
}
int main(int argc,char** argv){
    try{
        if(argc<3)return fail("Usage: list BUNDLE | inspect BUNDLE URI | check BUNDLE URI [KEY VALUE]");
        const std::string cmd=argv[1],bundle=argv[2];
        if(cmd=="list"&&argc==3){
            lv2_live::Bundle b;if(!b.load(bundle))return fail("Invalid bundle");
            auto* plugins=b.api.world_get_all_plugins(b.world);auto* array=json_array();unsigned count=0;
            for(auto it=b.api.plugins_begin(plugins);!b.api.plugins_is_end(plugins,it);it=b.api.plugins_next(plugins,it)){
                auto* p=b.api.plugins_get(plugins,it);if(!b.owns(p))continue;
                if(++count>4096){json_decref(array);return fail("Too many plugin descriptors");}
                auto name=std::unique_ptr<LilvNode,decltype(b.api.node_free)>(b.api.plugin_get_name(p),b.api.node_free);
                auto* id=b.api.plugin_get_uri(p);if(!id||!name)continue;
                json_array_append_new(array,json_pack("{s:s,s:s}","id",b.api.node_as_string(id),"name",b.api.node_as_string(name.get())));
            }
            if(!json_array_size(array)){json_decref(array);return fail("No usable descriptors in bundle");}
            return emit(json_pack("{s:o}","plugins",array));
        }
        if(argc<4)return fail("Plugin URI required");
        const std::string id=argv[3];
        if(cmd=="inspect"&&argc==4){
            lv2_live::Bundle b;if(!b.load(bundle))return fail("Invalid bundle");
            lv2_live::Layout layout;std::string error;
            if(!lv2_live::inspect(b,b.get(id),layout,error))return fail(error);
            return emit(json_pack("{s:i,s:o,s:b,s:i,s:i,s:b,s:b}","channels",int(layout.in.size()),"parameters",controls(layout),"latency_known",0,"unconnected_ports",int(layout.unconnected.size()),"discarded_cv_outputs",int(layout.cv_out.size()),"reports_latency",layout.latency_port>=0,"state_interface",layout.state));
        }
        if(cmd=="check"&&(argc==4||argc==6)){
            unsigned width=0;
            {
                lv2_live::Bundle b;if(!b.load(bundle))return fail("Invalid bundle");
                lv2_live::Layout layout;std::string error;
                if(!lv2_live::inspect(b,b.get(id),layout,error))return fail(error);
                width=unsigned(layout.in.size());
            }
            unsigned channels=std::max(2u,width);
            Lv2Engine e;std::string error;
            if(!e.open(bundle,id,48000,channels,error))return fail(error);
            if(argc==6){
                size_t pos=0;double v=std::stod(argv[5],&pos);auto i=e.find(argv[4]);
                if(pos!=std::strlen(argv[5])||i<0||!e.valid(unsigned(i),v))return fail("Invalid parameter override");
                e.set(unsigned(i),v);
            }
            if(!e.prepare_latency(error))return fail(error);
            std::array<std::array<float,256>,8> audio{};std::array<float*,8> p{};
            for(unsigned c=0;c<channels;++c)p[c]=audio[c].data();
            double dry=0,wet=0;
            for(unsigned block=0;block<64;++block){
                for(unsigned c=0;c<channels;++c)for(unsigned j=0;j<256;++j){
                    float x=float(.125*std::sin(2*std::numbers::pi*997*(block*256+j)/48000)/(c+1));
                    audio[c][j]=x;dry+=double(x)*x;
                }
                e.process(p.data(),channels,256);
                if(e.failed())return fail("LV2 processing fault or changed latency");
                for(unsigned c=0;c<channels;++c)for(float v:audio[c])wet+=double(v)*v;
            }
            return emit(json_pack("{s:i,s:i,s:f,s:f,s:b,s:i}","channels",channels,"frames",16384,
                "input_rms",std::sqrt(dry/(16384*channels)),"output_rms",std::sqrt(wet/(16384*channels)),"latency_known",e.latency_known(),"latency_samples",int(e.latency())));
        }
        return fail("Invalid command");
    }catch(const std::exception& e){return fail(e.what());}
}
