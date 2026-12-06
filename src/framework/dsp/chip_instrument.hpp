#pragma once
#include "instrument.hpp"
#include "sinc_history.hpp"
#include "ymfm_opn.h"
#include "ymfm_opm.h"
#include "ymfm_opl.h"
#include "ymfm_opz.h"
#include "ymfm_ssg.h"
#include "emu76489.h"
#include "emu2212.h"
#include "sid.h"
#include "../../../third_party/stella-tia/AudioChannel.hxx"
#include "../../../third_party/gme-chip/Nes_Apu.h"
#include "../../../third_party/gme-chip/Gb_Apu.h"
#include "../../../third_party/gme-chip/Hes_Apu.h"
#include "../../../third_party/gme-chip/Nes_Vrc6_Apu.h"
#include "../../../third_party/gme-chip/Sap_Apu.h"
#include "../../../third_party/gme-chip/Nes_Namco_Apu.h"
#include "../../../third_party/gme-chip/Nes_Fme7_Apu.h"
#include <type_traits>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <mutex>
#include <stdexcept>
namespace hyperdsp {
enum class ChipKind : unsigned {YM2612,YM2151,OPL3,YM3438,YMF276,YM2164,YM3526,YM3812,Y8950,YMF289B,YM2203,YM2608,YM2610,YM2610B,YMF288,YM2149,SN76489,NES,GameBoy,PCEngine,SID6581,SID8580,SID6581NTSC,SID8580NTSC,SCC,SCCPlus,YM2413,YM2423,YMF281,VRC7,YM2414,VRC6,POKEY,Namco163,Sunsoft5B,TIA};
inline constexpr const char* chip_names[]={
    "YM2612 (Genesis FM)","YM2151 (Arcade FM)","YMF262 (OPL3)",
    "YM3438 (CMOS OPN2)","YMF276 (OPN2C)","YM2164 (OPP)",
    "YM3526 (OPL)","YM3812 (OPL2)","Y8950 (MSX-AUDIO FM)",
    "YMF289B (OPL3-L)","YM2203 (OPN FM)","YM2608 (OPNA FM)",
    "YM2610 (OPNB FM)","YM2610B (OPNB2 FM)","YMF288 (OPN3 FM)",
    "YM2149 (SSG / PSG)","SN76489 (PSG)","NES (2A03 APU)","Game Boy (DMG APU)","PC Engine (HuC6280 PSG)",
    "SID 6581 (PAL)","SID 8580 (PAL)","SID 6581 (NTSC)","SID 8580 (NTSC)","Konami SCC","Konami SCC+",
    "YM2413 (OPLL)","YM2423 (OPLL)","YMF281 (OPLL)","Konami VRC7 (DS1001)","YM2414 (OPZ)","Konami VRC6","Atari POKEY","Namco 163","Sunsoft 5B (tone)","Atari TIA (NTSC)"};
inline constexpr unsigned chip_count=std::size(chip_names);
inline constexpr bool chip_psg(ChipKind k){return k==ChipKind::YM2149||k==ChipKind::SN76489||k==ChipKind::NES||k==ChipKind::GameBoy||k==ChipKind::PCEngine;}
inline constexpr bool chip_sid(ChipKind k){return k>=ChipKind::SID6581&&k<=ChipKind::SID8580NTSC;}
inline constexpr bool chip_scc(ChipKind k){return k==ChipKind::SCC||k==ChipKind::SCCPlus;}
inline constexpr bool chip_opll(ChipKind k){return k>=ChipKind::YM2413&&k<=ChipKind::VRC7;}
inline constexpr bool chip_expansion(ChipKind k){return k==ChipKind::VRC6||k==ChipKind::POKEY||k==ChipKind::Namco163||k==ChipKind::Sunsoft5B||k==ChipKind::TIA;}
inline constexpr bool chip_hardware_stereo(ChipKind k){
    return k==ChipKind::GameBoy||k==ChipKind::PCEngine||(!chip_psg(k)&&!chip_sid(k)&&!chip_scc(k)&&!chip_opll(k)&&!chip_expansion(k)&&k!=ChipKind::YM2414&&k!=ChipKind::YM3526&&k!=ChipKind::YM3812&&k!=ChipKind::Y8950&&k!=ChipKind::YM2203);
}
class ChipInstrument final:public Instrument {
    // The host deliberately implements MIDI note control, not a complete
    // CPU bus, timer IRQ/CSM or external ROM/ADPCM subsystem.
    struct Interface:ymfm::ymfm_interface {};
    Interface intf_;
    enum class Layout{OPN,OPM,OPL,SSG,SN,NES,GB,HES,SID,SCC,OPLL,OPZ,VRC6,POKEY,N163,FME7,TIA};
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
    // GME advances real chip clocks and emits band-limited audio through
    // Blip_Buffer. Its 48 kHz intermediate is not the chip clock.
    template<class T,unsigned Clock> struct Console final:Core{
        Blip_Buffer center,left,right;
        T chip;
        explicit Console(){
            for(auto* b:{&center,&left,&right}){
                if(auto e=b->set_sample_rate(48000,50))throw std::runtime_error(e);
                b->clock_rate(Clock);
            }
            chip.volume(1.0);
            reset();
        }
        void reset()override{
            chip.reset();
            if constexpr(std::is_same_v<T,Nes_Apu>)chip.output(&center);
            else if constexpr(std::is_same_v<T,Gb_Apu>)chip.output(&center,&left,&right);
            else for(unsigned i=0;i<T::osc_count;++i)chip.osc_output(i,&center,&left,&right);
            center.clear();left.clear();right.clear();
        }
        void write(unsigned r,unsigned v)override{
            if constexpr(std::is_same_v<T,Hes_Apu>)chip.write_data(0,r,v);
            else chip.write_register(0,r,v);
        }
        std::array<float,2> tick()override{
            auto clocks=center.count_clocks(1);
            chip.end_frame(clocks);
            center.end_frame(clocks);left.end_frame(clocks);right.end_frame(clocks);
            short c=0,l=0,r=0;center.read_samples(&c,1);left.read_samples(&l,1);right.read_samples(&r,1);
            return {(int(c)+l)/32768.f,(int(c)+r)/32768.f};
        }
        unsigned rate(unsigned)const override{return 48000;}
    };
    // reSID uses its own cycle-accurate oscillator/envelope/filter and
    // bandlimited native-clock resampler. The worker owns all writes.
    struct Sid final:Core{
        static std::unique_ptr<reSID::SID> create(){
            // Upstream lazily initializes shared lookup tables.
            static std::mutex gate;std::lock_guard lock(gate);
            return std::make_unique<reSID::SID>();
        }
        std::unique_ptr<reSID::SID> chip=create();
        unsigned clock;
        Sid(bool newer,unsigned hz):clock(hz){
            chip->set_chip_model(newer?reSID::MOS8580:reSID::MOS6581);
            reset();
        }
        void reset()override{
            chip->reset();
            chip->write_state(reSID::SID::State{});
            if(!chip->set_sampling_parameters(clock,reSID::SAMPLE_RESAMPLE,48000))
                throw std::runtime_error("SID resampling setup failed");
        }
        void write(unsigned r,unsigned v)override{chip->write(r,v);}
        std::array<float,2> tick()override{
            reSID::cycle_count cycles=64;
            short sample=0;
            chip->clock(cycles,&sample,1);
            float v=sample/32768.f;return {v,v};
        }
        unsigned rate(unsigned)const override{return 48000;}
    };
    struct Scc final:Core{
        std::unique_ptr<::SCC,decltype(&SCC_delete)> chip{nullptr,SCC_delete};
        bool enhanced;
        explicit Scc(bool plus):enhanced(plus){
            chip.reset(SCC_new(3579545,3579545/16));
            if(!chip)throw std::bad_alloc();
            reset();
        }
        void reset()override{
            SCC_reset(chip.get());SCC_set_quality(chip.get(),1);
            SCC_set_type(chip.get(),enhanced?SCC_ENHANCED:SCC_STANDARD);
            SCC_writeReg(chip.get(),0xe0,enhanced?1:0);
            SCC_writeReg(chip.get(),0xe1,31);
        }
        void write(unsigned r,unsigned v)override{SCC_writeReg(chip.get(),r,v);}
        std::array<float,2> tick()override{float v=SCC_calc(chip.get())/4096.f;return {v,v};}
        unsigned rate(unsigned)const override{return 3579545/16;}
    };
    template<class T> struct Expansion final:Core{
        Blip_Buffer buffer;
        // Sap_Apu_Impl owns POKEY polynomial tables and its synthesis kernel.
        struct Empty{};
        std::conditional_t<std::is_same_v<T,Sap_Apu>,Sap_Apu_Impl,Empty> impl;
        T chip;
        Expansion(){
            if(auto e=buffer.set_sample_rate(48000,50))throw std::runtime_error(e);
            buffer.clock_rate(1789773);
            if constexpr(std::is_same_v<T,Sap_Apu>)impl.volume(1.);
            else chip.volume(1.);
            reset();
        }
        void reset()override{
            if constexpr(std::is_same_v<T,Sap_Apu>)chip.reset(&impl);
            else chip.reset();
            for(unsigned i=0;i<T::osc_count;++i)chip.osc_output(i,&buffer);
            buffer.clear();
        }
        void write(unsigned r,unsigned v)override{
            if constexpr(std::is_same_v<T,Sap_Apu>)chip.write_data(0,r,v);
            else if constexpr(std::is_same_v<T,Nes_Namco_Apu>){chip.write_addr(r);chip.write_data(0,v);}
            else if constexpr(std::is_same_v<T,Nes_Fme7_Apu>){chip.write_latch(r);chip.write_data(0,v);}
            else chip.write_osc(0,r/3,r%3,v);
        }
        std::array<float,2> tick()override{
            auto clocks=buffer.count_clocks(1);chip.end_frame(clocks);buffer.end_frame(clocks);
            short v=0;buffer.read_samples(&v,1);float out=v/32768.f;return {out,out};
        }
        unsigned rate(unsigned)const override{return 48000;}
    };
    struct Tia final:Core{
        Blip_Buffer buffer;
        Blip_Synth<blip_good_quality,1> synth;
        std::array<hyperdsp_stella::AudioChannel,2> channels;
        unsigned counter=0;
        int last=0;
        Tia(){
            if(auto e=buffer.set_sample_rate(48000,50))throw std::runtime_error(e);
            buffer.clock_rate(3579545);
            synth.volume(1./32767);
            reset();
        }
        void reset()override{
            for(auto& c:channels)c.reset();
            counter=0;last=0;buffer.clear();
        }
        void level(blip_time_t time){
            // Stella's summed nonlinear two-channel DAC.
            unsigned sum=channels[0].actualVolume()+channels[1].actualVolume();
            int amp=int(std::floor(32767.*2*sum/(30+sum)));
            if(amp!=last){synth.offset(time,amp-last,&buffer);last=amp;}
        }
        void write(unsigned r,unsigned v)override{
            auto& c=channels[r/3];
            switch(r%3){case 0:c.audc(v);break;case 1:c.audf(v);break;case 2:c.audv(v);level(0);break;}
        }
        std::array<float,2> tick()override{
            auto clocks=buffer.count_clocks(1);
            unsigned remaining=clocks,elapsed=0;
            while(remaining){
                unsigned end=counter<10?10:counter<38?38:counter<82?82:counter<150?150:228;
                unsigned step=std::min(remaining,end-counter);
                remaining-=step;elapsed+=step;counter+=step;
                if(counter!=end)continue;
                if(end==228)counter=0;
                else if(end==10||end==82)for(auto& c:channels)c.phase0();
                else{for(auto& c:channels)c.phase1();level(elapsed);}
            }
            buffer.end_frame(clocks);
            short v=0;buffer.read_samples(&v,1);float out=v/32768.f;return {out,out};
        }
        unsigned rate(unsigned)const override{return 48000;}
    };
    std::unique_ptr<Core> core_;
    unsigned pitch_rate_=0, key_delay_=1, tone_count_=0,sid_clock_=985248;
    std::array<unsigned,18> physical_{};
    unsigned ssg_mixer_=0x3f,nes_enable_=0,gb_pan_=0xff;
    std::array<unsigned,18> periods_{},console_volume_{};
    bool is_opn()const{return layout_==Layout::OPN;}
    bool is_opm()const{return layout_==Layout::OPM||layout_==Layout::OPZ;}
    bool is_opl()const{return layout_==Layout::OPL;}
    bool is_psg()const{return chip_psg(kind_);}
    bool is_console()const{return layout_==Layout::NES||layout_==Layout::GB||layout_==Layout::HES;}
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
    // Fixed hardware channel layout: the first two NES/GB voices are
    // pulse, the third is triangle/wave, the fourth is dedicated noise.
    void console_controls(unsigned v,bool on,bool trigger){
        auto& voice=voices_[v];auto& c=channels_[voice.channel];
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.:0.;
        unsigned vol=unsigned(std::clamp(std::lround(level*15),0l,15l));
        unsigned duty=std::array<unsigned,4>{2,1,0,3}[voice.patch];
        const auto old_vol=console_volume_[v];console_volume_[v]=vol;
        if(layout_==Layout::NES){
            unsigned base=0x4000+4*v;
            if(v<2){write(base,(duty<<6)|0x30|vol);write(base+1,0);}
            else if(v==2)write(base,0xff);
            else{write(base,0x30|vol);write(base+2,voice.note%16);}
            if(on&&vol)nes_enable_|=1u<<v;else nes_enable_&=~(1u<<v);
            write(0x4015,nes_enable_);
            if(on&&vol&&(trigger||!old_vol))write(base+3,0xf8|(v<3?periods_[v]>>8:0));
        }else if(layout_==Layout::GB){
            unsigned base=0xff10+5*v;
            if(v<2){write(base,0);write(base+1,duty<<6);write(base+2,vol<<4);}
            else if(v==2){write(base,on&&vol?0x80:0);write(base+2,vol?((vol>=10?1:vol>=5?2:3)<<5):0);}
            else{write(base+2,vol<<4);write(base+3,((voice.note%5+3)<<4)|(voice.note%8));}
            unsigned mask=(1u<<v)|(16u<<v);
            gb_pan_&=~mask;
            if(c.pan<=95)gb_pan_|=16u<<v;
            if(c.pan>=32)gb_pan_|=1u<<v;
            write(0xff25,gb_pan_);
            if(on&&vol&&(trigger||old_vol!=vol))write(base+4,0x80|(v<3?periods_[v]>>8:0));
        }else{
            write(0x800,v);
            unsigned pan=(c.pan<=95?0xf0:0)|(c.pan>=32?0x0f:0);
            write(0x805,pan);
            write(0x804,on&&vol?(0x80|unsigned(std::clamp(std::lround(level*31),1l,31l))):0);
            if(v>=4)write(0x807,v==5?0x80|(voice.note%32):0);
        }
    }
    void console_wave(unsigned v){
        if(layout_==Layout::GB&&v==2){
            write(0xff1a,0);
            for(unsigned i=0;i<16;++i){
                auto shape=[&](unsigned x){return voices_[v].patch==0?(x<16?15u:0u):voices_[v].patch==1?(x<8?15u:0u):voices_[v].patch==2?(x<16?x:31-x):x/2;};
                write(0xff30+i,(shape(i*2)<<4)|shape(i*2+1));
            }
        }else if(layout_==Layout::HES&&v<5){
            write(0x800,v);write(0x804,0x40);write(0x804,0);
            for(unsigned i=0;i<32;++i){
                unsigned val=voices_[v].patch==0?(i<16?31:0):voices_[v].patch==1?(i<8?31:0):voices_[v].patch==2?(i<16?i*2:(31-i)*2):i;
                write(0x806,val);
            }
        }
    }
    unsigned sid_wave(unsigned v)const{
        const auto& voice=voices_[v];
        return voice.channel==9?0x80:std::array<unsigned,4>{0x20,0x40,0x10,0x80}[voice.patch];
    }
    void sid_controls(unsigned v,bool on){
        const auto& voice=voices_[v];const auto& c=channels_[voice.channel];
        double level=voice.velocity/127.*c.volume/127.*c.expression/127.;
        unsigned vol=unsigned(std::clamp(std::lround(level*15),0l,15l));
        unsigned base=v*7;
        write(base+2,0);write(base+3,8);
        write(base+5,0x00);write(base+6,(vol<<4)|2);
        write(base+4,sid_wave(v)|(on&&vol?1:0));
    }
    void scc_controls(unsigned v,bool on){
        const auto& voice=voices_[v];const auto& c=channels_[voice.channel];
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.:0.;
        write(0xd0+v,unsigned(std::clamp(std::lround(level*15),0l,15l)));
    }
    void scc_wave(unsigned v){
        // SCC D/E share wave RAM. Use a fixed shared wave in standard
        // mode so changing one voice never silently rewrites its neighbor.
        unsigned p=kind_==ChipKind::SCC&&v>=3?0:voices_[v].patch;
        unsigned bank=kind_==ChipKind::SCC&&v==4?3:v;
        for(unsigned i=0;i<32;++i){
            int val=p==0?(i<16?100:-100):p==1?(i<8?100:-100):p==2?(i<16?int(i)*12-96:276-int(i)*12):int(i)*6-96;
            write(bank*32+i,unsigned(uint8_t(int8_t(val))));
        }
    }
    void opz_key(unsigned v,bool on){
        unsigned p=voices_[v].patch;
        unsigned alg=p==0?7:p==3?4:0,fb=p==3?5:0;
        // The core treats register 8 as channel/preset select. It
        // restores envelope parameters, so reapply them before keying.
        write(8,v);
        for(unsigned op=0;op<4;++op)write(0xe0+v+8*op,p==2?0x8a:0x0a);
        write(0x20+v,(on?0x40:0)|(fb<<3)|alg);
    }
    void expansion_controls(unsigned v,bool on){
        auto& voice=voices_[v];auto& c=channels_[voice.channel];
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.:0.;
        unsigned vol=unsigned(std::clamp(std::lround(level*15),0l,15l));
        if(layout_==Layout::TIA){write(v*3+2,vol);}
        else if(layout_==Layout::N163){
            write(0x40+v*8+7,(v==7?0x70:0)|vol);
        }else if(layout_==Layout::FME7){
            // The selected GME core implements tone and logarithmic
            // volume, not envelope/noise. Four level variants.
            unsigned attenuation=unsigned(std::clamp(std::lround(-20*std::log10(std::max(level,1e-8))/3),0l,15l));
            unsigned variant=std::array<unsigned,4>{0,2,4,6}[voice.patch];
            write(8+v,on&&vol?15-std::min(15u,attenuation+variant):0);
        }else if(layout_==Layout::VRC6){
            unsigned duty=std::array<unsigned,4>{7,3,1,5}[voice.patch];
            write(v*3,v==2?unsigned(std::lround(level*40)):(duty<<4)|vol);
            write(v*3+2,(on?0x80:0)|(periods_[v]>>8));
        }else{
            unsigned distortion=voice.channel==9?0x80:std::array<unsigned,4>{0xa0,0xc0,0x80,0x20}[voice.patch];
            write(0xd201+2*v,distortion|vol);
        }
    }
    void key(unsigned v,bool on){
        unsigned p=physical_[v];
        if(is_opn())write(0x28,(on?0xf0:0)|(p/3)*4|p%3);
        else if(layout_==Layout::OPZ)opz_key(v,on);
        else if(is_opm())write(8,(on?0x78:0)|p);
        else if(chip_expansion(kind_))expansion_controls(v,on);
        else if(layout_==Layout::SID)sid_controls(v,on);
        else if(layout_==Layout::SCC)scc_controls(v,on);
        else if(is_console())console_controls(v,on,true);
        else if(is_psg())psg_volume(v,on);
        else frequency(v,on);
    }
    void frequency(unsigned v,bool on=true){
        auto& voice=voices_[v];auto& c=channels_[voice.channel];
        double note=voice.note+(int(c.bend)-8192)/4096.;
        double hz=440*std::exp2((note-69)/12);
        unsigned reg=reg_channel(v);
        if(layout_==Layout::TIA){
            // Pure tone can select the divide-by-three mode for lower
            // pitches; no correction after hardware divider quantization.
            double base=3579545./228;
            unsigned mode=std::array<unsigned,4>{4,1,3,8}[voice.patch];
            unsigned div=unsigned(std::clamp(std::lround(base/hz),1l,32l));
            if(voice.channel==9)mode=8;
            if(mode==4){
                unsigned alt=unsigned(std::clamp(std::lround(base/(3*hz)),1l,32l));
                if(std::abs(base/(3*alt)-hz)<std::abs(base/div-hz)){mode=12;div=alt;}
            }
            write(v*3,mode);write(v*3+1,div-1);return;
        }
        if(layout_==Layout::N163){
            unsigned n=unsigned(std::clamp(std::lround(hz*15*65536*8*32/1789773.),512l,262143l));
            unsigned base=0x40+v*8;
            write(base,n&255);write(base+2,(n>>8)&255);write(base+4,0xe0|(n>>16));
            write(base+6,voice.patch*32);return;
        }
        if(layout_==Layout::FME7){
            unsigned n=unsigned(std::clamp(std::lround(1789773./(32*hz)),4l,4095l));
            write(v*2,n&255);write(v*2+1,n>>8);return;
        }
        if(chip_expansion(kind_)){
            double div=layout_==Layout::POKEY?56.:v==2?14.:16.;
            unsigned n=unsigned(std::clamp(std::lround(1789773./(div*hz))-1,0l,layout_==Layout::POKEY?255l:4095l));
            periods_[v]=n;
            if(layout_==Layout::POKEY)write(0xd200+2*v,n);
            else{write(v*3+1,n&255);write(v*3+2,(on?0x80:0)|(n>>8));}
            return;
        }
        if(layout_==Layout::OPLL){
            unsigned block=0;double f=hz*524288./pitch_rate_;
            while(f>511&&block<7){f*=.5;++block;}
            unsigned n=unsigned(std::clamp(std::lround(f),1l,511l));
            write(0x10+v,n&255);write(0x20+v,(on?0x10:0)|(block<<1)|(n>>8));return;
        }
        if(layout_==Layout::SID){
            unsigned n=unsigned(std::clamp(std::lround(hz*16777216./sid_clock_),1l,65535l));
            write(v*7,n&255);write(v*7+1,n>>8);return;
        }
        if(layout_==Layout::SCC){
            unsigned n=unsigned(std::clamp(std::lround(3579545./(32*hz))-1,9l,4095l));
            write(0xc0+2*v,n&255);write(0xc1+2*v,n>>8);return;
        }
        if(is_console()){
            if(layout_==Layout::NES&&v<3){
                unsigned n=unsigned(std::clamp(std::lround(1789773./((v==2?32.:16.)*hz))-1,8l,2047l));
                periods_[v]=n;write(0x4002+4*v,n&255);
                if(on)write(0x4003+4*v,0xf8|(n>>8));
            }else if(layout_==Layout::GB&&v<3){
                unsigned n=unsigned(std::clamp(2048l-std::lround((v==2?65536.:131072.)/hz),1l,2040l));
                periods_[v]=n;write(0xff13+5*v,n&255);write(0xff14+5*v,n>>8);
            }else if(layout_==Layout::HES&&v<5){
                unsigned n=unsigned(std::clamp(std::lround(7159090./(64*hz)),7l,4095l));
                write(0x800,v);write(0x802,n&255);write(0x803,n>>8);
            }
            return;
        }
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
            write(0x28+v,(octave<<4)|(semitone+semitone/3));write(0x30+v,((step%64)<<2)|(layout_==Layout::OPZ?1:0));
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
        if(chip_expansion(kind_)){expansion_controls(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(layout_==Layout::OPLL){
            // One shared user patch (instrument 0), three independent
            // built-in instrument selections. OPLL volume is 3 dB/step.
            const unsigned inst[]={0,13,1,8};
            unsigned vol=unsigned(std::clamp(std::lround(-20*std::log10(level)/3),0l,15l));
            write(0x30+v,(inst[p]<<4)|vol);return;
        }
        if(layout_==Layout::SID){sid_controls(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(layout_==Layout::SCC){scc_controls(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(is_console()){console_controls(v,!voice.pending&&(voice.held||voice.sustained),false);return;}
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
            else if(layout_!=Layout::OPZ)write(0x20+v,algorithm|(feedback<<3)|((pan&2)?0x40:0)|((pan&1)?0x80:0));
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
        if((layout_==Layout::SN||is_console())&&ch==9){v=count_-1;goto chosen;}
        for(unsigned i=0;i<tone_count_;++i)if(voices_[i].note==int(note)&&voices_[i].channel==ch&&(voices_[i].held||voices_[i].sustained)){v=i;goto chosen;}
        for(unsigned i=0;i<tone_count_;++i)if(voices_[i].note<0){v=i;goto chosen;}
        for(unsigned i=1;i<tone_count_;++i){
            auto active=[](const Voice& x){return x.held||x.sustained;};
            if((active(voices_[v])&&!active(voices_[i]))||(active(voices_[v])==active(voices_[i])&&voices_[i].age<voices_[v].age))v=i;
        }
        chosen:
        if(voices_[v].note>=0)off(v);
        voices_[v]={int(note),ch,velocity,channels_[ch].patch,true,false,key_delay_,++age_};
        if(layout_==Layout::SCC)scc_wave(v);
        console_wave(v);patch(v);frequency(v,false);key(v,false);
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
        case ChipKind::NES:layout_=Layout::NES;core_=std::make_unique<Console<Nes_Apu,1789773>>();native_rate_=pitch_rate_=48000;count_=4;break;
        case ChipKind::GameBoy:layout_=Layout::GB;core_=std::make_unique<Console<Gb_Apu,4194304>>();native_rate_=pitch_rate_=48000;count_=4;break;
        case ChipKind::PCEngine:layout_=Layout::HES;core_=std::make_unique<Console<Hes_Apu,7159090>>();native_rate_=pitch_rate_=48000;count_=6;break;
        case ChipKind::SID6581:case ChipKind::SID8580:case ChipKind::SID6581NTSC:case ChipKind::SID8580NTSC:
            layout_=Layout::SID;sid_clock_=(kind==ChipKind::SID6581NTSC||kind==ChipKind::SID8580NTSC)?1022727:985248;
            core_=std::make_unique<Sid>(kind==ChipKind::SID8580||kind==ChipKind::SID8580NTSC,sid_clock_);
            native_rate_=pitch_rate_=48000;count_=3;break;
        case ChipKind::YM2413:make<ymfm::ym2413,true>(Layout::OPLL,3579545,9);break;
        case ChipKind::YM2423:make<ymfm::ym2423,true>(Layout::OPLL,3579545,9);break;
        case ChipKind::YMF281:make<ymfm::ymf281,true>(Layout::OPLL,3579545,9);break;
        case ChipKind::VRC7:make<ymfm::ds1001,true>(Layout::OPLL,3579545,6);break;
        case ChipKind::YM2414:make<ymfm::ym2414,true>(Layout::OPZ,3579545,8);break;
        case ChipKind::VRC6:layout_=Layout::VRC6;core_=std::make_unique<Expansion<Nes_Vrc6_Apu>>();native_rate_=pitch_rate_=48000;count_=3;break;
        case ChipKind::TIA:layout_=Layout::TIA;core_=std::make_unique<Tia>();native_rate_=pitch_rate_=48000;count_=2;break;
        case ChipKind::Namco163:layout_=Layout::N163;core_=std::make_unique<Expansion<Nes_Namco_Apu>>();native_rate_=pitch_rate_=48000;count_=8;break;
        case ChipKind::Sunsoft5B:layout_=Layout::FME7;core_=std::make_unique<Expansion<Nes_Fme7_Apu>>();native_rate_=pitch_rate_=48000;count_=3;break;
        case ChipKind::POKEY:layout_=Layout::POKEY;core_=std::make_unique<Expansion<Sap_Apu>>();native_rate_=pitch_rate_=48000;count_=4;break;
        case ChipKind::SCC:case ChipKind::SCCPlus:layout_=Layout::SCC;core_=std::make_unique<Scc>(kind==ChipKind::SCCPlus);native_rate_=pitch_rate_=core_->rate(0);count_=5;break;
        default:throw std::invalid_argument("Unknown chip");
        }
        tone_count_=(layout_==Layout::SN||is_console())?count_-1:count_;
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
        if(layout_==Layout::NES){nes_enable_=0;write(0x4015,0);write(0x4017,0x40);}
        if(layout_==Layout::GB){gb_pan_=0xff;write(0xff26,0x80);write(0xff24,0x77);write(0xff25,gb_pan_);}
        if(layout_==Layout::HES)write(0x801,0xff);
        if(layout_==Layout::SID)write(0x18,15);
        if(layout_==Layout::POKEY)write(0xd208,0);
        if(layout_==Layout::FME7)write(7,0x38);
        if(layout_==Layout::N163){
            // Eight channels share the upper half of the 128-byte RAM;
            // four immutable 32-sample, 4-bit waves occupy the lower half.
            for(unsigned p=0;p<4;++p){
                auto sample=[p](unsigned i){return p==0?(i<16?15u:0u):p==1?(i<8?15u:0u):p==2?(i<16?i:31-i):i/2;};
                for(unsigned i=0;i<16;++i)write(p*16+i,sample(i*2)|(sample(i*2+1)<<4));
            }
            write(0x7f,0x70);
        }
        if(layout_==Layout::OPLL){
            // Original sustained sine patch: quiet modulator, carrier
            // full sine, fast attack/release and held envelope.
            constexpr unsigned data[]={0x21,0x21,0x3f,0,0xf0,0xf0,0x0a,0x0a};
            for(unsigned i=0;i<8;++i)write(i,data[i]);
        }
        voices_={};console_volume_={};for(auto& c:channels_)c.sustain=false;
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
