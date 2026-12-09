#pragma once
#include "clap_engine.hpp"
#include "instrument.hpp"
#ifdef __linux__
namespace hyperdsp {
class ClapInstrument final:public Instrument {
    ClapEngine engine_;
    float gain_;
public:
    ClapInstrument(const std::string& identity,unsigned rate,float gain):gain_(gain){
        auto sep=identity.find('\t');
        if(!identity.starts_with("clap:")||sep==std::string::npos||
           !engine_.open(identity.substr(5,sep-5),identity.substr(sep+1),rate,2,true))
            throw std::runtime_error("Cannot prepare mono/stereo CLAP instrument (requires zero latency and supported note port)");
    }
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
