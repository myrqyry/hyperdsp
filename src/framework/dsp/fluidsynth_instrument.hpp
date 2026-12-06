#pragma once
#include "instrument.hpp"
#include <fluidsynth.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
namespace hyperdsp {
class FluidInstrument final:public Instrument {
    using Settings=std::unique_ptr<fluid_settings_t,decltype(&delete_fluid_settings)>;
    using Synth=std::unique_ptr<fluid_synth_t,decltype(&delete_fluid_synth)>;
    Settings settings_{nullptr,delete_fluid_settings};
    Synth synth_{nullptr,delete_fluid_synth};
public:
    FluidInstrument(const std::string& path,unsigned rate,float gain){
        if(rate<8000||rate>96000||!std::isfinite(gain)||gain<0||gain>1)throw std::invalid_argument("Invalid synth rate or gain");
        std::error_code ec;
        if(path.empty()||!std::filesystem::is_regular_file(path,ec)||ec)throw std::invalid_argument("Select a local SoundFont file");
        const auto bytes=std::filesystem::file_size(path,ec);
        if(ec||bytes==0||bytes>512ull*1024*1024)throw std::invalid_argument("SoundFont must be 1 byte–512 MiB");
        int major=0,minor=0,micro=0;fluid_version(&major,&minor,&micro);
        if(major!=2)throw std::runtime_error("FluidSynth 2.x required");
        settings_.reset(new_fluid_settings());
        if(!settings_)throw std::runtime_error("FluidSynth settings allocation failed");
        fluid_settings_setnum(settings_.get(),"synth.sample-rate",rate);
        fluid_settings_setnum(settings_.get(),"synth.gain",gain);
        fluid_settings_setint(settings_.get(),"synth.polyphony",128);
        fluid_settings_setint(settings_.get(),"synth.midi-channels",16);
        fluid_settings_setint(settings_.get(),"synth.cpu-cores",1);
        fluid_settings_setint(settings_.get(),"synth.threadsafe-api",0);
        synth_.reset(new_fluid_synth(settings_.get()));
        if(!synth_||fluid_synth_sfload(synth_.get(),path.c_str(),1)<0)throw std::runtime_error("SoundFont load failed");
    }
    bool midi(MidiMessage m)override{
        if(!m.valid())return false;
        auto* s=synth_.get();int c=m.status&15,a=m.data1,b=m.data2,ret=FLUID_FAILED;
        switch(m.status&0xf0){
            case 0x80:ret=fluid_synth_noteoff(s,c,a);break;
            case 0x90:ret=b?fluid_synth_noteon(s,c,a,b):fluid_synth_noteoff(s,c,a);break;
            case 0xa0:ret=fluid_synth_key_pressure(s,c,a,b);break;
            case 0xb0:ret=fluid_synth_cc(s,c,a,b);break;
            case 0xc0:ret=fluid_synth_program_change(s,c,a);break;
            case 0xd0:ret=fluid_synth_channel_pressure(s,c,a);break;
            case 0xe0:ret=fluid_synth_pitch_bend(s,c,a|(b<<7));break;
        }
        return ret==FLUID_OK;
    }
    bool render(float* l,float* r,unsigned n)override{
        return l&&r&&n&&n<=2048&&fluid_synth_write_float(synth_.get(),int(n),l,0,1,r,0,1)==FLUID_OK;
    }
    void panic()override{
        for(int c=0;c<16;++c){fluid_synth_cc(synth_.get(),c,64,0);fluid_synth_all_sounds_off(synth_.get(),c);}
    }
};
}
