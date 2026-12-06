#pragma once
#include "instrument.hpp"
#include "sinc_history.hpp"
#include "ymfm_opn.h"
#include "ymfm_opm.h"
#include "ymfm_opl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>
namespace hyperdsp {
enum class ChipKind : unsigned {YM2612,YM2151,OPL3};
inline constexpr const char* chip_names[]={"YM2612 (Genesis FM)","YM2151 (Arcade FM)","YMF262 (OPL3)"};
class ChipInstrument final:public Instrument {
    // No timer IRQ/CSM or external DAC/ROM access in this MIDI adapter.
    struct Interface:ymfm::ymfm_interface {};
    Interface intf_;
    std::unique_ptr<ymfm::ym2612> opn_;
    std::unique_ptr<ymfm::ym2151> opm_;
    std::unique_ptr<ymfm::ymf262> opl_;
    struct Voice{int note=-1;unsigned channel=0,velocity=0,patch=0;bool held=false,sustained=false,pending=false;uint64_t age=0;};
    struct Channel{unsigned patch=0,volume=127,expression=127,pan=64,bend=8192;bool sustain=false;};
    std::array<Voice,18> voices_{};
    std::array<Channel,16> channels_{};
    ChipKind kind_;
    unsigned rate_,native_rate_=0,count_=0,initial_patch_;
    float gain_;
    uint64_t age_=0;
    int64_t host_=0,native_=0;
    RetroSinc<32> sinc_;
    std::array<std::array<float,512>,2> history_{};
    std::array<float,2> last_{},dc_{};
    float dc_coeff_;
    void write(unsigned reg,unsigned val){
        unsigned bank=(reg>>8)*2;
        if(opn_){opn_->write(bank,reg&255);opn_->write(bank+1,val&255);}
        else if(opm_){opm_->write(0,reg&255);opm_->write(1,val&255);}
        else{opl_->write(bank,reg&255);opl_->write(bank+1,val&255);}
    }
    unsigned reg_channel(unsigned v)const{return opn_?(v/3)*256+v%3:opl_?(v/9)*256+v%9:v;}
    unsigned opl_slot(unsigned v,unsigned op)const{return (v/9)*256+((v%9)/3)*8+v%3+op*3;}
    void key(unsigned v,bool on){
        if(opn_)write(0x28,(on?0xf0:0)|(v/3)*4|v%3);
        else if(opm_)write(8,(on?0x78:0)|v);
        else frequency(v,on);
    }
    void frequency(unsigned v,bool on=true){
        auto& voice=voices_[v];auto& c=channels_[voice.channel];
        double note=voice.note+(int(c.bend)-8192)/4096.;
        double hz=440*std::exp2((note-69)/12);
        unsigned reg=reg_channel(v);
        if(opm_){
            // OPM's gapped semitone encoding begins at C#; 6-bit fraction.
            int step=std::clamp(int(std::lround((note-13)*64)),0,8*12*64-1);
            unsigned semitone=(step/64)%12,octave=step/(12*64);
            write(0x28+v,(octave<<4)|(semitone+semitone/3));write(0x30+v,(step%64)<<2);
        }else{
            unsigned maxnum=opn_?2047:1023,block=0;
            double f=hz*(opn_?2097152.:1048576.)/native_rate_;
            while(f>maxnum&&block<7){f*=.5;++block;}
            unsigned n=unsigned(std::clamp(std::lround(f),1l,long(maxnum)));
            if(opn_){write(0xa4+reg,(block<<3)|(n>>8));write(0xa0+reg,n&255);}
            else{write(0xa0+reg,n&255);write(0xb0+reg,(on?32:0)|(block<<2)|(n>>8));}
        }
    }
    void patch(unsigned v){
        auto& voice=voices_[v];const auto& c=channels_[voice.channel];unsigned p=voice.patch;
        unsigned reg=reg_channel(v);
        double level=std::max(1e-6,voice.velocity/127.*c.volume/127.*c.expression/127.);
        unsigned attenuation=unsigned(std::clamp(std::lround(-20*std::log10(level)/.75),0l,127l));
        unsigned pan=c.pan<32?2:c.pan>95?1:3;
        // Original factory patches: sine, bass, bell, lead. Only register
        // programming, not waveform approximation or commercial preset data.
        if(opl_){
            write(0xc0+reg,((pan&2)?0x10:0)|((pan&1)?0x20:0)|(p==3?6:2)<<1|(p==0?1:0));
            for(unsigned op=0;op<2;++op){auto s=opl_slot(v,op);
                write(0x20+s,0x20|(op==0&&p==2?3:1));
                unsigned tl=op==0?(p==0?63:p==1?12:p==2?18:4):6+attenuation;
                write(0x40+s,std::min(tl,63u));write(0x60+s,p==2?0xf5:0xf0);
                write(0x80+s,p==2?0x88:0x08);write(0xe0+s,0);
            }
        }else{
            unsigned algorithm=p==0?7:p==3?4:0,feedback=p==3?5:0;
            if(opn_){write(0xb0+reg,algorithm|(feedback<<3));write(0xb4+reg,pan<<6);}
            else write(0x20+v,algorithm|(feedback<<3)|((pan&2)?0x40:0)|((pan&1)?0x80:0));
            for(unsigned op=0;op<4;++op){
                unsigned slot=opn_?reg+op*4:v+op*8;
                unsigned tl=p==0?(op==3?8+attenuation:127):op==3?8+attenuation:p==1?28+op*8:p==2?24+op*6:20+op*8;
                if(p==3&&op==1)tl=12+attenuation;
                unsigned multiple=p==2?(op==0?3:op==1?2:1):p==3&&op==0?2:1;
                if(opn_){write(0x30+slot,multiple);write(0x40+slot,std::min(tl,127u));write(0x50+slot,31);write(0x60+slot,p==2?10:0);write(0x70+slot,0);write(0x80+slot,p==2?0x8a:0x0a);}
                else{write(0x40+slot,multiple);write(0x60+slot,std::min(tl,127u));write(0x80+slot,31);write(0xa0+slot,p==2?10:0);write(0xc0+slot,0);write(0xe0+slot,p==2?0x8a:0x0a);}
            }
        }
    }
    void off(unsigned v){key(v,false);voices_[v].held=voices_[v].sustained=voices_[v].pending=false;}
    void note_on(unsigned ch,unsigned note,unsigned velocity){
        unsigned v=0;
        for(unsigned i=0;i<count_;++i)if(voices_[i].note==int(note)&&voices_[i].channel==ch&&(voices_[i].held||voices_[i].sustained)){v=i;goto chosen;}
        for(unsigned i=0;i<count_;++i)if(voices_[i].note<0){v=i;goto chosen;}
        for(unsigned i=1;i<count_;++i){
            auto active=[](const Voice& x){return x.held||x.sustained;};
            if((active(voices_[v])&&!active(voices_[i]))||(active(voices_[v])==active(voices_[i])&&voices_[i].age<voices_[v].age))v=i;
        }
        chosen:
        if(voices_[v].note>=0)off(v);
        voices_[v]={int(note),ch,velocity,channels_[ch].patch,true,false,true,++age_};
        patch(v);frequency(v,false);key(v,false);
    }
    void tick(){
        float l=0,r=0;
        if(opn_){ymfm::ym2612::output_data o;opn_->generate(&o);l=o.data[0]/32768.f;r=o.data[1]/32768.f;}
        else if(opm_){ymfm::ym2151::output_data o;opm_->generate(&o);l=o.data[0]/32768.f;r=o.data[1]/32768.f;}
        else{ymfm::ymf262::output_data o;opl_->generate(&o);l=o.data[0]/32768.f;r=o.data[1]/32768.f;}
        // OPN2 DAC discontinuity includes a DC offset at idle. Remove DC
        // at the analog-output boundary without changing chip registers.
        float in[]={l,r};
        for(unsigned c=0;c<2;++c){dc_[c]=in[c]-last_[c]+dc_coeff_*dc_[c];last_[c]=in[c];history_[c][uint64_t(native_)&511]=dc_[c];}
        ++native_;
        // The cores sample key state during their native clock. A note
        // replacement must clock the off state before asserting key-on.
        for(unsigned i=0;i<count_;++i)if(voices_[i].pending){voices_[i].pending=false;key(i,true);}
    }
public:
    ChipInstrument(ChipKind kind,unsigned rate,float gain,unsigned preset=0):kind_(kind),rate_(rate),initial_patch_(std::min(preset,3u)),gain_(gain){
        if(rate<8000||rate>96000||!std::isfinite(gain)||gain<0||gain>1)throw std::invalid_argument("Invalid chip rate or gain");
        switch(kind){
        case ChipKind::YM2612:opn_=std::make_unique<ymfm::ym2612>(intf_);native_rate_=opn_->sample_rate(7670454);count_=6;break;
        case ChipKind::YM2151:opm_=std::make_unique<ymfm::ym2151>(intf_);native_rate_=opm_->sample_rate(3579545);count_=8;break;
        case ChipKind::OPL3:opl_=std::make_unique<ymfm::ymf262>(intf_);native_rate_=opl_->sample_rate(14318180);count_=18;break;
        default:throw std::invalid_argument("Unknown chip");
        }
        dc_coeff_=std::exp(-2*std::numbers::pi*10/native_rate_);
        sinc_.prepare(.94*std::min(1.,double(rate_)/native_rate_));
        for(auto& ch:channels_)ch.patch=initial_patch_;
        panic();
    }
    unsigned native_rate()const{return native_rate_;}
    unsigned polyphony()const{return count_;}
    void panic()override{
        if(opn_)opn_->reset();else if(opm_)opm_->reset();else{opl_->reset();write(0x105,1);}
        voices_={};for(auto& c:channels_)c.sustain=false;
        history_={};last_={};dc_={};
        // Prime DC removal to the reset DAC idle level.
        if(opn_){ymfm::ym2612::output_data o;opn_->generate(&o);last_={o.data[0]/32768.f,o.data[1]/32768.f};}
    }
    bool midi(MidiMessage m)override{
        if(!m.valid())return false;
        unsigned ch=m.status&15;auto& c=channels_[ch];
        switch(m.status&0xf0){
        case 0x90:if(m.data2){note_on(ch,m.data1,m.data2);return true;}[[fallthrough]];
        case 0x80:
            for(unsigned i=0;i<count_;++i){auto& v=voices_[i];if(v.note==int(m.data1)&&v.channel==ch&&v.held){v.held=false;if(c.sustain)v.sustained=true;else off(i);}}return true;
        case 0xc0:c.patch=m.data1%4;return true;
        case 0xe0:c.bend=m.data1|(m.data2<<7);for(unsigned i=0;i<count_;++i)if(voices_[i].channel==ch&&(voices_[i].held||voices_[i].sustained))frequency(i,!voices_[i].pending);return true;
        case 0xb0:
            if(m.data1==64){c.sustain=m.data2>=64;if(!c.sustain)for(unsigned i=0;i<count_;++i)if(voices_[i].channel==ch&&voices_[i].sustained)off(i);return true;}
            if(m.data1==120||m.data1==123){for(unsigned i=0;i<count_;++i)if(voices_[i].note>=0&&voices_[i].channel==ch){off(i);if(m.data1==120){voices_[i].velocity=0;patch(i);}}return true;}
            if(m.data1==7)c.volume=m.data2;else if(m.data1==10)c.pan=m.data2;else if(m.data1==11)c.expression=m.data2;else return false;
            for(unsigned i=0;i<count_;++i)if(voices_[i].note>=0&&voices_[i].channel==ch)patch(i);return true;
        default:return false;
        }
    }
    bool render(float* l,float* r,unsigned n)override{
        if(!l||!r||!n||n>2048)return false;
        for(unsigned i=0;i<n;++i,++host_){
            auto num=host_*int64_t(native_rate_);
            while(native_<=num/rate_)tick();
            auto center=num-int64_t(32)*rate_;
            l[i]=std::clamp(sinc_.sample(history_[0],center,rate_)*gain_,-1.f,1.f);
            r[i]=std::clamp(sinc_.sample(history_[1],center,rate_)*gain_,-1.f,1.f);
        }
        return true;
    }
};
}
