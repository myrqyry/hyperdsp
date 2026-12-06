#pragma once
#include "instrument.hpp"
#include "sinc_history.hpp"
#include "ymfm_opn.h"
#include "ymfm_opm.h"
#include "ymfm_opl.h"
#include "ymfm_ssg.h"
#include "emu76489.h"
#include <type_traits>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>
namespace hyperdsp {
enum class ChipKind : unsigned {YM2612,YM2151,OPL3,YM3438,YMF276,YM2164,YM3526,YM3812,Y8950,YMF289B,YM2203,YM2608,YM2610,YM2610B,YMF288,YM2149,SN76489};
inline constexpr const char* chip_names[]={
    "YM2612 (Genesis FM)","YM2151 (Arcade FM)","YMF262 (OPL3)",
    "YM3438 (CMOS OPN2)","YMF276 (OPN2C)","YM2164 (OPP)",
    "YM3526 (OPL)","YM3812 (OPL2)","Y8950 (MSX-AUDIO FM)",
    "YMF289B (OPL3-L)","YM2203 (OPN FM)","YM2608 (OPNA FM)",
    "YM2610 (OPNB FM)","YM2610B (OPNB2 FM)","YMF288 (OPN3 FM)",
    "YM2149 (SSG / PSG)","SN76489 (PSG)"};
inline constexpr unsigned chip_count=std::size(chip_names);
inline constexpr bool chip_psg(ChipKind k){return k==ChipKind::YM2149||k==ChipKind::SN76489;}
inline constexpr bool chip_hardware_stereo(ChipKind k){
    return !chip_psg(k)&&k!=ChipKind::YM3526&&k!=ChipKind::YM3812&&k!=ChipKind::Y8950&&k!=ChipKind::YM2203;
}
class ChipInstrument final:public Instrument {
    // The host deliberately implements MIDI note control, not a complete
    // CPU bus, timer IRQ/CSM or external ROM/ADPCM subsystem.
    struct Interface:ymfm::ymfm_interface {};
    Interface intf_;
    enum class Layout{OPN,OPM,OPL,SSG,SN};
    Layout layout_=Layout::OPN;
    struct Core {
        virtual ~Core()=default;
        virtual void reset()=0;
        virtual void write(unsigned reg,unsigned val)=0;
        virtual std::array<float,2> tick()=0;
        virtual unsigned rate(unsigned clock)const=0;
    };
    template<class T,bool Mono=false> struct Yamaha final:Core{
        T chip;
        explicit Yamaha(Interface& i):chip(i){
            if constexpr(requires(T& c){c.set_fidelity(ymfm::OPN_FIDELITY_MIN);})
                chip.set_fidelity(ymfm::OPN_FIDELITY_MIN);
        }
        void reset()override{chip.reset();}
        void write(unsigned r,unsigned v)override{
            unsigned bank=(r>>8)*2;
            chip.write(bank,r&255);chip.write(bank+1,v&255);
        }
        std::array<float,2> tick()override{
            typename T::output_data o{};chip.generate(&o);
            if constexpr(Mono)return {o.data[0]/32768.f,o.data[0]/32768.f};
            else return {o.data[0]/32768.f,o.data[1]/32768.f};
        }
        unsigned rate(unsigned c)const override{return chip.sample_rate(c);}
    };
    struct Ssg final:Core{
        ymfm::ssg_engine chip;
        explicit Ssg(Interface& i):chip(i){}
        void reset()override{chip.reset();}
        void write(unsigned r,unsigned v)override{chip.write(r,v);}
        std::array<float,2> tick()override{ymfm::ssg_engine::output_data o{};chip.clock();chip.output(o);float v=(o.data[0]+o.data[1]+o.data[2])/49152.f;return {v,v};}
        unsigned rate(unsigned c)const override{return c/ymfm::ssg_engine::CLOCK_DIVIDER;}
    };
    struct Sn final:Core{
        std::unique_ptr<SNG,decltype(&SNG_delete)> chip{nullptr,SNG_delete};
        explicit Sn(unsigned clock){chip.reset(SNG_new(clock,clock/16));if(!chip)throw std::bad_alloc();SNG_set_quality(chip.get(),1);}
        void reset()override{SNG_reset(chip.get());SNG_set_quality(chip.get(),1);}
        void write(unsigned,unsigned v)override{SNG_writeIO(chip.get(),v);}
        std::array<float,2> tick()override{float v=SNG_calc(chip.get())/16384.f;return {v,v};}
        unsigned rate(unsigned c)const override{return c/16;}
    };
    std::unique_ptr<Core> core_;
    unsigned pitch_rate_=0, key_delay_=1, tone_count_=0;
    std::array<unsigned,18> physical_{};
    unsigned ssg_mixer_=0x3f;
    bool is_opn()const{return layout_==Layout::OPN;}
    bool is_opm()const{return layout_==Layout::OPM;}
    bool is_opl()const{return layout_==Layout::OPL;}
    bool is_psg()const{return chip_psg(kind_);}
    bool stereo()const{return chip_hardware_stereo(kind_);}
    template<class T,bool Mono=false> void make(Layout layout,unsigned clock,unsigned count,unsigned fm_divisor=0){
        layout_=layout;count_=count;core_=std::make_unique<Yamaha<T,Mono>>(intf_);
        native_rate_=core_->rate(clock);pitch_rate_=fm_divisor?clock/fm_divisor:native_rate_;
        key_delay_=std::max(1u,(native_rate_+pitch_rate_-1)/pitch_rate_);
    }
    struct Voice{int note=-1;unsigned channel=0,velocity=0,patch=0;bool held=false,sustained=false;unsigned pending=0;uint64_t age=0;};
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
    void write(unsigned reg,unsigned val){core_->write(reg,val&255);}
    unsigned reg_channel(unsigned v)const{
        unsigned p=physical_[v];return is_opn()?(p/3)*256+p%3:is_opl()?(p/9)*256+p%9:p;
    }
    unsigned opl_slot(unsigned v,unsigned op)const{unsigned p=physical_[v];return (p/9)*256+((p%9)/3)*8+p%3+op*3;}
    void psg_volume(unsigned v,bool on){
        auto& voice=voices_[v];const auto& c=channels_[voice.channel];
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.:0.;
        level*=std::array<double,4>{1.,.5,.8,.65}[voice.patch];
        if(layout_==Layout::SSG){
            unsigned vol=level>0?unsigned(std::clamp(std::lround(15+20*std::log10(level)/3),1l,15l)):0;
            write(8+v,vol);
            unsigned mask=(1u<<v)|(8u<<v);
            ssg_mixer_|=mask;
            if(on){
                bool noise=voice.channel==9||voice.patch>=2;
                bool tone=voice.channel!=9&&voice.patch!=3;
                if(tone)ssg_mixer_&=~(1u<<v);
                if(noise){ssg_mixer_&=~(8u<<v);write(6,voice.channel==9?1+voice.note%31:12);}
            }
            write(7,ssg_mixer_);
        }else{
            unsigned vol=level>0?unsigned(std::clamp(std::lround(-20*std::log10(level)/2),0l,14l)):15;
            write(0,0x90|(v<<5)|vol);
        }
    }
    void key(unsigned v,bool on){
        unsigned p=physical_[v];
        if(is_opn())write(0x28,(on?0xf0:0)|(p/3)*4|p%3);
        else if(is_opm())write(8,(on?0x78:0)|p);
        else if(is_psg())psg_volume(v,on);
        else frequency(v,on);
    }
    void frequency(unsigned v,bool on=true){
        auto& voice=voices_[v];auto& c=channels_[voice.channel];
        double note=voice.note+(int(c.bend)-8192)/4096.;
        double hz=440*std::exp2((note-69)/12);
        unsigned reg=reg_channel(v);
        if(is_psg()){
            if(layout_==Layout::SSG){unsigned n=unsigned(std::clamp(std::lround(native_rate_/(2*hz)),1l,4095l));write(v*2,n&255);write(v*2+1,n>>8);}
            else if(v<3){unsigned n=unsigned(std::clamp(std::lround(native_rate_/(2*hz)),1l,1023l));write(0,0x80|(v<<5)|(n&15));write(0,n>>4);}
            else write(0,0xe4|(voice.note%3));
            return;
        }
        if(is_opm()){
            // OPM's gapped semitone encoding begins at C#; 6-bit fraction.
            int step=std::clamp(int(std::lround((note-13)*64)),0,8*12*64-1);
            unsigned semitone=(step/64)%12,octave=step/(12*64);
            write(0x28+v,(octave<<4)|(semitone+semitone/3));write(0x30+v,(step%64)<<2);
        }else{
            unsigned maxnum=is_opn()?2047:1023,block=0;
            double f=hz*(is_opn()?2097152.:1048576.)/pitch_rate_;
            while(f>maxnum&&block<7){f*=.5;++block;}
            unsigned n=unsigned(std::clamp(std::lround(f),1l,long(maxnum)));
            if(is_opn()){write(0xa4+reg,(block<<3)|(n>>8));write(0xa0+reg,n&255);}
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
        if(is_psg()){psg_volume(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(is_opl()){
            write(0xc0+reg,((pan&2)?0x10:0)|((pan&1)?0x20:0)|(p==3?6:2)<<1|(p==0?1:0));
            for(unsigned op=0;op<2;++op){auto s=opl_slot(v,op);
                write(0x20+s,0x20|(op==0&&p==2?3:1));
                unsigned tl=op==0?(p==0?63:p==1?12:p==2?18:4):6+attenuation;
                write(0x40+s,std::min(tl,63u));write(0x60+s,p==2?0xf5:0xf0);
                write(0x80+s,p==2?0x88:0x08);write(0xe0+s,0);
            }
        }else{
            unsigned algorithm=p==0?7:p==3?4:0,feedback=p==3?5:0;
            if(is_opn()){write(0xb0+reg,algorithm|(feedback<<3));write(0xb4+reg,pan<<6);}
            else write(0x20+v,algorithm|(feedback<<3)|((pan&2)?0x40:0)|((pan&1)?0x80:0));
            for(unsigned op=0;op<4;++op){
                unsigned slot=is_opn()?reg+op*4:v+op*8;
                unsigned tl=p==0?(op==3?8+attenuation:127):op==3?8+attenuation:p==1?28+op*8:p==2?24+op*6:20+op*8;
                if(p==3&&op==1)tl=12+attenuation;
                unsigned multiple=p==2?(op==0?3:op==1?2:1):p==3&&op==0?2:1;
                if(is_opn()){write(0x30+slot,multiple);write(0x40+slot,std::min(tl,127u));write(0x50+slot,31);write(0x60+slot,p==2?10:0);write(0x70+slot,0);write(0x80+slot,p==2?0x8a:0x0a);}
                else{write(0x40+slot,multiple);write(0x60+slot,std::min(tl,127u));write(0x80+slot,31);write(0xa0+slot,p==2?10:0);write(0xc0+slot,0);write(0xe0+slot,p==2?0x8a:0x0a);}
            }
        }
    }
    void off(unsigned v){key(v,false);voices_[v].held=voices_[v].sustained=voices_[v].pending=false;}
    void note_on(unsigned ch,unsigned note,unsigned velocity){
        unsigned v=0;
        if(layout_==Layout::SN&&ch==9){v=3;goto chosen;}
        for(unsigned i=0;i<tone_count_;++i)if(voices_[i].note==int(note)&&voices_[i].channel==ch&&(voices_[i].held||voices_[i].sustained)){v=i;goto chosen;}
        for(unsigned i=0;i<tone_count_;++i)if(voices_[i].note<0){v=i;goto chosen;}
        for(unsigned i=1;i<tone_count_;++i){
            auto active=[](const Voice& x){return x.held||x.sustained;};
            if((active(voices_[v])&&!active(voices_[i]))||(active(voices_[v])==active(voices_[i])&&voices_[i].age<voices_[v].age))v=i;
        }
        chosen:
        if(voices_[v].note>=0)off(v);
        voices_[v]={int(note),ch,velocity,channels_[ch].patch,true,false,key_delay_,++age_};
        patch(v);frequency(v,false);key(v,false);
    }
    void tick(){
        auto output=core_->tick();float l=output[0],r=output[1];
        // OPN2 DAC discontinuity includes a DC offset at idle. Remove DC
        // at the analog-output boundary without changing chip registers.
        float in[]={l,r};
        for(unsigned c=0;c<2;++c){dc_[c]=in[c]-last_[c]+dc_coeff_*dc_[c];last_[c]=in[c];history_[c][uint64_t(native_)&511]=dc_[c];}
        ++native_;
        // The cores sample key state during their native clock. A note
        // replacement must clock the off state before asserting key-on.
        for(unsigned i=0;i<count_;++i)if(voices_[i].pending&&!--voices_[i].pending)key(i,true);
    }
public:
    ChipInstrument(ChipKind kind,unsigned rate,float gain,unsigned preset=0):kind_(kind),rate_(rate),initial_patch_(std::min(preset,3u)),gain_(gain){
        if(rate<8000||rate>96000||!std::isfinite(gain)||gain<0||gain>1)throw std::invalid_argument("Invalid chip rate or gain");
        for(unsigned i=0;i<physical_.size();++i)physical_[i]=i;
        switch(kind){
        case ChipKind::YM2612:make<ymfm::ym2612>(Layout::OPN,7670454,6);break;
        case ChipKind::YM2151:make<ymfm::ym2151>(Layout::OPM,3579545,8);break;
        case ChipKind::OPL3:make<ymfm::ymf262>(Layout::OPL,14318180,18);break;
        case ChipKind::YM3438:make<ymfm::ym3438>(Layout::OPN,7670454,6);break;
        case ChipKind::YMF276:make<ymfm::ymf276>(Layout::OPN,7670454,6);break;
        case ChipKind::YM2164:make<ymfm::ym2164>(Layout::OPM,3579545,8);break;
        case ChipKind::YM3526:make<ymfm::ym3526,true>(Layout::OPL,3579545,9);break;
        case ChipKind::YM3812:make<ymfm::ym3812,true>(Layout::OPL,3579545,9);break;
        case ChipKind::Y8950:make<ymfm::y8950,true>(Layout::OPL,3579545,9);break;
        case ChipKind::YMF289B:make<ymfm::ymf289b>(Layout::OPL,14318180,18);break;
        case ChipKind::YM2203:make<ymfm::ym2203,true>(Layout::OPN,4000000,3,72);break;
        case ChipKind::YM2608:make<ymfm::ym2608>(Layout::OPN,8000000,6,144);break;
        case ChipKind::YM2610:make<ymfm::ym2610>(Layout::OPN,8000000,4,144);physical_[0]=1;physical_[1]=2;physical_[2]=4;physical_[3]=5;break;
        case ChipKind::YM2610B:make<ymfm::ym2610b>(Layout::OPN,8000000,6,144);break;
        case ChipKind::YMF288:make<ymfm::ymf288>(Layout::OPN,8000000,6,144);break;
        case ChipKind::YM2149:layout_=Layout::SSG;core_=std::make_unique<Ssg>(intf_);native_rate_=pitch_rate_=core_->rate(2000000);count_=3;break;
        case ChipKind::SN76489:layout_=Layout::SN;core_=std::make_unique<Sn>(3579545);native_rate_=pitch_rate_=core_->rate(3579545);count_=4;break;
        default:throw std::invalid_argument("Unknown chip");
        }
        tone_count_=layout_==Layout::SN?3:count_;
        dc_coeff_=std::exp(-2*std::numbers::pi*10/native_rate_);
        sinc_.prepare(.94*std::min(1.,double(rate_)/native_rate_));
        for(auto& ch:channels_)ch.patch=initial_patch_;
        panic();
    }
    unsigned native_rate()const{return native_rate_;}
    unsigned polyphony()const{return count_;}
    void panic()override{
        core_->reset();
        if(kind_==ChipKind::OPL3||kind_==ChipKind::YMF289B)write(0x105,1);
        if(kind_==ChipKind::YM2608||kind_==ChipKind::YMF288)write(0x29,0x80);
        if(layout_==Layout::SSG){ssg_mixer_=0x3f;write(7,ssg_mixer_);}
        voices_={};for(auto& c:channels_)c.sustain=false;
        history_={};last_={};dc_={};
        // Prime DC removal to the reset DAC idle level.
        if(kind_==ChipKind::YM2612)last_=core_->tick();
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
