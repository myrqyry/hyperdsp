#include "DistrhoPlugin.hpp"
#include "framework/dsp/parameter_schema.hpp"
#include <algorithm>
#include <array>
#include <cmath>
START_NAMESPACE_DISTRHO
class TimePlugin final:public Plugin {
    hyperdsp::TimeEffect effect_;
    hyperdsp::TimeSettings settings_{};
    bool changed_=true;
    static constexpr auto count=std::size(hyperdsp::time_parameters);
    static constexpr unsigned mode_index=count,tempo_index=count+1;
    void reset(double rate){
        effect_.reset(unsigned(std::clamp(rate,8000.,192000.)),2,settings_);changed_=false;
    }
public:
    TimePlugin():Plugin(count+2,0,0){reset(getSampleRate());}
protected:
    const char* getLabel()const override{return "hyperdsp_time";}
    const char* getDescription()const override{return "HyperDSP delay, modulation, pitch and beat-repeat engine";}
    const char* getMaker()const override{return "HyperDSP";}
    const char* getHomePage()const override{return "https://github.com/myrqyry/hyperdsp";}
    const char* getLicense()const override{return "GPL-2.0";}
    uint32_t getVersion()const override{return d_version(0,1,0);}
    void initParameter(uint32_t i,Parameter& p)override{
        p.hints=kParameterIsAutomatable;
        if(i==mode_index||i==tempo_index){
            p.hints|=kParameterIsInteger;
            p.name=i==mode_index?"Mode (0 bypass, 1 echo, 2 ping-pong, 3 chorus, 4 flanger, 5 vibrato, 6 pitch, 7 repeat)":"Tempo division (0 manual, 1 quarter, 2 eighth, 3 sixteenth, 4 dotted eighth, 5 triplet, 6 half)";
            p.symbol=i==mode_index?"mode":"tempo_division";
            p.ranges.min=0;p.ranges.max=i==mode_index?7:6;p.ranges.def=i==mode_index?1:0;return;
        }
        const auto& d=hyperdsp::time_parameters[i];
        p.name=d.name;p.symbol=d.key;p.unit=d.unit;
        p.ranges.min=float(d.min);p.ranges.max=float(d.max);p.ranges.def=d.get(hyperdsp::TimeSettings{});
        if(d.step==1&&std::string_view(d.key).starts_with("repeat_"))p.hints|=kParameterIsInteger;
    }
    float getParameterValue(uint32_t i)const override{
        if(i==mode_index)return float(settings_.mode);
        if(i==tempo_index)return float(settings_.tempo_division);
        return i<count?hyperdsp::time_parameters[i].get(settings_):0;
    }
    void setParameterValue(uint32_t i,float v)override{
        if(!std::isfinite(v))return;
        if(i==mode_index)settings_.mode=hyperdsp::TimeMode(unsigned(std::lround(std::clamp(v,0.f,7.f))));
        else if(i==tempo_index)settings_.tempo_division=unsigned(std::lround(std::clamp(v,0.f,6.f)));
        else if(i<count){const auto& d=hyperdsp::time_parameters[i];d.get(settings_)=std::clamp(v,float(d.min),float(d.max));}
        else return;
        changed_=true;
    }
    void activate()override{reset(getSampleRate());}
    void sampleRateChanged(double rate)override{reset(rate);}
    void run(const float** in,float** out,uint32_t frames)override{
        if(changed_){effect_.set(settings_);changed_=false;}
        const auto& position=getTimePosition();
        effect_.set_transport_bpm(position.bbt.valid?float(position.bbt.beatsPerMinute):0);
        // Separate host input/output buffers are supported, including in-place.
        for(unsigned c=0;c<2;++c)if(in[c]!=out[c])std::copy_n(in[c],frames,out[c]);
        effect_.process(out,2,frames);
    }
};
Plugin* createPlugin(){return new TimePlugin();}
END_NAMESPACE_DISTRHO
