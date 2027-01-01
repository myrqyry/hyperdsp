#pragma once
#include "instrument.hpp"
#include "../../../third_party/cvdsp/CV_DSP/Synthesis/Bass/BassFingerVoice.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
namespace hyperdsp {
// Separate stable ID namespace: expanding Chip Lab never changes this ID.
inline constexpr unsigned bass_engine_id=1000;
struct BassSettings {
    // Negative values inherit the selected recipe (including EQ, which
    // is encoded separately as normalized 0..1 -> -12..12 dB).
    float tone=-1,attack=-1,release=-1,velocity=-1,compression=-1,drive=-1;
    float bass=-1,mid=-1,treble=-1,noise=-1,humanize=-1;
    bool operator==(const BassSettings&)const=default;
};
struct BassPreset {const char* name;BassSettings settings;};
inline constexpr std::array<BassPreset,9> bass_presets{{
    {"Finger Bass",{.38f,3,120,.75f,.15f,0,.5f,.5f,.5f,.10f,.04f}},
    {"Round Sub",{.12f,7,180,.65f,.25f,0,.75f,.30f,.25f,0,.02f}},
    {"Pick Attack",{.9f,1,70,.95f,.2f,.12f,.48f,.7f,.75f,.65f,.10f}},
    {"Warm Motown",{.27f,4,150,.8f,.4f,.08f,.65f,.57f,.3f,.18f,.12f}},
    {"Driven Bass",{.65f,2,95,.8f,.45f,.65f,.55f,.68f,.60f,.12f,.05f}},
    {"Soft Fretless",{.32f,28,220,.85f,.12f,.02f,.58f,.52f,.35f,.05f,.20f}},
    {"Palm Mute Thump",{.16f,2.5f,38,.70f,.35f,.04f,.72f,.42f,.18f,.04f,.06f}},
    {"Slap Clank",{.96f,.5f,85,.98f,.30f,.28f,.70f,.22f,.88f,.80f,.08f}},
    {"Synth Sub Lock",{.06f,2,140,.15f,.80f,.05f,.85f,.30f,.10f,0,0}}
}};
struct BassField{const char* key;const char* label;float BassSettings::*member;float min,max,step;};
inline constexpr BassField bass_fields[]={
    {"bass_tone","Tone",&BassSettings::tone,0,1,.01f},
    {"bass_attack","Attack (ms)",&BassSettings::attack,.5f,40,.5f},
    {"bass_release","Release (ms)",&BassSettings::release,10,400,1},
    {"bass_velocity","Velocity sensitivity",&BassSettings::velocity,0,1,.01f},
    {"bass_compression","Compression",&BassSettings::compression,0,1,.01f},
    {"bass_drive","Drive",&BassSettings::drive,0,1,.01f},
    {"bass_low","Bass EQ (0–1)",&BassSettings::bass,0,1,.01f},
    {"bass_mid","Mid EQ (0–1)",&BassSettings::mid,0,1,.01f},
    {"bass_high","Treble EQ (0–1)",&BassSettings::treble,0,1,.01f},
    {"bass_noise","Finger noise",&BassSettings::noise,0,1,.01f},
    {"bass_humanize","Humanization",&BassSettings::humanize,0,1,.01f}
};
class BassInstrument final:public Instrument{
    using Voice=cvdsp::synthesis::bass::BassFingerVoice<float>;
    struct Channel{unsigned program=0,volume=127,expression=127,bend=8192;bool sustain=false;};
    struct Key{uint64_t age=0;unsigned velocity=0,program=0;bool held=false;};
    std::array<Channel,16> channels_{};
    std::array<std::array<Key,128>,16> keys_{};
    Voice voice_;
    BassSettings overrides_;
    float gain_;
    uint64_t age_=0;
    int current_ch_=-1,current_note_=-1,active_program_=-1;
    bool gate_=false;
    void patch(unsigned program){
        if(active_program_==int(program))return;
        auto s=bass_presets[program].settings;
        for(auto& f:bass_fields){
            auto v=overrides_.*f.member;
            if(std::isfinite(v)&&v>=0)s.*f.member=std::clamp(v,f.min,f.max);
        }
        voice_.setTone(s.tone);voice_.setAttackMs(s.attack);voice_.setReleaseMs(s.release);
        voice_.setVelocitySensitivity(s.velocity);voice_.setCompression(s.compression);voice_.setDrive(s.drive);
        voice_.setBassGainDb(24*s.bass-12);voice_.setMidGainDb(24*s.mid-12);voice_.setTrebleGainDb(24*s.treble-12);
        voice_.setFingerNoise(s.noise);voice_.setHumanize(s.humanize);
        active_program_=int(program);
    }
    void bend(){if(current_ch_>=0)voice_.setPitchBendSemitones(2.f*(int(channels_[current_ch_].bend)-8192)/8192.f);}
    void select(){
        uint64_t best=0;int ch=-1,note=-1;
        for(unsigned c=0;c<16;++c)for(unsigned n=0;n<128;++n)
            if(keys_[c][n].age>best){best=keys_[c][n].age;ch=int(c);note=int(n);}
        if(ch<0){if(gate_)voice_.noteOff();gate_=false;return;}
        if(gate_&&ch==current_ch_&&note==current_note_)return;
        auto& k=keys_[ch][note];bool legato=gate_;
        current_ch_=ch;current_note_=note;patch(k.program);
        voice_.noteOn(unsigned(note),k.velocity/127.f,legato);bend();gate_=true;
    }
public:
    BassInstrument(unsigned rate,float gain,unsigned program=0,BassSettings settings={}):overrides_(settings),gain_(gain){
        if(rate<8000||rate>192000||!std::isfinite(gain)||gain<0||gain>1)throw std::invalid_argument("Invalid bass rate or gain");
        for(auto& c:channels_)c.program=program%bass_presets.size();
        voice_.prepare(rate);patch(channels_[0].program);
    }
    void panic()override{keys_={};for(auto& c:channels_)c.sustain=false;voice_.reset();gate_=false;current_ch_=current_note_=-1;age_=0;}
    bool midi(MidiMessage m)override{
        if(!m.valid())return false;
        unsigned ch=m.status&15,n=m.data1;auto& c=channels_[ch];auto& k=keys_[ch][n];
        switch(m.status&0xf0){
        case 0x90:if(m.data2){
            k={++age_,m.data2,c.program,true};
            if(gate_&&current_ch_==int(ch)&&current_note_==int(n)){patch(k.program);voice_.noteOn(n,k.velocity/127.f,false);bend();}
            else select();
            return true;
        }[[fallthrough]];
        case 0x80:
            if(k.held){k.held=false;if(!c.sustain)k={};select();}return true;
        case 0xc0:c.program=n%bass_presets.size();return true;
        case 0xe0:c.bend=n|(m.data2<<7);if(current_ch_==int(ch))bend();return true;
        case 0xb0:
            switch(n){
            case 7:c.volume=m.data2;return true;
            case 11:c.expression=m.data2;return true;
            case 64:c.sustain=m.data2>=64;if(!c.sustain){for(auto& key:keys_[ch])if(!key.held)key={};select();}return true;
            case 120:case 123:
                keys_[ch]={};
                if(n==120&&current_ch_==int(ch)){voice_.reset();gate_=false;current_ch_=current_note_=-1;}
                select();return true;
            default:return false;
            }
        default:return false;
        }
    }
    bool render(float* l,float* r,unsigned n)override{
        if(!l||!r||!n||n>2048)return false;
        float gain=current_ch_>=0?gain_*channels_[current_ch_].volume*channels_[current_ch_].expression/(127.f*127):0;
        for(unsigned i=0;i<n;++i){float y=voice_.isActive()?voice_.processSample()*gain:0;l[i]=r[i]=std::isfinite(y)?std::clamp(y,-1.f,1.f):0;}
        return true;
    }
};
}
