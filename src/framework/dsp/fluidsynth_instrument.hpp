#pragma once
#include "platform/runtime_library.hpp"
#include "instrument.hpp"
#include <fluidsynth.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
namespace hyperdsp {
struct FluidRuntime {
    platform::RuntimeLibrary library{"fluidsynth",{
#ifdef _WIN32
        "libfluidsynth-3.dll","libfluidsynth.dll","fluidsynth.dll"
#elif defined(__APPLE__)
        "libfluidsynth.3.dylib","libfluidsynth.dylib"
#else
        "libfluidsynth.so.3"
#endif
    }};
    decltype(&::delete_fluid_settings) delete_fluid_settings=library.required<decltype(&::delete_fluid_settings)>("delete_fluid_settings");
    decltype(&::delete_fluid_synth) delete_fluid_synth=library.required<decltype(&::delete_fluid_synth)>("delete_fluid_synth");
    decltype(&::fluid_settings_setint) fluid_settings_setint=library.required<decltype(&::fluid_settings_setint)>("fluid_settings_setint");
    decltype(&::fluid_settings_setnum) fluid_settings_setnum=library.required<decltype(&::fluid_settings_setnum)>("fluid_settings_setnum");
    decltype(&::fluid_synth_all_sounds_off) fluid_synth_all_sounds_off=library.required<decltype(&::fluid_synth_all_sounds_off)>("fluid_synth_all_sounds_off");
    decltype(&::fluid_synth_cc) fluid_synth_cc=library.required<decltype(&::fluid_synth_cc)>("fluid_synth_cc");
    decltype(&::fluid_synth_channel_pressure) fluid_synth_channel_pressure=library.required<decltype(&::fluid_synth_channel_pressure)>("fluid_synth_channel_pressure");
    decltype(&::fluid_synth_key_pressure) fluid_synth_key_pressure=library.required<decltype(&::fluid_synth_key_pressure)>("fluid_synth_key_pressure");
    decltype(&::fluid_synth_noteoff) fluid_synth_noteoff=library.required<decltype(&::fluid_synth_noteoff)>("fluid_synth_noteoff");
    decltype(&::fluid_synth_noteon) fluid_synth_noteon=library.required<decltype(&::fluid_synth_noteon)>("fluid_synth_noteon");
    decltype(&::fluid_synth_pitch_bend) fluid_synth_pitch_bend=library.required<decltype(&::fluid_synth_pitch_bend)>("fluid_synth_pitch_bend");
    decltype(&::fluid_synth_program_change) fluid_synth_program_change=library.required<decltype(&::fluid_synth_program_change)>("fluid_synth_program_change");
    decltype(&::fluid_synth_sfload) fluid_synth_sfload=library.required<decltype(&::fluid_synth_sfload)>("fluid_synth_sfload");
    decltype(&::fluid_synth_write_float) fluid_synth_write_float=library.required<decltype(&::fluid_synth_write_float)>("fluid_synth_write_float");
    decltype(&::fluid_version) fluid_version=library.required<decltype(&::fluid_version)>("fluid_version");
    decltype(&::new_fluid_settings) new_fluid_settings=library.required<decltype(&::new_fluid_settings)>("new_fluid_settings");
    decltype(&::new_fluid_synth) new_fluid_synth=library.required<decltype(&::new_fluid_synth)>("new_fluid_synth");
    static FluidRuntime& get(){static FluidRuntime runtime;return runtime;}
};

class FluidInstrument final:public Instrument {
    using Settings=std::unique_ptr<fluid_settings_t,decltype(&delete_fluid_settings)>;
    using Synth=std::unique_ptr<fluid_synth_t,decltype(&delete_fluid_synth)>;
    FluidRuntime& api_=FluidRuntime::get();
    Settings settings_{nullptr,api_.delete_fluid_settings};
    Synth synth_{nullptr,api_.delete_fluid_synth};
public:
    FluidInstrument(const std::string& path,unsigned rate,float gain){
        if(rate<8000||rate>96000||!std::isfinite(gain)||gain<0||gain>1)throw std::invalid_argument("Invalid synth rate or gain");
        std::error_code ec;
        if(path.empty()||!std::filesystem::is_regular_file(path,ec)||ec)throw std::invalid_argument("Select a local SoundFont file");
        const auto bytes=std::filesystem::file_size(path,ec);
        if(ec||bytes==0||bytes>512ull*1024*1024)throw std::invalid_argument("SoundFont must be 1 byte–512 MiB");
        int major=0,minor=0,micro=0;api_.fluid_version(&major,&minor,&micro);
        if(major!=2)throw std::runtime_error("FluidSynth 2.x required");
        settings_.reset(api_.new_fluid_settings());
        if(!settings_)throw std::runtime_error("FluidSynth settings allocation failed");
        api_.fluid_settings_setnum(settings_.get(),"synth.sample-rate",rate);
        api_.fluid_settings_setnum(settings_.get(),"synth.gain",gain);
        api_.fluid_settings_setint(settings_.get(),"synth.polyphony",128);
        api_.fluid_settings_setint(settings_.get(),"synth.midi-channels",16);
        api_.fluid_settings_setint(settings_.get(),"synth.cpu-cores",1);
        api_.fluid_settings_setint(settings_.get(),"synth.threadsafe-api",0);
        synth_.reset(api_.new_fluid_synth(settings_.get()));
        if(!synth_||api_.fluid_synth_sfload(synth_.get(),path.c_str(),1)<0)throw std::runtime_error("SoundFont load failed");
    }
    bool midi(MidiMessage m)override{
        if(!m.valid())return false;
        auto* s=synth_.get();int c=m.status&15,a=m.data1,b=m.data2,ret=FLUID_FAILED;
        switch(m.status&0xf0){
            case 0x80:ret=api_.fluid_synth_noteoff(s,c,a);break;
            case 0x90:ret=b?api_.fluid_synth_noteon(s,c,a,b):api_.fluid_synth_noteoff(s,c,a);break;
            case 0xa0:ret=api_.fluid_synth_key_pressure(s,c,a,b);break;
            case 0xb0:ret=api_.fluid_synth_cc(s,c,a,b);break;
            case 0xc0:ret=api_.fluid_synth_program_change(s,c,a);break;
            case 0xd0:ret=api_.fluid_synth_channel_pressure(s,c,a);break;
            case 0xe0:ret=api_.fluid_synth_pitch_bend(s,c,a|(b<<7));break;
        }
        return ret==FLUID_OK;
    }
    bool render(float* l,float* r,unsigned n)override{
        return l&&r&&n&&n<=2048&&api_.fluid_synth_write_float(synth_.get(),int(n),l,0,1,r,0,1)==FLUID_OK;
    }
    void panic()override{
        for(int c=0;c<16;++c){api_.fluid_synth_cc(synth_.get(),c,64,0);api_.fluid_synth_all_sounds_off(synth_.get(),c);}
    }
};
}
