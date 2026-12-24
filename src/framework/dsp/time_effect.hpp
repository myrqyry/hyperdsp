#pragma once
#include "modulation_matrix.hpp"
#include "fractional_delay.hpp"
#include <array>
#include <vector>
#include <cmath>
#include <numbers>

namespace hyperdsp {
enum class TimeMode { Bypass, Echo, PingPong, Chorus, Flanger, Vibrato, Pitch, BeatRepeat };
inline constexpr const char* time_tempo_labels[]={"Manual milliseconds","Timeline · quarter note","Timeline · eighth note",
    "Timeline · sixteenth note","Timeline · dotted eighth","Timeline · quarter triplet","Timeline · half note"};
inline constexpr const char* time_retime_labels[]={"Automatic (sync crossfade)","Tape-style glide","Crossfade taps"};
struct TimeSettingsBase {
    TimeMode mode=TimeMode::Echo;
    float delay_ms=250,feedback=.35f,damping=0,depth_ms=2,rate_hz=.5f,stereo=1;
    float wet=.5f,input_db=0,output_db=0;
    float pitch=0,pitch_window_ms=40;
    float repeat_trigger=0,repeat_count=4,repeat_fade_ms=3;
    unsigned retime_mode=0; // automatic: tempo sync fades, manual sweeps
    unsigned tempo_division=0; // 0 manual, 1–6 note fractions
};
struct TimeSettings:TimeSettingsBase {
    std::array<RouteConfig,modulation_slots> routes{};
};
class TimeEffect {
    TimeSettings settings_{};
    FractionalDelay line_;
    MixModulator mixer_;
    ModulationMatrix matrix_;
    LinearRamp delay_,feedback_,depth_,speed_,damping_,stereo_,pitch_;
    DerivedScalarOf<double> pitch_ratio_;
    std::array<float,8> damp_state_{};
    unsigned rate_=48000,channels_=0,ramp_=480;
    double phase_=0;
    double pitch_next_phase_=0;
    unsigned pitch_span_=1920,pitch_next_span_=1920,pitch_target_span_=1920,pitch_fade_left_=0;
    bool any_route_=false;
    bool repeat_gate_=false;
    unsigned repeat_length_=0,repeat_position_=0,repeat_capture_=0,repeat_remaining_=0,repeat_fade_=0;
    float transport_bpm_=0;
    // One ring, two stationary read heads. A new request during a fade
    // replaces the pending destination, never either audible read head.
    float delay_target_=250,fade_from_=250,fade_to_=250;
    unsigned fade_left_=0;
    bool crossfade_policy()const{
        return !moving(settings_.mode)&&(settings_.mode==TimeMode::Echo||settings_.mode==TimeMode::PingPong)&&
            (settings_.retime_mode==2||(settings_.retime_mode==0&&settings_.tempo_division));
    }
    struct DelayTaps {float first,second,blend;};
    DelayTaps next_delay(){
        if(!fade_left_){
            if(crossfade_policy()){
                const float from=delay_.current();
                delay_.reset(from);
                if(from!=delay_target_){fade_from_=from;fade_to_=delay_target_;fade_left_=ramp_;}
            }else delay_.set(delay_target_,ramp_);
        }
        if(!fade_left_){float value=delay_.next();return {value,value,0};}
        const float u=float(ramp_-fade_left_+1)/float(ramp_);
        const float weight=u*u*(3-2*u);
        if(!--fade_left_)delay_.reset(fade_to_);
        return {fade_from_,fade_to_,weight};
    }
    static float delayTarget(const TimeSettings& s,float bpm){
        constexpr double beats[]={0,1,.5,.25,.75,2./3.,2};
        if((s.mode!=TimeMode::Echo&&s.mode!=TimeMode::PingPong&&s.mode!=TimeMode::BeatRepeat)||s.tempo_division==0||
           s.tempo_division>=std::size(beats)||!std::isfinite(bpm)||bpm<10||bpm>300)return s.delay_ms;
        const double delay=60000.*beats[s.tempo_division]/bpm;
        return delay>=.001&&delay<=2000?float(delay):s.delay_ms;
    }
    static float bound(double v,double lo,double hi,double fallback){return MixSettings::bounded(v,lo,hi,fallback);}
    static bool moving(TimeMode m){return m==TimeMode::Chorus||m==TimeMode::Flanger||m==TimeMode::Vibrato;}
    void configure(TimeSettings s,bool reset){
        if(unsigned(s.mode)>7)s.mode=TimeMode::Bypass;
        s.delay_ms=bound(s.delay_ms,.001,2000,250);
        if(moving(s.mode)){
            const float maximum=s.mode==TimeMode::Flanger?10.f:40.f;
            if(s.delay_ms>maximum)s.delay_ms=s.mode==TimeMode::Flanger?2.f:s.mode==TimeMode::Chorus?15.f:8.f;
        }
        s.feedback=bound(s.feedback,-.95,.95,.35);
        s.depth_ms=bound(s.depth_ms,0,30,2);s.rate_hz=bound(s.rate_hz,.05,10,.5);
        s.damping=bound(s.damping,0,.99,0);s.stereo=bound(s.stereo,0,1,1);
        s.pitch=bound(s.pitch,-24,24,0);
        s.pitch_window_ms=bound(s.pitch_window_ms,10,120,40);
        s.repeat_trigger=bound(s.repeat_trigger,0,1,0);s.repeat_count=bound(s.repeat_count,1,16,4);
        s.repeat_fade_ms=bound(s.repeat_fade_ms,0,20,3);
        pitch_target_span_=std::max(1u,unsigned(double(s.pitch_window_ms)*rate_/1000.));
        const bool topology=reset||s.mode!=settings_.mode;
        if(topology){line_.clear();damp_state_={};phase_=0;
            pitch_span_=pitch_next_span_=pitch_target_span_;
            pitch_next_phase_=0;pitch_fade_left_=0;
            repeat_gate_=false;repeat_length_=repeat_position_=repeat_capture_=repeat_remaining_=repeat_fade_=0;}
        if(s.retime_mode>=std::size(time_retime_labels))s.retime_mode=0;
        settings_=s;
        auto param=[&](LinearRamp& r,float v){if(topology)r.reset(v);else r.set(v,ramp_);};
        delay_target_=delayTarget(s,transport_bpm_);
        if(topology){delay_.reset(delay_target_);fade_left_=0;}
        param(feedback_,s.feedback);param(depth_,s.depth_ms);
        param(speed_,s.rate_hz);param(damping_,s.damping);param(stereo_,s.stereo);param(pitch_,s.pitch);
        auto mix=MixSettings::from(s.wet,s.input_db,s.output_db);
        if(reset)mixer_.reset(rate_,mix);else mixer_.set(mix,{});
        any_route_=false;
        constexpr float limits[]={2000,.95f,30,10,1,1};
        for(unsigned i=0;i<modulation_slots;++i){
            auto c=s.routes[i];
            if(c.destination<0||c.destination>=6)c.source=0;
            else c.amount=bound(c.amount,-limits[c.destination],limits[c.destination],0);
            matrix_.configure(i,rate_,c,reset);any_route_=any_route_||matrix_.active(i);
        }
    }
public:
    void reset(unsigned rate,unsigned channels,TimeSettings s){
        rate_=std::clamp(rate,8000u,192000u);channels_=std::clamp(channels,1u,8u);
        ramp_=std::max(1u,rate_/100);transport_bpm_=0;line_.prepare(rate_,channels_);configure(s,true);
    }
    void set(TimeSettings s){configure(s,false);}
    void set_transport_bpm(float bpm){
        bpm=std::isfinite(bpm)&&bpm>=10&&bpm<=300?bpm:0.f;
        if(bpm==transport_bpm_)return;
        transport_bpm_=bpm;
        delay_target_=delayTarget(settings_,transport_bpm_);
    }
    void external_values(const std::array<float,modulation_slots>& v){matrix_.external_values(v);}
    void process(float* const* p,unsigned count,unsigned frames){
        if(!p||!count||count!=channels_)return;
        const auto mode=settings_.mode;
        const bool modulated=moving(mode);
        for(unsigned i=0;i<frames;++i){
            auto mix=mixer_.next();
            auto taps=next_delay();
            float delay=taps.first,delay2=taps.second,fb=feedback_.next(),depth=depth_.next(),hz=speed_.next();
            const float damping=damping_.next(),width=stereo_.next(),pitch=pitch_.next();
            std::array<float,8> dry{},wet{},trimmed{};
            for(unsigned c=0;c<count;++c)if(p[c]&&std::isfinite(p[c][i]))dry[c]=p[c][i];
            float repeat_delay=delay_target_;
            if(any_route_){
                const auto f=matrix_.next(dry.data(),count);
                const float offset=f.sum(0);
                repeat_delay=bound(repeat_delay+offset,.001,2000,250);
                delay=bound(delay+offset,.001,2000,250);delay2=bound(delay2+offset,.001,2000,250);
                fb=bound(fb+f.sum(1),-.95,.95,0);
                depth=bound(depth+f.sum(2),0,30,2);hz=bound(hz+f.sum(3),.05,10,.5);
                mix.wet=std::clamp(mix.wet+f.sum(4),0.f,1.f);
                mix.output_gain*=std::max(0.f,1+f.sum(5));
            }
            if(mode==TimeMode::Bypass)continue;
            if(mode==TimeMode::BeatRepeat){
                const bool gate=settings_.repeat_trigger>=.5f;
                if(gate&&!repeat_gate_){
                    line_.clear();repeat_position_=0;
                    // Capture the next slice, then recirculate its samples
                    // exactly; length/count/fade are latched until retrigger.
                    repeat_length_=std::clamp(unsigned(std::lround(double(repeat_delay)*rate_/1000.)),1u,2*rate_);
                    repeat_capture_=repeat_length_;
                    repeat_remaining_=repeat_length_*unsigned(std::lround(settings_.repeat_count));
                    repeat_fade_=std::min(repeat_length_/2,unsigned(std::lround(double(settings_.repeat_fade_ms)*rate_/1000.)));
                }
                repeat_gate_=gate;
                const bool capture=repeat_capture_>0;
                const bool playback=!capture&&repeat_remaining_>0;
                float fade=1;
                if(playback&&repeat_fade_){
                    const unsigned edge=std::min(repeat_position_,repeat_length_-1-repeat_position_);
                    fade=std::min(1.f,float(edge)/repeat_fade_);
                }
                for(unsigned c=0;c<count;++c){
                    float in=mix.input(dry[c]);if(!std::isfinite(in))in=0;
                    if(capture)line_.write(c,std::clamp(in,-128.f,128.f));
                    float wet=in;
                    if(playback){
                        const float loop=line_.read(c,float(repeat_length_));
                        line_.write(c,loop);
                        wet=std::lerp(in,loop,fade);
                    }
                    if(p[c])p[c][i]=mix.output(dry[c],in,wet);
                }
                if(capture){line_.advance();--repeat_capture_;}
                if(playback){line_.advance();--repeat_remaining_;if(++repeat_position_==repeat_length_)repeat_position_=0;}
                continue;
            }
            if(mode==TimeMode::Pitch){
                // Two phase-offset read heads with complementary raised-cosine
                // windows. Each wraps when its own weight is zero. Delay
                // slope 1-r gives read speed r; shared phase preserves stereo.
                if(!pitch_fade_left_&&pitch_target_span_!=pitch_span_){
                    pitch_next_span_=pitch_target_span_;pitch_next_phase_=phase_;pitch_fade_left_=ramp_;
                }
                struct Heads {float a,b,w;};
                auto heads=[](double phase,unsigned span){
                    const double second=phase+.5-std::floor(phase+.5);
                    return Heads{float(1+span*phase),float(1+span*second),.5f-.5f*cosine_cycle(phase)};
                };
                const auto h=heads(phase_,pitch_span_);
                Heads h2{};float blend=0;
                if(pitch_fade_left_){
                    h2=heads(pitch_next_phase_,pitch_next_span_);
                    const float u=float(ramp_-pitch_fade_left_+1)/float(ramp_);
                    blend=u*u*(3-2*u);
                }
                const float active=std::min(1.f,std::abs(pitch)*4.f);
                for(unsigned c=0;c<count;++c){
                    float in=mix.input(dry[c]);if(!std::isfinite(in))in=0;
                    float shifted=std::lerp(line_.read(c,h.b),line_.read(c,h.a),h.w);
                    if(pitch_fade_left_)
                        shifted=std::lerp(shifted,std::lerp(line_.read(c,h2.b),line_.read(c,h2.a),h2.w),blend);
                    line_.write(c,std::clamp(in,-128.f,128.f));
                    if(p[c])p[c][i]=mix.output(dry[c],in,std::lerp(in,shifted,active));
                }
                line_.advance();
                const double step=1.-pitch_ratio_.get(pitch,[](float p){return std::exp2(double(p)/12.);});
                phase_+=step/pitch_span_;phase_-=std::floor(phase_);
                if(pitch_fade_left_){
                    pitch_next_phase_+=step/pitch_next_span_;pitch_next_phase_-=std::floor(pitch_next_phase_);
                    if(!--pitch_fade_left_){pitch_span_=pitch_next_span_;phase_=pitch_next_phase_;}
                }
                continue;
            }
            // Short-delay modes use an explicitly bounded center and excursion.
            if(modulated){
                const float maximum=mode==TimeMode::Flanger?10.f:40.f;
                delay=std::clamp(delay,.1f,maximum);
                depth=std::min(depth,std::min(delay-.02f,maximum-delay));
            }
            if(mode==TimeMode::Vibrato||mode==TimeMode::Chorus)fb=0;
            const float base=float(double(delay)*rate_/1000.0),excursion=float(double(depth)*rate_/1000.0);
            const float second_base=taps.blend>0?float(double(delay2)*rate_/1000.0):0.f;
            const float wave=modulated?sine_cycle(phase_):0;
            const float odd=modulated&&width!=0?sine_cycle(phase_+.5*width):wave;
            const float second=mode==TimeMode::Chorus?cosine_cycle(phase_):0;
            const float second_odd=mode==TimeMode::Chorus&&width!=0?cosine_cycle(phase_+.5*width):second;
            for(unsigned c=0;c<count;++c){
                trimmed[c]=mix.input(dry[c]);
                if(!std::isfinite(trimmed[c]))trimmed[c]=0;
                wet[c]=line_.read(c,base+excursion*(c%2?odd:wave));
                if(taps.blend>0)wet[c]=std::lerp(wet[c],line_.read(c,second_base),taps.blend);
                if(mode==TimeMode::Chorus)
                    wet[c]=.5f*(wet[c]+line_.read(c,base+excursion*(c%2?second_odd:second)));
                damp_state_[c]=(1-damping)*wet[c]+damping*damp_state_[c];
                if(std::abs(damp_state_[c])<1e-20f)damp_state_[c]=0;
            }
            for(unsigned c=0;c<count;++c){
                // Ping-pong crosses adjacent channel pairs; unpaired mono
                // remains an ordinary feedback delay.
                const unsigned partner=mode==TimeMode::PingPong&&(c^1u)<count?(c^1u):c;
                const float value=trimmed[c]+fb*damp_state_[partner];
                line_.write(c,std::isfinite(value)?std::clamp(value,-128.f,128.f):0.f);
                if(p[c])p[c][i]=mix.output(dry[c],trimmed[c],wet[c]);
            }
            line_.advance();
            if(modulated){phase_+=hz/double(rate_);phase_-=std::floor(phase_);}
        }
    }
};
}
