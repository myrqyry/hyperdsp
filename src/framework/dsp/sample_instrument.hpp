#pragma once
#include "instrument.hpp"
#include "wav_audio.hpp"
#include "pad_stretch.hpp"
#include "platform/native_library.hpp"
namespace hyperdsp {
struct SampleSettings{
    int start=0,end=1000,root=60,tune=0;
    int attack=0,decay=0,sustain=100,release=0;
    bool pitched=false,reverse=false,loop=false,gated=false;
    int duration=100;
    bool operator==(const SampleSettings&)const=default;
};
inline bool valid_sample_settings(const SampleSettings& s){
    return s.duration>=50&&s.duration<=200&&s.start>=0&&s.end<=1000&&s.start<s.end&&s.root>=0&&s.root<=127&&
        s.tune>=-24&&s.tune<=24&&s.attack>=0&&s.attack<=2000&&s.decay>=0&&s.decay<=2000&&
        s.sustain>=0&&s.sustain<=100&&s.release>=0&&s.release<=2000&&(!s.loop||s.gated);
}
inline std::vector<std::vector<float>> load_sample_audio(const std::string& path,unsigned rate){
    auto file=platform::native_path(path);std::error_code ec;
    if(!std::filesystem::is_regular_file(file,ec))throw std::runtime_error("Sample file is missing or is not a regular file");
    return load_bounded_wav(file,rate,2,false,false,false);
}
// One voice per channel. Retrigger replaces the current hit. Original
// one-shot semantics are retained by the default settings.
class SampleInstrument final:public Instrument{
    std::vector<std::vector<float>> audio_;
    SampleSettings settings_;
    size_t first_=0,last_=0;
    double cursor_=0,increment_=1;
    float gain_,velocity_=0,envelope_=0,releaseLevel_=0;
    unsigned rate_,age_=0,releaseAge_=0;
    int note_=-1;
    bool releasing_=false;
    unsigned frames(int ms)const{return unsigned(uint64_t(rate_)*ms/1000);}
    float level(){
        if(releasing_){
            auto n=frames(settings_.release);
            if(!n||releaseAge_>=n){panic();return 0;}
            return releaseLevel_*(1-float(releaseAge_++)/n);
        }
        auto a=frames(settings_.attack),d=frames(settings_.decay);
        float sustain=settings_.sustain/100.f;
        float v=age_<a?float(age_)/a:age_-a<d?1-(1-sustain)*float(age_-a)/d:sustain;
        if(age_<a+d)++age_;
        return v;
    }
    float read(const std::vector<float>& x)const{
        auto i=std::min(size_t(cursor_),last_-1);
        auto j=i+1<last_?i+1:settings_.loop?first_:i;
        float frac=float(cursor_-i);
        return x[i]+(x[j]-x[i])*frac;
    }
public:
    SampleInstrument(const std::string& path,unsigned rate,float gain,SampleSettings settings={}):
        audio_(load_sample_audio(path,rate)),settings_(settings),gain_(gain),rate_(rate){
        if(!valid_sample_settings(settings_))throw std::invalid_argument("Invalid sample controls");
        auto size=audio_[0].size();
        first_=std::min(size-1,size*size_t(settings_.start)/1000);
        last_=std::clamp(size*size_t(settings_.end)/1000,first_+1,size);
        if(settings_.duration!=100){
            audio_=pad_stretch_pcm(audio_,rate_,first_,last_,unsigned(settings_.duration),16u*1024u*1024u);
            first_=0;last_=audio_.front().size();
        }
        panic();
    }
    bool midi(MidiMessage m)override{
        if(!m.valid())return false;
        unsigned type=m.status&0xf0;
        if(type==0x90&&m.data2){
            note_=int(m.data1);velocity_=float(m.data2)/127;
            increment_=std::exp2((settings_.tune+(settings_.pitched?note_-settings_.root:0))/12.);
            cursor_=settings_.reverse?double(last_-1):double(first_);
            age_=releaseAge_=0;envelope_=0;releasing_=false;
        }else if(settings_.gated&&(type==0x80||(type==0x90&&!m.data2))&&int(m.data1)==note_&&!releasing_){
            if(!settings_.release)panic();
            else{releasing_=true;releaseAge_=0;releaseLevel_=envelope_;}
        }else if(type==0xb0&&(m.data1==120||m.data1==123))panic();
        return true;
    }
    void panic()override{note_=-1;envelope_=0;releasing_=false;}
    bool render(float* l,float* r,unsigned n)override{
        for(unsigned i=0;i<n;++i){
            l[i]=r[i]=0;
            if(note_<0)continue;
            envelope_=level();if(note_<0)continue;
            float gain=gain_*velocity_*envelope_;
            l[i]=std::clamp(read(audio_[0])*gain,-1.f,1.f);
            r[i]=std::clamp(read(audio_.back())*gain,-1.f,1.f);
            cursor_+=settings_.reverse?-increment_:increment_;
            if(cursor_<double(first_)||cursor_>=double(last_)){
                if(settings_.loop){
                    const double span=double(last_-first_);
                    double offset=std::fmod(cursor_-first_,span);
                    cursor_=first_+(offset<0?offset+span:offset);
                }else panic();
            }
        }
        return true;
    }
};
}
