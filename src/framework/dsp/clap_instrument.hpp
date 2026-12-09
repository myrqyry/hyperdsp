#pragma once
#include "clap_engine.hpp"
#include "instrument.hpp"
#include <map>
#include <cstdint>
namespace hyperdsp {
inline constexpr unsigned clap_engine_id=1002;
using ClapPatch=std::map<uint32_t,double>;
}
#ifdef HYPERDSP_CLAP_ENGINE_AVAILABLE
namespace hyperdsp {
class ClapInstrument final:public Instrument {
    ClapEngine engine_;
    float gain_;
public:
    ClapInstrument(const std::string& identity,unsigned rate,float gain,const ClapPatch& patch={},const ClapState& state={},bool rawMidi=false):gain_(gain){
        auto sep=identity.find('\t');
        if(!identity.starts_with("clap:")||sep==std::string::npos||
           !engine_.open(identity.substr(5,sep-5),identity.substr(sep+1),rate,2,true,state,rawMidi))
            throw std::runtime_error("Cannot prepare mono/stereo CLAP instrument (requires zero latency and supported note port)");
        for(auto [id,value]:patch){
            int index=engine_.find("param_"+std::to_string(id));
            if(index<0||!engine_.valid(unsigned(index),value))
                throw std::runtime_error("Invalid CLAP instrument parameter "+std::to_string(id)+"; edit patch or rescan");
            engine_.set(unsigned(index),value);
        }
    }
    // Capture a fresh draft instrument, never the live song instance.
    ClapState snapshot(){
        std::array<float,1> left{},right{};
        if(!render(left.data(),right.data(),1))return {};
        return engine_.snapshot();
    }
    bool raw_midi()const{return engine_.raw_midi();}
    bool midi(MidiMessage m)override{return m.valid()&&engine_.note(m.status,m.data1,m.data2);}
    void panic()override{engine_.panic();}
    bool healthy()const override{return !engine_.failed();}
    bool render(float* left,float* right,unsigned frames)override{
        for(unsigned i=0;i<frames;){
            auto n=std::min(256u,frames-i);float* buffers[]{left+i,right+i};
            engine_.process(buffers,engine_.channels(),n);
            if(engine_.channels()==1)std::copy_n(left+i,n,right+i);
            for(unsigned j=i;j<i+n;++j){left[j]*=gain_;right[j]*=gain_;}
            i+=n;
        }
        return healthy();
    }
};
}
#endif
