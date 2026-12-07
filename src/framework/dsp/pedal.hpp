#pragma once
#include "effect_mix.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/ClassicOverdriveDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/VintageHardDistortionDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/VintageFuzzDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/ChainsawMetalDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/SustainerDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/PhaserDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Guitar/Pedals/WahWahDSP.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Control/ExpressionEngine.hpp"
#include <array>
#include <cstdint>
namespace hyperdsp {
struct PedalSettings {
    unsigned mode=1;
    float amount=.5f,tone=.5f,rate_hz=1.f,expression=.5f,bpm=120.f;
    float input_db=0,wet=1,output_db=0;
};
class Pedal {
    struct Voice {
        cvdsp::guitar::pedals::ClassicOverdriveDSP<float> drive;
        cvdsp::guitar::pedals::VintageHardDistortionDSP<float> distortion;
        cvdsp::guitar::pedals::VintageFuzzDSP<float> fuzz;
        cvdsp::guitar::pedals::ChainsawMetalDSP<float> metal;
        cvdsp::guitar::pedals::SustainerDSP<float> sustain;
        cvdsp::guitar::pedals::PhaserDSP<float> phaser;
        cvdsp::guitar::pedals::WahWahDSP<float> wah;
        cvdsp::control::ExpressionEngine<float> expression;
        std::array<float,64> features{};
        unsigned pos=0;
        uint64_t samples=0;
        void prepare(unsigned rate){
            using OS=cvdsp::guitar::pedals::PedalOversamplingMode;
            drive.prepare(rate);distortion.prepare(rate);fuzz.prepare(rate);metal.prepare(rate);
            sustain.prepare(rate);phaser.prepare(rate);wah.prepare(rate);expression.prepare(rate);
            drive.setOversamplingMode(OS::Off);distortion.setOversamplingMode(OS::Off);
            fuzz.setOversamplingMode(OS::Off);metal.setOversamplingMode(OS::Off);
            drive.setMix(1);distortion.setMix(1);fuzz.setMix(1);fuzz.setBias(0);metal.setMix(1);
            sustain.setMix(1);phaser.setMix(1);wah.setMix(1);
            pos=0;samples=0;features.fill(0);
        }
        void reset(){
            drive.reset();distortion.reset();fuzz.reset();metal.reset();sustain.reset();
            phaser.reset();wah.reset();expression.reset();pos=0;samples=0;features.fill(0);
        }
    };
    std::array<Voice,8> voices_;
    PedalSettings settings_{};
    MixSettings mix_{};
    unsigned rate_=48000,channels_=0;
public:
    void reset(unsigned rate,unsigned channels,PedalSettings s){
        rate_=std::clamp(rate,8000u,192000u);channels_=std::min(channels,8u);
        for(unsigned c=0;c<channels_;++c)voices_[c].prepare(rate_);
        settings_.mode=0;set(s);
    }
    void set(PedalSettings s){
        auto norm=[](float v){return MixSettings::bounded(v,0,1,.5);};
        s.mode=s.mode<=8?s.mode:0;s.amount=norm(s.amount);s.tone=norm(s.tone);s.expression=norm(s.expression);
        s.rate_hz=MixSettings::bounded(s.rate_hz,.1,10,1);s.bpm=MixSettings::bounded(s.bpm,40,240,120);
        mix_=MixSettings::from(s.wet,s.input_db,s.output_db);
        for(unsigned c=0;c<channels_;++c){
            auto& v=voices_[c];if(s.mode!=settings_.mode)v.reset();
            switch(s.mode){
            case 1:v.drive.setDrive(s.amount);v.drive.setTone(s.tone);break;
            case 2:v.distortion.setDistortion(s.amount);v.distortion.setTone(s.tone);break;
            case 3:v.fuzz.setFuzz(s.amount);v.fuzz.setTone(s.tone);break;
            case 4:v.metal.setGain(s.amount);v.metal.setFizzCutHz(1800+6200*s.tone);break;
            case 5:v.sustain.setSustain(s.amount);break;
            case 6:v.phaser.setDepth(s.amount);v.phaser.setFeedback(.8f*s.tone);v.phaser.setRateHz(s.rate_hz);break;
            case 7:case 8:v.wah.setDrive(s.amount);v.wah.setMaxQ(1+9*s.tone);v.wah.setExpression(s.expression);
                v.expression.setIdlePosition(s.expression);v.expression.setSensitivity(s.amount);break;
            }
        }
        settings_=s;
    }
    void process(float** data,unsigned channels,unsigned frames){
        if(!settings_.mode||channels!=channels_||!data)return;
        for(unsigned c=0;c<channels;++c){
            if(!data[c])continue;
            auto& v=voices_[c];
            for(unsigned i=0;i<frames;++i){
                float dry=data[c][i];if(!std::isfinite(dry))dry=0;
                float x=mix_.input(dry),y=x;
                switch(settings_.mode){
                case 1:y=v.drive.processSample(x);break;
                case 2:y=v.distortion.processSample(x);break;
                case 3:y=v.fuzz.processSample(x);break;
                case 4:y=v.metal.processSample(x);break;
                case 5:y=v.sustain.processSample(x);break;
                case 6:y=v.phaser.processSample(x);break;
                case 7:y=v.wah.processSample(x);break;
                case 8:
                    v.features[v.pos++]=x;++v.samples;
                    if(v.pos==v.features.size()){
                        v.expression.updateFeatures(v.features.data(),v.pos,settings_.bpm,double(v.samples)*settings_.bpm/(60.*rate_));
                        v.pos=0;
                    }
                    v.wah.setExpression(v.expression.process());y=v.wah.processSample(x);break;
                }
                data[c][i]=mix_.output(dry,x,y);
            }
        }
    }
};
}
