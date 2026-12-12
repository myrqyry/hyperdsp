#pragma once
#include "reactive_source.hpp"
#include "formula_curve.hpp"
#include <array>
namespace hyperdsp {
inline constexpr unsigned modulation_slots=4;
inline constexpr int music_source_first=13,music_source_last=20;
struct RouteConfig {
    int source=0,destination=-1,shape=0;
    double hz=1,amount=0,attack=10,release=100,sensitivity=0;
    FormulaCurve curve{};
    bool operator==(const RouteConfig&)const=default;
};
struct ModulationFrame {
    struct Entry {int destination=-1;float value=0;};
    std::array<Entry,modulation_slots> entries{};
    float sum(int destination)const{
        float total=0;
        if(destination>=0)for(const auto& e:entries)if(e.destination==destination)total+=e.value;
        return total;
    }
};
// Sparse, fixed-capacity routing. Destination units and bounds are owned by
// the backend; this engine never allocates or calls host APIs in next().
class ModulationMatrix {
    struct Slot {
        ReactiveSource signal;
        LinearRamp amount,external;
        int source=0,destination=-1;
        unsigned ramp=480,attack=480,release=480;
        FormulaCurve curve{};
        double phase=0,phase_step=0;
        unsigned formula_rate=48000;
    };
    std::array<Slot,modulation_slots> slots_{};
public:
    void configure(unsigned i,unsigned rate,RouteConfig c,bool reset=false){
        if(i>=slots_.size())return;
        auto& s=slots_[i];
        if(c.source<1||c.source>music_source_last||c.destination<0)c.source=0;
        const bool custom=c.source==1&&c.shape==formula_wave_shape;
        if(custom&&!c.curve.valid)c.source=0;
        if(reset)s=Slot{};
        const bool changed=s.source!=c.source||s.destination!=c.destination;
        s.source=c.source;s.destination=c.destination;
        const bool use_curve=custom&&c.source==1;
        const unsigned bounded_rate=std::clamp(rate,8000u,192000u);
        if(!s.curve.valid||!use_curve||s.formula_rate!=bounded_rate)s.phase=0;
        s.formula_rate=bounded_rate;
        s.phase_step=MixSettings::bounded(c.hz,.05,20,1)/double(bounded_rate);
        s.curve=use_curve?c.curve:FormulaCurve{};
        s.signal.configure(rate,c.source>=6||use_curve?0:c.source,c.shape,c.hz,c.attack,c.release,c.sensitivity);
        s.ramp=std::max(1u,rate/100);
        s.attack=std::max(1u,unsigned(bounded_rate*MixSettings::bounded(c.attack,1,200,10)/1000.));
        s.release=std::max(1u,unsigned(bounded_rate*MixSettings::bounded(c.release,10,2000,100)/1000.));
        if(reset||changed)s.external.reset(0);
        const float amount=c.source?MixSettings::bounded(c.amount,-10000,10000,0):0;
        if(reset)s.amount.reset(amount);
        else {
            if(changed)s.amount.reset(0);
            s.amount.set(amount,std::max(1u,rate/100));
        }
    }
    bool active(unsigned i)const{return i<slots_.size()&&slots_[i].source!=0;}
    int destination(unsigned i)const{return active(i)?slots_[i].destination:-1;}
    void external_values(const std::array<float,modulation_slots>& values){
        for(unsigned i=0;i<slots_.size();++i){
            auto& s=slots_[i];if(s.source<6)continue;
            const auto value=MixSettings::bounded(values[i],0,1,0);
            const auto samples=s.source>=11?(value>s.external.current()?s.attack:s.release):s.ramp;
            s.external.set(value,samples);
        }
    }
    ModulationFrame next(const float* samples,unsigned channels){
        ModulationFrame frame;
        for(unsigned i=0;i<slots_.size();++i){
            auto& s=slots_[i];
            if(s.source){
                float value;
                if(s.curve.valid){
                    value=s.curve.sample(s.phase);
                    s.phase+=s.phase_step;
                    if(s.phase>=1.)s.phase-=1.;
                }else value=s.source>=6?s.external.next():s.signal.next(samples,channels);
                frame.entries[i]={s.destination,value*s.amount.next()};
            }
        }
        return frame;
    }
};
}
