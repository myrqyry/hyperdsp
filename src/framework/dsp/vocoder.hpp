#pragma once
#include "native_filter.hpp"
#include "pitch_tracker.hpp"
#include <array>
#include <cstdint>

namespace hyperdsp {
// Classic channel vocoder: a speech analysis filter bank controls an
// independent excitation's synthesis filter bank, rather than pitch shifting.
struct VocoderSettings {
    unsigned pitch_mode=0,root=0,scale=0,note_mask=0xfff;
    float tuning=440,glide=20,correction=1;
    unsigned harmony_mode=0; // chromatic intervals or scale steps
    int harmony1_steps=-7,harmony2_steps=2;
    float harmony1_interval=-12,harmony2_interval=7;
    float harmony1_level=0,harmony2_level=0;
    float vibrato_rate=5,vibrato_depth=0;
    unsigned bands=16,carrier=0; // saw, pulse, triangle, noise
    float low=120,high=7500,width=1,shift=0,attack=5,release=80;
    float pitch=110,noise=.2f,sensitivity=4,wet=1,output_db=0;
    float consonants=0,consonant_threshold=.35f,consonant_attack=2,consonant_release=40;
};
struct VocoderConfig {
    static constexpr unsigned max_bands=32;
    VocoderSettings s;
    unsigned rate=48000;
    uint64_t revision=0;
    std::array<SvfCoefficients,max_bands> analysis{},synthesis{};
    float attack_step=0,release_step=0,output_gain=1,harmony1_ratio=.5f,harmony2_ratio=1.498307f;
    float consonant_lp=0,consonant_power=0,consonant_up=0,consonant_down=0;
    static VocoderConfig prepare(unsigned rate,VocoderSettings s){
        VocoderConfig c;c.rate=std::clamp(rate,8000u,192000u);
        auto bound=MixSettings::bounded;
        s.bands=std::clamp(s.bands,4u,max_bands);
        s.carrier=std::min(s.carrier,3u);
        s.pitch_mode=std::min(s.pitch_mode,2u);s.root=std::min(s.root,11u);s.scale=std::min(s.scale,5u);s.note_mask&=0xfff;
        s.tuning=bound(s.tuning,415,466,440);s.glide=bound(s.glide,0,200,20);s.correction=bound(s.correction,0,1,1);
        s.low=bound(s.low,60,1000,120);s.high=bound(s.high,1500,12000,7500);
        s.high=std::min(s.high,.40f*c.rate);
        s.width=bound(s.width,.5,2,1);s.shift=bound(s.shift,-12,12,0);
        s.attack=bound(s.attack,1,100,5);s.release=bound(s.release,5,1000,80);
        s.pitch=bound(s.pitch,40,400,110);s.noise=bound(s.noise,0,1,.2);
        s.sensitivity=bound(s.sensitivity,.1,16,4);s.wet=bound(s.wet,0,1,1);
        s.output_db=bound(s.output_db,-24,12,0);
        s.harmony_mode=std::min(s.harmony_mode,1u);
        s.harmony1_steps=std::clamp(s.harmony1_steps,-14,14);s.harmony2_steps=std::clamp(s.harmony2_steps,-14,14);
        s.harmony1_interval=bound(s.harmony1_interval,-24,24,-12);
        s.harmony2_interval=bound(s.harmony2_interval,-24,24,7);
        s.harmony1_level=bound(s.harmony1_level,0,1,0);s.harmony2_level=bound(s.harmony2_level,0,1,0);
        s.vibrato_rate=bound(s.vibrato_rate,.1,12,5);s.vibrato_depth=bound(s.vibrato_depth,0,200,0);
        c.harmony1_ratio=std::exp2(s.harmony1_interval/12);c.harmony2_ratio=std::exp2(s.harmony2_interval/12);
        s.consonants=bound(s.consonants,0,1,0);
        s.consonant_threshold=bound(s.consonant_threshold,.1,.8,.35);
        s.consonant_attack=bound(s.consonant_attack,1,30,2);
        s.consonant_release=bound(s.consonant_release,5,200,40);
        c.consonant_lp=float(-std::expm1(-2*std::numbers::pi*1500/c.rate));
        c.consonant_power=float(-std::expm1(-1000./(5*c.rate)));
        c.consonant_up=float(-std::expm1(-1000./(s.consonant_attack*c.rate)));
        c.consonant_down=float(-std::expm1(-1000./(s.consonant_release*c.rate)));
        c.s=s;
        const double ratio=std::pow(double(s.high)/s.low,1./(s.bands-1));
        const double q=std::clamp(1./((std::sqrt(ratio)-1/std::sqrt(ratio))*s.width),.5,20.);
        const double shift=std::exp2(s.shift/12.);
        for(unsigned j=0;j<s.bands;++j){
            const double f=s.low*std::pow(ratio,j);
            c.analysis[j]=SvfCoefficients::design(FilterMode::BandPass,c.rate,f,q,0);
            c.synthesis[j]=SvfCoefficients::design(FilterMode::BandPass,c.rate,std::clamp(f*shift,30.,.45*c.rate),q,0);
        }
        c.attack_step=float(-std::expm1(-1000./(s.attack*c.rate)));
        c.release_step=float(-std::expm1(-1000./(s.release*c.rate)));
        c.output_gain=std::pow(10.f,s.output_db/20);
        return c;
    }
};
class Vocoder {
    struct Band {SvfState analysis1,analysis2,synthesis1,synthesis2;float envelope=0;};
    std::array<std::array<Band,VocoderConfig::max_bands>,8> channel_{};
    struct Articulation {
        float low=0,low_energy=0,high_energy=0,mix=0;
        float step(float x,const VocoderConfig& c){
            low+=c.consonant_lp*(x-low);
            const float high=x-low;
            low_energy+=c.consonant_power*(low*low-low_energy);
            high_energy+=c.consonant_power*(high*high-high_energy);
            const float total=low_energy+high_energy;
            // Ignore silence and low-frequency periodic energy. This is a
            // spectral articulation heuristic, not a phoneme classifier.
            const float target=total>1e-7f?std::clamp((high_energy/total-c.s.consonant_threshold)/.30f,0.f,1.f):0;
            mix+=(target-mix)*(target>mix?c.consonant_up:c.consonant_down);
            if(mix<1e-20f)mix=0;
            if(total<1e-20f)low_energy=high_energy=0;
            if(std::abs(low)<1e-20f)low=0;
            return mix;
        }
    };
    std::array<Articulation,8> articulation_{};
    VocoderConfig config_{};
    bool ready_=false;
    double phase_=0,harmony1_phase_=0,harmony2_phase_=0,vibrato_phase_=0;
    uint32_t random_=0x12345678u;
    LinearRamp pitch_,noise_,sensitivity_,wet_,gain_,consonants_;
    float white_=0,consonant_mix_=0;
    LinearRamp harmony1_ratio_,harmony2_ratio_,harmony1_level_,harmony2_level_,vibrato_rate_,vibrato_depth_;
    PitchTracker tracker_;
    float pitch_target_=110;
    void harmony_targets(float base,unsigned ramp,bool initial=false){
        float r1=config_.harmony1_ratio,r2=config_.harmony2_ratio;
        const auto& s=config_.s;
        if(s.harmony_mode){
            const float anchor=nearest_note(base,s.root,s.scale,s.tuning,s.note_mask);
            if(anchor>0){
                r1=scale_step_note(anchor,s.root,s.scale,s.tuning,s.harmony1_steps,s.note_mask)/anchor;
                r2=scale_step_note(anchor,s.root,s.scale,s.tuning,s.harmony2_steps,s.note_mask)/anchor;
            }
        }
        if(initial){harmony1_ratio_.reset(r1);harmony2_ratio_.reset(r2);}
        else {harmony1_ratio_.set(r1,ramp);harmony2_ratio_.set(r2,ramp);}
    }
    static float blep(float p,float dt){
        if(p<dt){float t=p/dt;return t+t-t*t-1;}
        if(p>1-dt){float t=(p-1)/dt;return t*t+t+t+1;}
        return 0;
    }
    float oscillator(float hz,double& phase){
        hz=std::clamp(hz,1.f,.45f*config_.rate);
        const float p=float(phase),dt=hz/config_.rate;
        float wave=0;
        switch(config_.s.carrier){
        case 0:wave=2*p-1-blep(p,dt);break;
        case 1:wave=(p<.5f?1.f:-1.f)+blep(p,dt)-blep(p<.5f?p+.5f:p-.5f,dt);break;
        case 2:wave=1-4*std::abs(p-.5f);break;
        default:break;
        }
        phase+=double(hz)/config_.rate;
        if(phase>=1)phase-=1;
        return wave;
    }
    float excitation(float hz,float noise){
        const float depth=vibrato_depth_.next(),rate=vibrato_rate_.next();
        if(depth>0)hz*=std::exp2(float(std::sin(2*std::numbers::pi*vibrato_phase_))*depth/1200);
        vibrato_phase_+=double(rate)/config_.rate;
        if(vibrato_phase_>=1)vibrato_phase_-=1;
        float wave=oscillator(hz,phase_);
        const float r1=harmony1_ratio_.next(),r2=harmony2_ratio_.next();
        const float l1=harmony1_level_.next(),l2=harmony2_level_.next();
        if(l1>0)wave+=l1*oscillator(hz*r1,harmony1_phase_);
        if(l2>0)wave+=l2*oscillator(hz*r2,harmony2_phase_);
        if(l1>0||l2>0)wave/=1+l1+l2;
        random_^=random_<<13;random_^=random_>>17;random_^=random_<<5;
        white_=float(random_>>8)*(2.f/16777216.f)-1;
        return config_.s.carrier==3?white_:std::lerp(wave,white_,noise);
    }
public:
    float consonant_mix()const{return consonant_mix_;}
    struct PitchStatus {float detected=0,target=0,carrier=0,tuning=440;unsigned mode=0;bool pitched=true;};
    PitchStatus pitch_status()const{
        return {config_.s.pitch_mode?tracker_.hz():0.f,pitch_target_,pitch_.current(),config_.s.tuning,config_.s.pitch_mode,config_.s.carrier!=3};
    }
    void apply(const VocoderConfig& c){
        const auto& a=config_.s;const auto& b=c.s;
        const bool reset=!ready_||config_.rate!=c.rate||a.bands!=b.bands||a.low!=b.low||a.high!=b.high||a.width!=b.width||a.shift!=b.shift;
        if(reset)channel_={};
        if(!ready_||config_.rate!=c.rate)articulation_={};
        if(!ready_||config_.rate!=c.rate||a.pitch_mode!=b.pitch_mode)tracker_.reset(c.rate);
        const unsigned ramp=c.rate/100;
        auto update=[&](LinearRamp& r,float v){if(!ready_)r.reset(v);else r.set(v,ramp);};
        if(!ready_||!b.pitch_mode||a.pitch_mode!=b.pitch_mode){update(pitch_,b.pitch);pitch_target_=b.pitch;}
        update(consonants_,b.consonants);
        update(noise_,b.noise);update(sensitivity_,b.sensitivity);
        update(wet_,b.wet);update(gain_,c.output_gain);

        update(harmony1_level_,b.harmony1_level);update(harmony2_level_,b.harmony2_level);
        update(vibrato_rate_,b.vibrato_rate);update(vibrato_depth_,b.vibrato_depth);
        config_=c;harmony_targets(pitch_target_,ramp,!ready_);ready_=true;
    }
    void process(float* const* buffers,unsigned channels,unsigned frames){
        if(!ready_||!buffers||!channels||channels>channel_.size())return;
        for(unsigned i=0;i<frames;++i){
            if(config_.s.pitch_mode&&tracker_.push(buffers[0]?buffers[0][i]:0)){
                const auto& s=config_.s;
                const float detected=tracker_.hz();
                // Unvoiced frames hold the last note; no random note jumps.
                if(detected>0){
                    float target=detected;
                    if(s.pitch_mode==2){
                        const float snapped=nearest_note(detected,s.root,s.scale,s.tuning,s.note_mask);
                        target=detected*std::pow(snapped/detected,s.correction);
                    }
                    pitch_target_=target;
                    const unsigned glide=unsigned(s.glide*config_.rate/1000);
                    pitch_.set(target,glide);
                    if(s.harmony_mode)harmony_targets(target,glide);
                }
            }
            const float carrier=excitation(pitch_.next(),noise_.next());
            const float sensitivity=sensitivity_.next(),wet=wet_.next(),gain=gain_.next();
            const float strength=consonants_.next();consonant_mix_=0;
            for(unsigned ch=0;ch<channels;++ch)if(buffers[ch]){
                const float dry=std::isfinite(buffers[ch][i])?buffers[ch][i]:0;
                const float voice=std::clamp(dry,-8.f,8.f);
                const float mix=articulation_[ch].step(voice,config_)*strength;
                consonant_mix_=std::max(consonant_mix_,mix);
                const float channel_carrier=mix>0?std::lerp(carrier,white_,mix):carrier;
                float sum=0;
                for(unsigned j=0;j<config_.s.bands;++j){
                    auto& band=channel_[ch][j];
                    const auto& ac=config_.analysis[j];const auto& sc=config_.synthesis[j];
                    const float rect=std::abs(band.analysis2.run(band.analysis1.run(voice,ac),ac));
                    band.envelope+=(rect-band.envelope)*(rect>band.envelope?config_.attack_step:config_.release_step);
                    if(band.envelope<1e-20f)band.envelope=0;
                    const float synth=band.synthesis2.run(band.synthesis1.run(channel_carrier,sc),sc);
                    sum+=synth*std::min(4.f,band.envelope*sensitivity);
                }
                buffers[ch][i]=wet==0?dry:std::lerp(dry,sum*gain,wet);
            }
        }
    }
};
}
