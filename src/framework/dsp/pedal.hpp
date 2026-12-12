#pragma once
#include "modulation.hpp"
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
    MixModulator mix_;
    LinearRamp amount_,tone_,rate_hz_,expression_,bpm_;
    unsigned control_left_=0,control_pos_=0;
    void apply_controls(unsigned mode,float amount,float tone,float rate_hz,float expression){
        for(unsigned c=0;c<channels_;++c){
            auto& v=voices_[c];
            switch(mode){
            case 1:v.drive.setDrive(amount);v.drive.setTone(tone);break;
            case 2:v.distortion.setDistortion(amount);v.distortion.setTone(tone);break;
            case 3:v.fuzz.setFuzz(amount);v.fuzz.setTone(tone);break;
            case 4:v.metal.setGain(amount);v.metal.setFizzCutHz(1800+6200*tone);break;
            case 5:v.sustain.setSustain(amount);break;
            case 6:v.phaser.setDepth(amount);v.phaser.setFeedback(.8f*tone);v.phaser.setRateHz(rate_hz);break;
            case 7:case 8:v.wah.setDrive(amount);v.wah.setMaxQ(1+9*tone);v.wah.setExpression(expression);
                v.expression.setIdlePosition(expression);v.expression.setSensitivity(amount);break;
            }
        }
    }
    unsigned rate_=48000,channels_=0;
public:
    void reset(unsigned rate,unsigned channels,PedalSettings s){
        rate_=std::clamp(rate,8000u,192000u);channels_=std::min(channels,8u);
        for(unsigned c=0;c<channels_;++c)voices_[c].prepare(rate_);
        settings_.mode=~0u;set(s);
    }
    void set(PedalSettings s){
        auto norm=[](float v){return MixSettings::bounded(v,0,1,.5);};
        s.mode=s.mode<=8?s.mode:0;s.amount=norm(s.amount);s.tone=norm(s.tone);s.expression=norm(s.expression);
        s.rate_hz=MixSettings::bounded(s.rate_hz,.1,10,1);s.bpm=MixSettings::bounded(s.bpm,40,240,120);
        const auto mix=MixSettings::from(s.wet,s.input_db,s.output_db);
        if(s.mode!=settings_.mode){
            // Discrete mode changes retain their existing reset behavior.
            for(unsigned c=0;c<channels_;++c)voices_[c].reset();
            mix_.reset(rate_,mix);amount_.reset(s.amount);tone_.reset(s.tone);
            rate_hz_.reset(s.rate_hz);expression_.reset(s.expression);bpm_.reset(s.bpm);
            control_left_=control_pos_=0;
            apply_controls(s.mode,s.amount,s.tone,s.rate_hz,s.expression);
        }else{
            mix_.set(mix,{});
            if(s.amount!=settings_.amount||s.tone!=settings_.tone||
                s.rate_hz!=settings_.rate_hz||s.expression!=settings_.expression||s.bpm!=settings_.bpm){
                const auto ramp=rate_/100;
                amount_.set(s.amount,ramp);tone_.set(s.tone,ramp);
                rate_hz_.set(s.rate_hz,ramp);expression_.set(s.expression,ramp);bpm_.set(s.bpm,ramp);
                control_left_=ramp;
            }
        }
        settings_=s;
    }
    void process(float** data,unsigned channels,unsigned frames){
        if(!settings_.mode||channels!=channels_||!data)return;
        for(unsigned i=0;i<frames;++i){
            const auto mix=mix_.next();
            if(control_left_){
                const float amount=amount_.next(),tone=tone_.next(),hz=rate_hz_.next(),expression=expression_.next();
                bpm_.next();
                // Bound expensive coefficient setters to the control clock;
                // always land exactly on the final target, even mid-quantum.
                if(control_pos_==0||control_left_==1)apply_controls(settings_.mode,amount,tone,hz,expression);
                --control_left_;
            }
            control_pos_=(control_pos_+1)%16;
            for(unsigned c=0;c<channels;++c){
                if(!data[c])continue;
                auto& v=voices_[c];
                float dry=data[c][i];if(!std::isfinite(dry))dry=0;
                float x=mix.input(dry),y=x;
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
                        v.expression.updateFeatures(v.features.data(),v.pos,bpm_.current(),double(v.samples)*bpm_.current()/(60.*rate_));
                        v.pos=0;
                    }
                    v.wah.setExpression(v.expression.process());y=v.wah.processSample(x);break;
                }
                data[c][i]=mix.output(dry,x,y);
            }
        }
    }
};
}
