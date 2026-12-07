#pragma once
#include "modulation.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/TubePreamp.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/PowerAmp.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/FenderToneStack.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/MarshallToneStack.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/MesaToneStack.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/VoxToneStack.hpp"
#include <array>
namespace hyperdsp {
struct AmpSettings {
    unsigned mode=1;
    float drive=6,bass=.5f,mid=.5f,treble=.5f,presence=.5f;
    float bias=0,plate=250,power_drive=0;
    float input_db=0,wet=1,output_db=-6;
};
class Amp {
    using Model=cvdsp::PowerAmp<float>::Model;
    struct Voice {
        cvdsp::TubePreamp<float> pre;
        cvdsp::PowerAmp<float> power;
        cvdsp::FenderToneStack<float> fender;
        cvdsp::MarshallToneStack<float> marshall;
        cvdsp::MesaToneStack<float> mesa;
        cvdsp::VoxToneStack<float> vox;
        MixModulator mix;
        LinearRamp power_gain;
        cvdsp::ToneStack<float>& tone(unsigned mode){
            switch(mode){case 1:return fender;case 2:return marshall;case 3:return mesa;default:return vox;}
        }
        void prepare(unsigned rate){
            pre.prepare(rate);power.prepare(rate);
            fender.prepare(rate);marshall.prepare(rate);mesa.prepare(rate);vox.prepare(rate);
        }
        void reset(){
            pre.reset();power.reset();fender.reset();marshall.reset();mesa.reset();vox.reset();
        }
    };
    std::array<Voice,8> voices_{};
    AmpSettings settings_{};
    unsigned rate_=48000,channels_=0;
    static unsigned style(unsigned m){return m<=4?m:m<=8?m-4:0;}
    static Model model(unsigned m){
        switch(m){case 1:case 11:return Model::SixL6;case 2:case 10:return Model::EL34;
        case 3:case 12:return Model::KT88;default:return Model::EL84;}
    }
    static bool has_pre(unsigned m){return (m>=1&&m<=4)||m==9;}
    static bool has_power(unsigned m){return (m>=1&&m<=4)||(m>=10&&m<=13);}
public:
    void reset(unsigned rate,unsigned channels,AmpSettings s){
        rate_=std::clamp(rate,8000u,192000u);channels_=std::min(channels,8u);
        for(unsigned c=0;c<channels_;++c)voices_[c].prepare(rate_);
        settings_.mode=99;set(s);
    }
    void set(AmpSettings s){
        s.mode=s.mode<=13?s.mode:0;
        auto norm=[](float v){return MixSettings::bounded(v,0,1,.5);};
        s.drive=MixSettings::bounded(s.drive,0,36,6);
        s.bass=norm(s.bass);s.mid=norm(s.mid);s.treble=norm(s.treble);s.presence=norm(s.presence);
        s.bias=MixSettings::bounded(s.bias,-.25,.25,0);s.plate=MixSettings::bounded(s.plate,50,500,250);
        s.power_drive=MixSettings::bounded(s.power_drive,-12,24,0);
        auto mix=MixSettings::from(s.wet,s.input_db,s.output_db);
        const bool changed=s.mode!=settings_.mode;
        for(unsigned c=0;c<channels_;++c){
            auto& v=voices_[c];
            if(has_pre(s.mode)){
                // Cascades vary by voicing; stage 9 is a standalone triode.
                unsigned stages=s.mode==2?2:s.mode==3?3:1;
                v.pre.setNumStages(stages);v.pre.setDrive(std::pow(10.f,s.drive/20.f));
                v.pre.setBias(s.bias);v.pre.setPlateVoltage(s.plate);
            }
            if(auto st=style(s.mode);st>=1&&st<=4){
                auto& t=v.tone(st);
                t.setBass(s.bass);t.setMid(s.mid);t.setTreble(s.treble);t.setPresence(s.presence);
            }
            if(has_power(s.mode)&&changed)v.power.setModel(model(s.mode));
            float pg=std::pow(10.f,s.power_drive/20.f);
            if(changed){v.reset();v.mix.reset(rate_,mix);v.power_gain.reset(pg);}
            else{v.mix.set(mix,{});v.power_gain.set(pg,std::max(1u,rate_/100));}
        }
        settings_=s;
    }
    void process(float** p,unsigned channels,unsigned frames){
        if(!settings_.mode||channels!=channels_||!p)return;
        auto m=settings_.mode;unsigned st=style(m);
        for(unsigned c=0;c<channels;++c)if(p[c]){
            auto& v=voices_[c];
            for(unsigned i=0;i<frames;++i){
                float dry=p[c][i];if(!std::isfinite(dry))dry=0;
                auto mix=v.mix.next();float x=mix.input(dry),y=x;
                if(has_pre(m))y=v.pre.process(y);
                if(st>=1&&st<=4)y=v.tone(st).process(y);
                float pg=v.power_gain.next();
                if(has_power(m))y=v.power.process(y*pg);
                p[c][i]=mix.output(dry,x,y);
            }
        }
    }
};
}
