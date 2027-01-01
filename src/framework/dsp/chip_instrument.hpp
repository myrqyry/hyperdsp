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
#include <span>
#include <string>
#include <string_view>
#include <initializer_list>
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
// -1 inherits the selected factory patch. Explicit values are hardware
// register units, not universal time or frequency controls.
enum class ChipSetting : unsigned {FmAlgorithm,FmFeedback,SidWave,SidPulse,SidAttack,SidDecay,SidSustain,SidRelease,SidCutoff,SidResonance,SidFilter,Duty,Wave,SsgNoise,SnNoise,ConsoleNoise,GbNoiseShift,GbNoiseWidth,VrcSaw,PokeyDistortion,FmeLevel,TiaMode,Op1Multiple,Op1Level,Op1Attack,Op1Decay,Op1Sustain,Op1Release,Op2Multiple,Op2Level,Op2Attack,Op2Decay,Op2Sustain,Op2Release,Op3Multiple,Op3Level,Op3Attack,Op3Decay,Op3Sustain,Op3Release,Op4Multiple,Op4Level,Op4Attack,Op4Decay,Op4Sustain,Op4Release,Op1Detune,Op1RateScale,Op1Decay2,Op1Detune2,Op1SsgEg,Op2Detune,Op2RateScale,Op2Decay2,Op2Detune2,Op2SsgEg,Op3Detune,Op3RateScale,Op3Decay2,Op3Detune2,Op3SsgEg,Op4Detune,Op4RateScale,Op4Decay2,Op4Detune2,Op4SsgEg,Count};
struct ChipSettingSpec {const char* key;const char* label;int max;};
inline constexpr ChipSettingSpec chip_setting_specs[]={
    {"chip_fmalgorithm","FM algorithm / connection",7},
    {"chip_fmfeedback","FM feedback",7},
    {"chip_sidwave","SID waveform (1 triangle, 2 saw, 4 pulse, 8 noise)",15},
    {"chip_sidpulse","SID pulse width",4095},
    {"chip_sidattack","SID attack",15},
    {"chip_siddecay","SID decay",15},
    {"chip_sidsustain","SID sustain",15},
    {"chip_sidrelease","SID release",15},
    {"chip_sidcutoff","SID filter cutoff",2047},
    {"chip_sidresonance","SID filter resonance",15},
    {"chip_sidfilter","SID filter mode (1 LP, 2 BP, 4 HP)",7},
    {"chip_duty","Pulse duty register",7},
    {"chip_wave","Wave shape (0 square, 1 narrow, 2 triangle, 3 ramp)",3},
    {"chip_ssgnoise","SSG noise period",31},
    {"chip_snnoise","SN noise control (0–3 periodic, 4–7 white)",7},
    {"chip_consolenoise","Noise period register",31},
    {"chip_gbnoiseshift","Game Boy noise clock shift",15},
    {"chip_gbnoisewidth","Game Boy noise width (0 long, 1 short)",1},
    {"chip_vrcsaw","VRC6 saw accumulator rate",63},
    {"chip_pokeydistortion","POKEY distortion nibble",15},
    {"chip_fmelevel","Sunsoft tone attenuation (3 dB steps)",15},
    {"chip_tiamode","TIA AUDC waveform mode",15},
    {"chip_op1multiple","Operator slot 1 · frequency multiplier",15},
    {"chip_op1level","Operator slot 1 · total level / attenuation",127},
    {"chip_op1attack","Operator slot 1 · attack rate",31},
    {"chip_op1decay","Operator slot 1 · decay rate",31},
    {"chip_op1sustain","Operator slot 1 · sustain level (attenuation)",15},
    {"chip_op1release","Operator slot 1 · release rate",15},
    {"chip_op2multiple","Operator slot 2 · frequency multiplier",15},
    {"chip_op2level","Operator slot 2 · total level / attenuation",127},
    {"chip_op2attack","Operator slot 2 · attack rate",31},
    {"chip_op2decay","Operator slot 2 · decay rate",31},
    {"chip_op2sustain","Operator slot 2 · sustain level (attenuation)",15},
    {"chip_op2release","Operator slot 2 · release rate",15},
    {"chip_op3multiple","Operator slot 3 · frequency multiplier",15},
    {"chip_op3level","Operator slot 3 · total level / attenuation",127},
    {"chip_op3attack","Operator slot 3 · attack rate",31},
    {"chip_op3decay","Operator slot 3 · decay rate",31},
    {"chip_op3sustain","Operator slot 3 · sustain level (attenuation)",15},
    {"chip_op3release","Operator slot 3 · release rate",15},
    {"chip_op4multiple","Operator slot 4 · frequency multiplier",15},
    {"chip_op4level","Operator slot 4 · total level / attenuation",127},
    {"chip_op4attack","Operator slot 4 · attack rate",31},
    {"chip_op4decay","Operator slot 4 · decay rate",31},
    {"chip_op4sustain","Operator slot 4 · sustain level (attenuation)",15},
    {"chip_op4release","Operator slot 4 · release rate",15},
    {"chip_op1detune","Fine detune",7},
    {"chip_op1ratescale","Key rate scaling",3},
    {"chip_op1decay2","Secondary decay",31},
    {"chip_op1detune2","Coarse detune",3},
    {"chip_op1ssgeg","SSG envelope",15},
    {"chip_op2detune","Fine detune",7},
    {"chip_op2ratescale","Key rate scaling",3},
    {"chip_op2decay2","Secondary decay",31},
    {"chip_op2detune2","Coarse detune",3},
    {"chip_op2ssgeg","SSG envelope",15},
    {"chip_op3detune","Fine detune",7},
    {"chip_op3ratescale","Key rate scaling",3},
    {"chip_op3decay2","Secondary decay",31},
    {"chip_op3detune2","Coarse detune",3},
    {"chip_op3ssgeg","SSG envelope",15},
    {"chip_op4detune","Fine detune",7},
    {"chip_op4ratescale","Key rate scaling",3},
    {"chip_op4decay2","Secondary decay",31},
    {"chip_op4detune2","Coarse detune",3},
    {"chip_op4ssgeg","SSG envelope",15},
};
inline constexpr bool chip_fm(ChipKind k){return unsigned(k)<=unsigned(ChipKind::YMF288)||k==ChipKind::YM2414;}
inline constexpr bool chip_opl(ChipKind k){return k==ChipKind::OPL3||k==ChipKind::YM3526||k==ChipKind::YM3812||k==ChipKind::Y8950||k==ChipKind::YMF289B;}
inline constexpr int chip_setting_max(ChipKind k,ChipSetting field){
    const unsigned f=unsigned(field),first=unsigned(ChipSetting::Op1Multiple);
    if(f>=unsigned(ChipSetting::Count))return -1;
    if(f>=unsigned(ChipSetting::Op1Detune)){
        if(!chip_fm(k)||chip_opl(k)||k==ChipKind::YM2414)return -1;
        unsigned parameter=(f-unsigned(ChipSetting::Op1Detune))%5;
        const bool opm=k==ChipKind::YM2151||k==ChipKind::YM2164;
        if((parameter==3&&!opm)||(parameter==4&&opm))return -1;
        return chip_setting_specs[f].max;
    }
    if(f>=first){
        unsigned op=(f-first)/6,parameter=(f-first)%6;
        if(chip_opll(k)){
            if(op>=2||(op==1&&parameter==1))return -1;
            return parameter==1?63:15;
        }
        if(!chip_fm(k)||(chip_opl(k)&&op>=2))return -1;
        if(chip_opl(k))return parameter==1?63:15;
        return chip_setting_specs[f].max;
    }
    switch(field){
    case ChipSetting::FmAlgorithm:return chip_fm(k)?(chip_opl(k)?1:7):-1;
    case ChipSetting::FmFeedback:return chip_fm(k)||chip_opll(k)?7:-1;
    case ChipSetting::SidWave:case ChipSetting::SidPulse:case ChipSetting::SidAttack:case ChipSetting::SidDecay:case ChipSetting::SidSustain:case ChipSetting::SidRelease:case ChipSetting::SidCutoff:case ChipSetting::SidResonance:case ChipSetting::SidFilter:return chip_sid(k)?chip_setting_specs[f].max:-1;
    case ChipSetting::Duty:return k==ChipKind::VRC6?7:k==ChipKind::NES||k==ChipKind::GameBoy?3:-1;
    case ChipSetting::Wave:return chip_scc(k)||k==ChipKind::GameBoy||k==ChipKind::PCEngine||k==ChipKind::Namco163?3:-1;
    case ChipSetting::SsgNoise:return k==ChipKind::YM2149?31:-1;
    case ChipSetting::SnNoise:return k==ChipKind::SN76489?7:-1;
    case ChipSetting::ConsoleNoise:return k==ChipKind::NES?15:k==ChipKind::GameBoy?7:k==ChipKind::PCEngine?31:-1;
    case ChipSetting::GbNoiseShift:return k==ChipKind::GameBoy?15:-1;
    case ChipSetting::GbNoiseWidth:return k==ChipKind::GameBoy?1:-1;
    case ChipSetting::VrcSaw:return k==ChipKind::VRC6?63:-1;
    case ChipSetting::PokeyDistortion:return k==ChipKind::POKEY?15:-1;
    case ChipSetting::FmeLevel:return k==ChipKind::Sunsoft5B?15:-1;
    case ChipSetting::TiaMode:return k==ChipKind::TIA?15:-1;
    default:return -1;
    }
}
static_assert(std::size(chip_setting_specs)==unsigned(ChipSetting::Count));
inline constexpr int chip_wave_max(ChipKind k){
    return chip_scc(k)?255:k==ChipKind::PCEngine?31:k==ChipKind::GameBoy||k==ChipKind::Namco163?15:-1;
}
inline constexpr const char* chip_wave_key(ChipKind k){
    switch(k){case ChipKind::GameBoy:return "chip_custom_gb";case ChipKind::PCEngine:return "chip_custom_hes";
    case ChipKind::SCC:return "chip_custom_scc";case ChipKind::SCCPlus:return "chip_custom_sccplus";
    case ChipKind::Namco163:return "chip_custom_n163";default:return nullptr;}
}
inline std::string encode_chip_wave(const std::array<unsigned,32>& samples){
    std::string out;out.reserve(64);constexpr char hex[]="0123456789abcdef";
    for(auto v:samples){v=std::min(v,255u);out+=hex[v>>4];out+=hex[v&15];}return out;
}
inline bool decode_chip_wave(ChipKind k,std::string_view text,std::array<unsigned,32>& samples){
    int max=chip_wave_max(k);if(max<0||text.size()!=64)return false;
    auto hex=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
    std::array<unsigned,32> candidate{};
    for(unsigned i=0;i<32;++i){int a=hex(text[2*i]),b=hex(text[2*i+1]);if(a<0||b<0||a*16+b>max)return false;candidate[i]=unsigned(a*16+b);}
    samples=candidate;return true;
}
inline unsigned chip_factory_wave(ChipKind k,unsigned p,unsigned i){
    if(chip_scc(k))return unsigned(128+(p==0?(i<16?100:-100):p==1?(i<8?100:-100):p==2?(i<16?int(i)*12-96:276-int(i)*12):int(i)*6-96));
    if(k==ChipKind::PCEngine)return p==0?(i<16?31:0):p==1?(i<8?31:0):p==2?(i<16?i*2:(31-i)*2):i;
    return p==0?(i<16?15:0):p==1?(i<8?15:0):p==2?(i<16?i:31-i):i/2;
}
struct ChipSettings{
    std::array<int,unsigned(ChipSetting::Count)> values{};
    std::array<unsigned,32> wave{};bool custom_wave=false;
    constexpr ChipSettings(){values.fill(-1);}
    bool operator==(const ChipSettings&)const=default;
    constexpr void set(ChipSetting field,int value){if(unsigned(field)<values.size())values[unsigned(field)]=value;}
    unsigned get(ChipKind kind,ChipSetting field,unsigned fallback)const{
        int max=chip_setting_max(kind,field);
        if(max<0||values[unsigned(field)]<0)return fallback;
        return unsigned(std::min(values[unsigned(field)],max));
    }
};
struct ChipPreset {
    const char* name;
    unsigned base,level=100;
    bool noise=false;
    int opll=-1;
    ChipSettings registers;
    int wavetable=-1; // index into the original normalized factory tables
};
using CS=ChipSetting;
constexpr ChipPreset chip_preset(const char* name,unsigned base,
    std::initializer_list<std::pair<CS,int>> registers={},unsigned level=100,bool noise=false,int opll=-1){
    ChipPreset p{name,base,level,noise,opll,{}};
    for(auto [f,v]:registers)p.registers.set(f,v);
    return p;
}
// Original one-cycle harmonic recipes, normalized at authoring time.
// Quantize directly to hardware RAM; no oscillator synthesis in the callback.
inline constexpr unsigned factory_wavetables[][32]={
    {128,217,255,246,228,223,220,207,196,197,201,199,202,221,236,207,128,48,19,34,53,56,54,58,59,48,35,32,27,9,0,38},
    {128,204,250,255,231,201,184,183,190,192,184,165,141,121,111,115,127,140,144,134,114,90,71,63,65,72,71,54,24,0,5,51},
    {128,220,255,236,213,213,224,225,223,225,224,213,213,236,255,220,128,35,0,19,42,42,31,30,32,30,31,42,42,19,0,35},
    {128,157,180,199,219,241,255,254,245,237,230,207,153,85,43,60,127,195,212,170,102,48,25,18,10,1,0,14,36,56,75,98},
};
constexpr ChipPreset chip_wave_preset(const char* name,unsigned table){
    ChipPreset p=chip_preset(name,0);
    p.wavetable=int(table);return p;
}
inline unsigned chip_preset_wave(ChipKind k,const ChipPreset& p,unsigned shape,bool explicit_shape,unsigned i){
    if(p.wavetable>=0&&!explicit_shape)
        return (factory_wavetables[unsigned(p.wavetable)][i]*unsigned(chip_wave_max(k))+127)/255;
    return chip_factory_wave(k,shape,i);
}
inline constexpr bool chip_has_factory_wave(const ChipPreset& p){return p.wavetable>=0;}
inline constexpr ChipPreset bank_fm4[]={
    chip_preset("Sine",0,{},100,false,-1),
    chip_preset("FM Bass",1,{},100,false,-1),
    chip_preset("FM Bell",2,{},100,false,-1),
    chip_preset("FM Lead",3,{},100,false,-1),
    chip_preset("Rubber Bass",1,{{CS::FmFeedback,3},{CS::Op1Multiple,2},{CS::Op1Level,18},{CS::Op2Level,34},{CS::Op3Level,48},{CS::Op4Attack,27},{CS::Op4Decay,6},{CS::Op4Sustain,3},{CS::Op4Release,9}},100,false,-1),
    chip_preset("Glass Keys",2,{{CS::Op1Multiple,7},{CS::Op2Multiple,3},{CS::Op1Level,36},{CS::Op2Level,32},{CS::Op4Decay,14},{CS::Op4Sustain,10},{CS::Op4Release,7}},100,false,-1),
    chip_preset("Electric Piano",2,{{CS::Op1Multiple,1},{CS::Op2Multiple,5},{CS::Op1Level,29},{CS::Op2Level,43},{CS::Op4Decay,9},{CS::Op4Sustain,7},{CS::Op4Release,8}},100,false,-1),
    chip_preset("Arcade Brass",3,{{CS::FmFeedback,4},{CS::Op1Multiple,1},{CS::Op1Level,13},{CS::Op2Attack,15},{CS::Op4Attack,19},{CS::Op4Release,11}},100,false,-1),
    chip_preset("Digital Organ",0,{{CS::Op1Level,23},{CS::Op2Level,38},{CS::Op3Level,44},{CS::Op1Multiple,1},{CS::Op2Multiple,2},{CS::Op3Multiple,3}},100,false,-1),
    chip_preset("Soft Pad",0,{{CS::Op1Level,38},{CS::Op2Level,48},{CS::Op3Level,58},{CS::Op2Multiple,2},{CS::Op3Multiple,4},{CS::Op1Attack,13},{CS::Op2Attack,12},{CS::Op3Attack,12},{CS::Op4Attack,15},{CS::Op4Release,5}},100,false,-1),
    chip_preset("Metal Pluck",2,{{CS::FmFeedback,5},{CS::Op1Multiple,11},{CS::Op2Multiple,7},{CS::Op1Level,22},{CS::Op4Decay,22},{CS::Op4Sustain,12},{CS::Op4Release,13}},100,false,-1),
    chip_preset("Hollow Lead",3,{{CS::FmFeedback,1},{CS::Op1Multiple,3},{CS::Op1Level,24},{CS::Op2Level,16},{CS::Op4Release,8}},100,false,-1),
    chip_preset("Parallel Bell Choir",2,{{CS::FmAlgorithm,5},{CS::FmFeedback,2},{CS::Op1Multiple,1},{CS::Op2Multiple,2},{CS::Op3Multiple,4},{CS::Op4Multiple,7},{CS::Op1Level,26},{CS::Op2Level,18},{CS::Op3Level,22},{CS::Op4Release,6}},100,false,-1),
    chip_preset("Dual-Stack FM Clav",1,{{CS::FmAlgorithm,2},{CS::FmFeedback,6},{CS::Op1Multiple,1},{CS::Op2Multiple,3},{CS::Op1Level,16},{CS::Op2Level,24},{CS::Op4Decay,16},{CS::Op4Sustain,11},{CS::Op4Release,10}},100,false,-1),
    chip_preset("Candy Glass",2,{{CS::FmAlgorithm,6},{CS::FmFeedback,1},{CS::Op1Multiple,7},{CS::Op2Multiple,2},{CS::Op3Multiple,3},{CS::Op4Multiple,1},{CS::Op1Level,38},{CS::Op2Level,20},{CS::Op3Level,29},{CS::Op4Decay,13},{CS::Op4Sustain,7},{CS::Op4Release,8}},90,false,-1),
    chip_preset("Chrome Reese",1,{{CS::FmAlgorithm,1},{CS::FmFeedback,7},{CS::Op1Multiple,1},{CS::Op2Multiple,2},{CS::Op3Multiple,1},{CS::Op4Multiple,1},{CS::Op1Level,10},{CS::Op2Level,22},{CS::Op3Level,19},{CS::Op4Decay,5},{CS::Op4Sustain,2},{CS::Op4Release,12}},85,false,-1),
    chip_preset("Stardust Keys",2,{{CS::FmAlgorithm,7},{CS::FmFeedback,0},{CS::Op1Multiple,1},{CS::Op2Multiple,2},{CS::Op3Multiple,3},{CS::Op4Multiple,1},{CS::Op1Level,18},{CS::Op2Level,29},{CS::Op3Level,41},{CS::Op4Level,12},{CS::Op1Attack,26},{CS::Op2Attack,21},{CS::Op3Attack,18},{CS::Op4Attack,25},{CS::Op1Decay,12},{CS::Op2Decay,16},{CS::Op3Decay,19},{CS::Op4Decay,9},{CS::Op4Release,7}},90,false,-1),
};
inline constexpr ChipPreset bank_opl[]={
    chip_preset("Sine",0,{},100,false,-1),
    chip_preset("FM Bass",1,{},100,false,-1),
    chip_preset("FM Bell",2,{},100,false,-1),
    chip_preset("FM Lead",3,{},100,false,-1),
    chip_preset("DOS Keys",2,{{CS::Op1Multiple,2},{CS::Op1Level,22},{CS::Op2Decay,6},{CS::Op2Sustain,6},{CS::Op2Release,7}},100,false,-1),
    chip_preset("Arcade Organ",0,{{CS::Op1Level,12},{CS::Op1Multiple,2},{CS::Op2Level,9}},100,false,-1),
    chip_preset("FM Guitar",2,{{CS::FmFeedback,5},{CS::Op1Multiple,3},{CS::Op1Level,14},{CS::Op2Decay,10},{CS::Op2Sustain,8},{CS::Op2Release,10}},100,false,-1),
    chip_preset("Analog Brass",3,{{CS::FmFeedback,3},{CS::Op1Multiple,1},{CS::Op1Level,13},{CS::Op2Attack,10},{CS::Op2Release,8}},100,false,-1),
    chip_preset("Glass Bell",2,{{CS::Op1Multiple,7},{CS::Op1Level,19},{CS::Op2Decay,7},{CS::Op2Sustain,10}},100,false,-1),
    chip_preset("Reed Lead",1,{{CS::FmFeedback,4},{CS::Op1Multiple,3},{CS::Op1Level,22}},100,false,-1),
    chip_preset("Soft Organ",0,{{CS::Op1Level,24},{CS::Op1Multiple,3},{CS::Op2Level,14}},100,false,-1),
    chip_preset("Crunch Bass",3,{{CS::FmFeedback,7},{CS::Op1Multiple,1},{CS::Op1Level,7},{CS::Op2Level,9}},100,false,-1),
    chip_preset("Additive Chime",2,{{CS::FmAlgorithm,1},{CS::FmFeedback,4},{CS::Op1Multiple,5},{CS::Op2Multiple,1},{CS::Op1Level,14},{CS::Op2Decay,6},{CS::Op2Sustain,9},{CS::Op2Release,7}},100,false,-1),
    chip_preset("Digital Harp",2,{{CS::FmAlgorithm,0},{CS::FmFeedback,1},{CS::Op1Multiple,8},{CS::Op1Level,32},{CS::Op2Multiple,1},{CS::Op1Decay,10},{CS::Op2Decay,8},{CS::Op2Sustain,12},{CS::Op2Release,8}},90,false,-1),
    chip_preset("Plastic Organ",0,{{CS::FmAlgorithm,1},{CS::FmFeedback,3},{CS::Op1Multiple,2},{CS::Op2Multiple,1},{CS::Op1Level,16},{CS::Op2Level,11},{CS::Op1Attack,13},{CS::Op2Attack,12},{CS::Op2Release,9}},90,false,-1),
    chip_preset("Razor Pluck",3,{{CS::FmAlgorithm,0},{CS::FmFeedback,7},{CS::Op1Multiple,5},{CS::Op1Level,8},{CS::Op1Decay,12},{CS::Op1Sustain,11},{CS::Op2Decay,10},{CS::Op2Sustain,10},{CS::Op2Release,13}},85,false,-1),
};
inline constexpr ChipPreset bank_sid[]={
    chip_preset("Sawtooth",0,{},100,false,-1),
    chip_preset("Pulse",1,{},100,false,-1),
    chip_preset("Triangle",2,{},100,false,-1),
    chip_preset("Noise",3,{},100,false,-1),
    chip_preset("Narrow Pulse Bass",1,{{CS::SidPulse,512},{CS::SidRelease,4}},100,false,-1),
    chip_preset("Wide Pulse Lead",1,{{CS::SidPulse,3000},{CS::SidAttack,2},{CS::SidRelease,5}},100,false,-1),
    chip_preset("Triangle Pluck",2,{{CS::SidDecay,5},{CS::SidSustain,3},{CS::SidRelease,5}},100,false,-1),
    chip_preset("Slow Saw Pad",0,{{CS::SidAttack,7},{CS::SidDecay,6},{CS::SidSustain,9},{CS::SidRelease,8}},100,false,-1),
    chip_preset("Pulse Keys",1,{{CS::SidPulse,1300},{CS::SidDecay,4},{CS::SidSustain,7},{CS::SidRelease,4}},100,false,-1),
    chip_preset("Noise Burst",3,{{CS::SidDecay,3},{CS::SidSustain,2},{CS::SidRelease,2}},100,false,-1),
    chip_preset("Soft Triangle",2,{{CS::SidAttack,4},{CS::SidRelease,7}},65,false,-1),
    chip_preset("Bright Saw Bass",0,{{CS::SidAttack,1},{CS::SidSustain,12},{CS::SidRelease,4}},100,false,-1),
    chip_preset("Acid Filtered Saw",0,{{CS::SidWave,2},{CS::SidDecay,5},{CS::SidSustain,6},{CS::SidRelease,4},{CS::SidFilter,1},{CS::SidCutoff,620},{CS::SidResonance,12}},100,false,-1),
    chip_preset("Bandpass Hollow Lead",1,{{CS::SidWave,6},{CS::SidPulse,1600},{CS::SidAttack,1},{CS::SidRelease,5},{CS::SidFilter,2},{CS::SidCutoff,1100},{CS::SidResonance,9}},100,false,-1),
    chip_preset("Notch Space Pad",2,{{CS::SidWave,5},{CS::SidPulse,2048},{CS::SidAttack,8},{CS::SidDecay,6},{CS::SidSustain,10},{CS::SidRelease,9},{CS::SidFilter,5},{CS::SidCutoff,900},{CS::SidResonance,10}},100,false,-1),
    chip_preset("Velvet Sub",2,{{CS::SidWave,1},{CS::SidAttack,2},{CS::SidDecay,7},{CS::SidSustain,12},{CS::SidRelease,6},{CS::SidFilter,1},{CS::SidCutoff,1300},{CS::SidResonance,3}},100,false,-1),
    chip_preset("Neon Needle",1,{{CS::SidWave,4},{CS::SidPulse,320},{CS::SidAttack,0},{CS::SidDecay,3},{CS::SidSustain,9},{CS::SidRelease,3},{CS::SidFilter,4},{CS::SidCutoff,550},{CS::SidResonance,7}},100,false,-1),
    chip_preset("Hollow Stab",0,{{CS::SidWave,2},{CS::SidAttack,0},{CS::SidDecay,4},{CS::SidSustain,2},{CS::SidRelease,4},{CS::SidFilter,2},{CS::SidCutoff,1480},{CS::SidResonance,11}},100,false,-1),
};
inline constexpr ChipPreset bank_opll[]={
    chip_preset("Shared user sine",0,{},100,false,0),
    chip_preset("Instrument 13",1,{},100,false,13),
    chip_preset("Instrument 1",2,{},100,false,1),
    chip_preset("Instrument 8",3,{},100,false,8),
    chip_preset("Chip instrument 02",0,{},100,false,2),
    chip_preset("Chip instrument 03",0,{},100,false,3),
    chip_preset("Chip instrument 04",0,{},100,false,4),
    chip_preset("Chip instrument 05",0,{},100,false,5),
    chip_preset("Chip instrument 06",0,{},100,false,6),
    chip_preset("Chip instrument 07",0,{},100,false,7),
    chip_preset("Chip instrument 09",0,{},100,false,9),
    chip_preset("Chip instrument 10",0,{},100,false,10),
    chip_preset("Chip instrument 11",0,{},100,false,11),
    chip_preset("Chip instrument 12",0,{},100,false,12),
    chip_preset("Chip instrument 14",0,{},100,false,14),
    chip_preset("Chip instrument 15",0,{},100,false,15),
};
inline constexpr ChipPreset bank_nes[]={
    chip_preset("50% pulse / triangle",0,{},100,false,-1),
    chip_preset("25% pulse / triangle",1,{},100,false,-1),
    chip_preset("12.5% pulse / triangle",2,{},100,false,-1),
    chip_preset("Inverted 25% pulse / triangle",3,{},100,false,-1),
    chip_preset("Soft square",0,{},50,false,-1),
    chip_preset("Soft narrow pulse",2,{},60,false,-1),
    chip_preset("Low noise",0,{{CS::ConsoleNoise,12}},100,true,-1),
    chip_preset("Bright noise",0,{{CS::ConsoleNoise,2}},100,true,-1),
};
inline constexpr ChipPreset bank_gb[]={
    chip_preset("50% pulse / square",0,{},100,false,-1),
    chip_preset("25% pulse / narrow",1,{},100,false,-1),
    chip_preset("12.5% pulse / triangle",2,{},100,false,-1),
    chip_preset("75% pulse / ramp",3,{},100,false,-1),
    chip_preset("Pocket Bass",0,{{CS::Duty,1},{CS::Wave,2}},65,false,-1),
    chip_preset("Bubbly Lead",1,{{CS::Duty,3},{CS::Wave,3}},80,false,-1),
    chip_preset("Short polynomial noise",0,{{CS::GbNoiseWidth,1},{CS::GbNoiseShift,4},{CS::ConsoleNoise,2}},100,true,-1),
    chip_preset("Long polynomial noise",0,{{CS::GbNoiseShift,6},{CS::ConsoleNoise,5}},100,true,-1),
    chip_preset("Pixel Hi-Hat",0,{{CS::GbNoiseWidth,1},{CS::GbNoiseShift,1},{CS::ConsoleNoise,1}},75,true,-1),
    chip_preset("Cartridge Snare",0,{{CS::GbNoiseWidth,0},{CS::GbNoiseShift,3},{CS::ConsoleNoise,3}},90,true,-1),
    chip_wave_preset("Sugar Glass",0),
    chip_wave_preset("Velvet Vowel",1),
    chip_wave_preset("Toy Piano",2),
    chip_wave_preset("Prism Fold",3),
};
inline constexpr ChipPreset bank_waves[]={
    chip_preset("Square wave",0,{},100,false,-1),
    chip_preset("Narrow pulse",1,{},100,false,-1),
    chip_preset("Triangle wave",2,{},100,false,-1),
    chip_preset("Ramp wave",3,{},100,false,-1),
    chip_preset("Soft Square",0,{},60,false,-1),
    chip_preset("Soft Narrow",1,{},65,false,-1),
    chip_preset("Soft Triangle",2,{},55,false,-1),
    chip_preset("Soft Ramp",3,{},70,false,-1),
};
// SCC/SCC+ can load per-voice wave RAM; N163 retains its four
// shared fixed banks. Copy the original index prefix unchanged.
inline constexpr auto bank_scc=[]{
    std::array<ChipPreset,std::size(bank_waves)+4> p{};
    for(unsigned i=0;i<std::size(bank_waves);++i)p[i]=bank_waves[i];
    p[8]=chip_wave_preset("Sugar Glass",0);
    p[9]=chip_wave_preset("Velvet Vowel",1);
    p[10]=chip_wave_preset("Toy Piano",2);
    p[11]=chip_wave_preset("Prism Fold",3);
    return p;
}();
inline constexpr ChipPreset bank_hes[]={
    chip_preset("Square wave",0,{},100,false,-1),
    chip_preset("Narrow pulse",1,{},100,false,-1),
    chip_preset("Triangle wave",2,{},100,false,-1),
    chip_preset("Ramp wave",3,{},100,false,-1),
    chip_preset("Soft Square",0,{},60,false,-1),
    chip_preset("Soft Narrow",1,{},65,false,-1),
    chip_preset("Soft Triangle",2,{},55,false,-1),
    chip_preset("Soft Ramp",3,{},70,false,-1),
    chip_preset("Low noise",0,{{CS::ConsoleNoise,7}},100,true,-1),
    chip_preset("Bright noise",0,{{CS::ConsoleNoise,27}},100,true,-1),
    chip_wave_preset("Sugar Glass",0),
    chip_wave_preset("Velvet Vowel",1),
    chip_wave_preset("Toy Piano",2),
    chip_wave_preset("Prism Fold",3),
};
inline constexpr ChipPreset bank_ssg[]={
    chip_preset("Pulse",0,{},100,false,-1),
    chip_preset("Soft pulse",1,{},100,false,-1),
    chip_preset("Tone + noise",2,{},100,false,-1),
    chip_preset("Noise",3,{},100,false,-1),
    chip_preset("Grainy lead",2,{{CS::SsgNoise,4}},100,false,-1),
    chip_preset("Rusty pulse",2,{{CS::SsgNoise,26}},100,false,-1),
    chip_preset("Bright noise",3,{{CS::SsgNoise,2}},100,false,-1),
    chip_preset("Low noise",3,{{CS::SsgNoise,25}},100,false,-1),
};
inline constexpr ChipPreset bank_sn[]={
    chip_preset("Pulse",0,{},100,false,-1),
    chip_preset("Soft pulse",1,{},100,false,-1),
    chip_preset("Medium pulse",2,{},100,false,-1),
    chip_preset("Muted pulse",3,{},100,false,-1),
    chip_preset("White noise fast",0,{{CS::SnNoise,4}},100,true,-1),
    chip_preset("White noise slow",0,{{CS::SnNoise,6}},100,true,-1),
    chip_preset("Periodic noise fast",0,{{CS::SnNoise,0}},100,true,-1),
    chip_preset("Periodic noise slow",0,{{CS::SnNoise,2}},100,true,-1),
};
inline constexpr ChipPreset bank_vrc6[]={
    chip_preset("50% pulse",0,{},100,false,-1),
    chip_preset("25% pulse",1,{},100,false,-1),
    chip_preset("12.5% pulse",2,{},100,false,-1),
    chip_preset("37.5% pulse",3,{},100,false,-1),
    chip_preset("18.75% pulse",0,{{CS::Duty,2},{CS::VrcSaw,28}},100,false,-1),
    chip_preset("31.25% pulse",0,{{CS::Duty,4},{CS::VrcSaw,54}},100,false,-1),
    chip_preset("43.75% pulse",0,{{CS::Duty,6},{CS::VrcSaw,20}},100,false,-1),
    chip_preset("Soft narrow pulse",2,{{CS::VrcSaw,16}},50,false,-1),
    chip_preset("Bubble Pulse",0,{{CS::Duty,3},{CS::VrcSaw,38}},85,false,-1),
    chip_preset("Pocket Rave",0,{{CS::Duty,7},{CS::VrcSaw,62}},85,false,-1),
};
inline constexpr ChipPreset bank_pokey[]={
    chip_preset("Pure tone",0,{},100,false,-1),
    chip_preset("4-bit polynomial",1,{},100,false,-1),
    chip_preset("17-bit polynomial",2,{},100,false,-1),
    chip_preset("Poly5-gated tone",3,{},100,false,-1),
    chip_preset("Poly5-gated Poly4",0,{{CS::PokeyDistortion,4}},100,false,-1),
    chip_preset("Poly5-gated Poly17",0,{{CS::PokeyDistortion,0}},100,false,-1),
    chip_preset("Soft tone",0,{},55,false,-1),
    chip_preset("Soft poly4",1,{},60,false,-1),
};
inline constexpr ChipPreset bank_fme[]={
    chip_preset("Full level tone",0,{},100,false,-1),
    chip_preset("Soft tone (-6 dB)",1,{},100,false,-1),
    chip_preset("Quiet tone (-12 dB)",2,{},100,false,-1),
    chip_preset("Muted tone (-18 dB)",3,{},100,false,-1),
    chip_preset("Tone -3 dB",0,{{CS::FmeLevel,1}},100,false,-1),
    chip_preset("Tone -9 dB",0,{{CS::FmeLevel,3}},100,false,-1),
    chip_preset("Tone -15 dB",0,{{CS::FmeLevel,5}},100,false,-1),
    chip_preset("Tone -21 dB",0,{{CS::FmeLevel,7}},100,false,-1),
};
inline constexpr ChipPreset bank_tia[]={
    chip_preset("Pure tone (auto divider)",0,{},100,false,-1),
    chip_preset("Poly4",1,{},100,false,-1),
    chip_preset("Poly5-gated Poly4",2,{},100,false,-1),
    chip_preset("Poly9",3,{},100,false,-1),
    chip_preset("Poly5",0,{{CS::TiaMode,9}},100,false,-1),
    chip_preset("Divide 31 tone",0,{{CS::TiaMode,6}},100,false,-1),
    chip_preset("Poly5-gated tone",0,{{CS::TiaMode,7}},100,false,-1),
    chip_preset("Poly5 divide 3",0,{{CS::TiaMode,15}},100,false,-1),
};
inline constexpr std::span<const ChipPreset> chip_presets(ChipKind k){
    if(chip_opll(k))return bank_opll;
    if(chip_opl(k))return bank_opl;
    if(chip_fm(k))return bank_fm4;
    if(chip_sid(k))return bank_sid;
    if(chip_scc(k))return bank_scc;
    if(k==ChipKind::Namco163)return bank_waves;
    switch(k){
    case ChipKind::NES:return bank_nes;
    case ChipKind::GameBoy:return bank_gb;
    case ChipKind::PCEngine:return bank_hes;
    case ChipKind::YM2149:return bank_ssg;
    case ChipKind::SN76489:return bank_sn;
    case ChipKind::VRC6:return bank_vrc6;
    case ChipKind::POKEY:return bank_pokey;
    case ChipKind::Sunsoft5B:return bank_fme;
    case ChipKind::TIA:return bank_tia;
    default:return bank_fm4;
    }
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
    struct Voice{int note=-1;unsigned channel=0,velocity=0,patch=0;bool held=false,sustained=false;unsigned pending=0;uint64_t age=0;unsigned program=0;};
    struct Channel{unsigned patch=0,volume=127,expression=127,pan=64,bend=8192;bool sustain=false;};
    std::array<Voice,18> voices_{};
    std::array<Channel,16> channels_{};
    ChipKind kind_;
    unsigned rate_,native_rate_=0,count_=0,initial_patch_;
    float gain_;
    ChipSettings settings_;
    bool mono_=false;
    struct HeldKey{uint64_t age=0;unsigned velocity=0,program=0;bool held=false;};
    std::array<std::array<HeldKey,128>,16> mono_keys_{};
    int mono_slot_=-1;
    bool mono_gate_=false;
    // Hardware reset can produce a DC transient even after all voices stop.
    // Mute only the output; always advance native/resampler state.
    bool panic_muted_=true;
    unsigned param(ChipSetting f,unsigned fallback)const{return settings_.get(kind_,f,fallback);}
    unsigned op_param(unsigned op,unsigned field,unsigned fallback)const{return param(ChipSetting(unsigned(ChipSetting::Op1Multiple)+op*6+field),fallback);}
    const ChipPreset& preset(unsigned program)const{return chip_presets(kind_)[program%chip_presets(kind_).size()];}
    unsigned voice_param(unsigned v,ChipSetting f,unsigned fallback)const{
        return param(f,preset(voices_[v].program).registers.get(kind_,f,fallback));
    }
    bool voice_override(unsigned v,ChipSetting f)const{
        return settings_.values[unsigned(f)]>=0||preset(voices_[v].program).registers.values[unsigned(f)]>=0;
    }
    unsigned voice_op(unsigned v,unsigned op,unsigned field,unsigned fallback)const{return voice_param(v,ChipSetting(unsigned(ChipSetting::Op1Multiple)+op*6+field),fallback);}
    double voice_level(unsigned v)const{return preset(voices_[v].program).level/100.;}
    unsigned voice_wave(unsigned v,unsigned i)const{
        return chip_preset_wave(kind_,preset(voices_[v].program),
            voice_param(v,CS::Wave,voices_[v].patch),settings_.values[unsigned(CS::Wave)]>=0,i);
    }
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
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.*voice_level(v):0.;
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
                if(noise){ssg_mixer_&=~(8u<<v);write(6,voice_param(v,ChipSetting::SsgNoise,voice.channel==9?1+voice.note%31:12));}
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
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.*voice_level(v):0.;
        unsigned vol=unsigned(std::clamp(std::lround(level*15),0l,15l));
        unsigned duty=voice_param(v,ChipSetting::Duty,std::array<unsigned,4>{2,1,0,3}[voice.patch]);
        const auto old_vol=console_volume_[v];console_volume_[v]=vol;
        if(layout_==Layout::NES){
            unsigned base=0x4000+4*v;
            if(v<2){write(base,(duty<<6)|0x30|vol);write(base+1,0);}
            else if(v==2)write(base,0xff);
            else{write(base,0x30|vol);write(base+2,voice_param(v,ChipSetting::ConsoleNoise,voice.note%16));}
            if(on&&vol)nes_enable_|=1u<<v;else nes_enable_&=~(1u<<v);
            write(0x4015,nes_enable_);
            if(on&&vol&&(trigger||!old_vol))write(base+3,0xf8|(v<3?periods_[v]>>8:0));
        }else if(layout_==Layout::GB){
            unsigned base=0xff10+5*v;
            if(v<2){write(base,0);write(base+1,duty<<6);write(base+2,vol<<4);}
            else if(v==2){write(base,on&&vol?0x80:0);write(base+2,vol?((vol>=10?1:vol>=5?2:3)<<5):0);}
            else{write(base+2,vol<<4);write(base+3,(voice_param(v,ChipSetting::GbNoiseShift,voice.note%5+3)<<4)|(voice_param(v,ChipSetting::GbNoiseWidth,0)<<3)|voice_param(v,ChipSetting::ConsoleNoise,voice.note%8));}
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
            if(v>=4)write(0x807,v==5?0x80|voice_param(v,ChipSetting::ConsoleNoise,voice.note%32):0);
        }
    }
    void console_wave(unsigned v){
        if(layout_==Layout::GB&&v==2){
            write(0xff1a,0);
            for(unsigned i=0;i<16;++i){
                auto shape=[&](unsigned x){return settings_.custom_wave?std::min(settings_.wave[x],15u):voice_wave(v,x);};
                write(0xff30+i,(shape(i*2)<<4)|shape(i*2+1));
            }
        }else if(layout_==Layout::HES&&v<5){
            write(0x800,v);write(0x804,0x40);write(0x804,0);
            for(unsigned i=0;i<32;++i){
                unsigned val=settings_.custom_wave?std::min(settings_.wave[i],31u):voice_wave(v,i);
                write(0x806,val);
            }
        }
    }
    unsigned sid_wave(unsigned v)const{
        const auto& voice=voices_[v];
        return voice.channel==9?0x80:voice_param(v,ChipSetting::SidWave,std::array<unsigned,4>{2,4,1,8}[voice.patch])<<4;
    }
    // SID has one physical filter, not one per oscillator. The most
    // recently started note selects its recipe; explicit settings win.
    void sid_filter(unsigned program){
        const auto& recipe=preset(program).registers;
        const auto value=[&](CS field,unsigned fallback){return param(field,recipe.get(kind_,field,fallback));};
        const unsigned mode=value(CS::SidFilter,0),cutoff=value(CS::SidCutoff,mode?1024:0);
        write(0x15,cutoff&7);write(0x16,cutoff>>3);
        write(0x17,(value(CS::SidResonance,0)<<4)|(mode?7:0));
        write(0x18,(mode<<4)|15);
    }
    void sid_controls(unsigned v,bool on){
        const auto& voice=voices_[v];const auto& c=channels_[voice.channel];
        double level=voice.velocity/127.*c.volume/127.*c.expression/127.*voice_level(v);
        unsigned vol=unsigned(std::clamp(std::lround(level*voice_param(v,ChipSetting::SidSustain,15)),0l,15l));
        unsigned base=v*7,pw=voice_param(v,ChipSetting::SidPulse,2048);
        write(base+2,pw&255);write(base+3,pw>>8);
        write(base+5,(voice_param(v,ChipSetting::SidAttack,0)<<4)|voice_param(v,ChipSetting::SidDecay,0));
        write(base+6,(vol<<4)|voice_param(v,ChipSetting::SidRelease,2));
        write(base+4,sid_wave(v)|(on&&(vol||(!voice_param(v,ChipSetting::SidSustain,15)&&level>0))?1:0));
    }
    void scc_controls(unsigned v,bool on){
        const auto& voice=voices_[v];const auto& c=channels_[voice.channel];
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.*voice_level(v):0.;
        write(0xd0+v,unsigned(std::clamp(std::lround(level*15),0l,15l)));
    }
    void scc_wave(unsigned v){
        // SCC D/E share wave RAM. Use a fixed shared wave in standard
        // mode so changing one voice never silently rewrites its neighbor.
        const bool shared=kind_==ChipKind::SCC&&v>=3;
        unsigned bank=kind_==ChipKind::SCC&&v==4?3:v;
        for(unsigned i=0;i<32;++i){
            int val=int(shared?chip_factory_wave(kind_,0,i):settings_.custom_wave?std::min(settings_.wave[i],255u):voice_wave(v,i))-128;
            write(bank*32+i,unsigned(uint8_t(int8_t(val))));
        }
    }
    void opz_key(unsigned v,bool on){
        unsigned p=voices_[v].patch;
        unsigned alg=voice_param(v,ChipSetting::FmAlgorithm,p==0?7:p==3?4:0),fb=voice_param(v,ChipSetting::FmFeedback,p==3?5:0);
        // The core treats register 8 as channel/preset select. It
        // restores envelope parameters, so reapply them before keying.
        write(8,v);
        for(unsigned op=0;op<4;++op)write(0xe0+v+8*op,(voice_op(v,op,4,p==2?8:0)<<4)|voice_op(v,op,5,10));
        write(0x20+v,(on?0x40:0)|(fb<<3)|alg);
    }
    void expansion_controls(unsigned v,bool on){
        auto& voice=voices_[v];auto& c=channels_[voice.channel];
        double level=on?voice.velocity/127.*c.volume/127.*c.expression/127.*voice_level(v):0.;
        unsigned vol=unsigned(std::clamp(std::lround(level*15),0l,15l));
        if(layout_==Layout::TIA){write(v*3+2,vol);}
        else if(layout_==Layout::N163){
            write(0x40+v*8+7,(v==7?0x70:0)|vol);
        }else if(layout_==Layout::FME7){
            // The selected GME core implements tone and logarithmic
            // volume, not envelope/noise. Four level variants.
            unsigned attenuation=unsigned(std::clamp(std::lround(-20*std::log10(std::max(level,1e-8))/3),0l,15l));
            unsigned variant=voice_param(v,ChipSetting::FmeLevel,std::array<unsigned,4>{0,2,4,6}[voice.patch]);
            write(8+v,on&&vol?15-std::min(15u,attenuation+variant):0);
        }else if(layout_==Layout::VRC6){
            unsigned duty=voice_param(v,ChipSetting::Duty,std::array<unsigned,4>{7,3,1,5}[voice.patch]);
            write(v*3,v==2?unsigned(std::lround(level*voice_param(v,ChipSetting::VrcSaw,40))):(duty<<4)|vol);
            write(v*3+2,(on?0x80:0)|(periods_[v]>>8));
        }else{
            unsigned distortion=voice.channel==9?0x80:voice_param(v,ChipSetting::PokeyDistortion,std::array<unsigned,4>{10,12,8,2}[voice.patch])<<4;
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
            unsigned mode=voice_param(v,ChipSetting::TiaMode,std::array<unsigned,4>{4,1,3,8}[voice.patch]);
            unsigned div=unsigned(std::clamp(std::lround(base/hz),1l,32l));
            if(voice.channel==9)mode=voice_param(v,ChipSetting::TiaMode,8);
            if((mode==12||mode==13)&&voice_override(v,ChipSetting::TiaMode))div=unsigned(std::clamp(std::lround(base/(3*hz)),1l,32l));
            if(mode==4&&!voice_override(v,ChipSetting::TiaMode)){
                unsigned alt=unsigned(std::clamp(std::lround(base/(3*hz)),1l,32l));
                if(std::abs(base/(3*alt)-hz)<std::abs(base/div-hz)){mode=12;div=alt;}
            }
            write(v*3,mode);write(v*3+1,div-1);return;
        }
        if(layout_==Layout::N163){
            unsigned n=unsigned(std::clamp(std::lround(hz*15*65536*8*32/1789773.),512l,262143l));
            unsigned base=0x40+v*8;
            write(base,n&255);write(base+2,(n>>8)&255);write(base+4,0xe0|(n>>16));
            write(base+6,settings_.custom_wave?0:voice_param(v,ChipSetting::Wave,voice.patch)*32);return;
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
            else write(0,0xe0|voice_param(v,ChipSetting::SnNoise,4|(voice.note%3)));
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
        double level=std::max(1e-6,voice.velocity/127.*c.volume/127.*c.expression/127.*voice_level(v));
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
            unsigned instrument=preset(voice.program).opll>=0?unsigned(preset(voice.program).opll):inst[p];
            write(0x30+v,(instrument<<4)|vol);return;
        }
        if(layout_==Layout::SID){sid_controls(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(layout_==Layout::SCC){scc_controls(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(is_console()){console_controls(v,!voice.pending&&(voice.held||voice.sustained),false);return;}
        if(is_psg()){psg_volume(v,!voice.pending&&(voice.held||voice.sustained));return;}
        if(is_opl()){
            write(0xc0+reg,((pan&2)?0x10:0)|((pan&1)?0x20:0)|(voice_param(v,ChipSetting::FmFeedback,p==3?6:2)<<1)|voice_param(v,ChipSetting::FmAlgorithm,p==0?1:0));
            for(unsigned op=0;op<2;++op){auto s=opl_slot(v,op);
                write(0x20+s,0x20|voice_op(v,op,0,op==0&&p==2?3:1));
                unsigned tl=op==0?(p==0?63:p==1?12:p==2?18:4):6+attenuation;
                write(0x40+s,std::min(voice_op(v,op,1,tl)+(voice_override(v,ChipSetting(unsigned(ChipSetting::Op1Level)+op*6))?attenuation:0),63u));write(0x60+s,(voice_op(v,op,2,15)<<4)|voice_op(v,op,3,p==2?5:0));
                write(0x80+s,(voice_op(v,op,4,p==2?8:0)<<4)|voice_op(v,op,5,8));write(0xe0+s,0);
            }
        }else{
            unsigned algorithm=voice_param(v,ChipSetting::FmAlgorithm,p==0?7:p==3?4:0),feedback=voice_param(v,ChipSetting::FmFeedback,p==3?5:0);
            if(is_opn()){write(0xb0+reg,algorithm|(feedback<<3));write(0xb4+reg,pan<<6);}
            else if(layout_!=Layout::OPZ)write(0x20+v,algorithm|(feedback<<3)|((pan&2)?0x40:0)|((pan&1)?0x80:0));
            for(unsigned op=0;op<4;++op){
                unsigned slot=is_opn()?reg+op*4:v+op*8;
                unsigned tl=p==0?(op==3?8+attenuation:127):op==3?8+attenuation:p==1?28+op*8:p==2?24+op*6:20+op*8;
                if(p==3&&op==1)tl=12+attenuation;
                unsigned multiple=p==2?(op==0?3:op==1?2:1):p==3&&op==0?2:1;
                unsigned mul=voice_op(v,op,0,multiple),level_reg=voice_op(v,op,1,tl)+(voice_override(v,ChipSetting(unsigned(ChipSetting::Op1Level)+op*6))?attenuation:0);
                unsigned ar=voice_op(v,op,2,31),dr=voice_op(v,op,3,p==2?10:0),sr=(voice_op(v,op,4,p==2?8:0)<<4)|voice_op(v,op,5,10);
                auto extra=[&](unsigned field){return voice_param(v,ChipSetting(unsigned(CS::Op1Detune)+op*5+field),0);};
                const unsigned dtmul=(extra(0)<<4)|mul,rsar=(extra(1)<<6)|ar,d2r=extra(2);
                if(is_opn()){write(0x30+slot,dtmul);write(0x40+slot,std::min(level_reg,127u));write(0x50+slot,rsar);write(0x60+slot,dr);write(0x70+slot,d2r);write(0x80+slot,sr);write(0x90+slot,extra(4));}
                else{write(0x40+slot,dtmul);write(0x60+slot,std::min(level_reg,127u));write(0x80+slot,rsar);write(0xa0+slot,dr);write(0xc0+slot,(extra(3)<<6)|d2r);write(0xe0+slot,sr);}
            }
        }
    }
    void off(unsigned v){key(v,false);voices_[v].held=voices_[v].sustained=voices_[v].pending=false;}
    unsigned mono_voice(unsigned ch,unsigned program)const{
        if((layout_==Layout::SN||is_console())&&(ch==9||preset(program).noise))return count_-1;
        return layout_==Layout::GB&&(settings_.custom_wave||chip_has_factory_wave(preset(program)))?2:0;
    }
    void start_voice(unsigned v,unsigned ch,unsigned note,unsigned velocity,unsigned program){
        if(voices_[v].note>=0)off(v);
        voices_[v]={int(note),ch,velocity,preset(program).base,true,false,key_delay_,++age_,program};
        if(layout_==Layout::SCC)scc_wave(v);
        if(layout_==Layout::SID)sid_filter(program);
        console_wave(v);patch(v);frequency(v,false);key(v,false);
    }
    void select_mono(bool retrigger=false){
        uint64_t best=0;unsigned ch=0,note=0;
        for(unsigned c=0;c<16;++c)for(unsigned n=0;n<128;++n)
            if(mono_keys_[c][n].age>best){best=mono_keys_[c][n].age;ch=c;note=n;}
        if(!best){
            if(mono_gate_)off(unsigned(mono_slot_));
            mono_gate_=false;return;
        }
        const auto& k=mono_keys_[ch][note];
        unsigned slot=mono_voice(ch,k.program);
        if(mono_gate_&&!retrigger&&mono_slot_==int(slot)&&voices_[slot].channel==ch&&voices_[slot].note==int(note))return;
        // Dedicated noise slots are physical voices too. Reset the chip
        // only on slot changes, so no prior tone/release can coexist
        // with percussion. Retain the logical key stack and controllers.
        if(mono_slot_>=0&&mono_slot_!=int(slot))reset_chip();
        mono_slot_=int(slot);mono_gate_=true;
        start_voice(slot,ch,note,k.velocity,k.program);
    }
    void note_on(unsigned ch,unsigned note,unsigned velocity){
        if(mono_){mono_keys_[ch][note]={++age_,velocity,channels_[ch].patch,true};select_mono(true);return;}
        unsigned v=0;
        const bool wave=chip_has_factory_wave(preset(channels_[ch].patch));
        const unsigned tones=kind_==ChipKind::SCC&&wave?3:tone_count_;
        if((layout_==Layout::SN||is_console())&&(ch==9||preset(channels_[ch].patch).noise)){v=count_-1;goto chosen;}
        if(layout_==Layout::GB&&wave){v=2;goto chosen;}
        for(unsigned i=0;i<tones;++i)if(voices_[i].note==int(note)&&voices_[i].channel==ch&&(voices_[i].held||voices_[i].sustained)){v=i;goto chosen;}
        for(unsigned i=0;i<tones;++i)if(voices_[i].note<0){v=i;goto chosen;}
        for(unsigned i=1;i<tones;++i){
            auto active=[](const Voice& x){return x.held||x.sustained;};
            if((active(voices_[v])&&!active(voices_[i]))||(active(voices_[v])==active(voices_[i])&&voices_[i].age<voices_[v].age))v=i;
        }
        chosen:
        start_voice(v,ch,note,velocity,channels_[ch].patch);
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
    ChipInstrument(ChipKind kind,unsigned rate,float gain,unsigned preset=0,ChipSettings settings={},bool monophonic=false):kind_(kind),rate_(rate),initial_patch_(std::min<unsigned>(preset,chip_presets(kind).size()-1)),gain_(gain),settings_(settings),mono_(monophonic){
        if(rate<8000||rate>192000||!std::isfinite(gain)||gain<0||gain>1)throw std::invalid_argument("Invalid chip rate or gain");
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
    unsigned polyphony()const{return mono_?1:count_;}
private:
    void reset_chip(){
        core_->reset();
        if(kind_==ChipKind::OPL3||kind_==ChipKind::YMF289B)write(0x105,1);
        if(kind_==ChipKind::YM2608||kind_==ChipKind::YMF288)write(0x29,0x80);
        if(layout_==Layout::SSG){ssg_mixer_=0x3f;write(7,ssg_mixer_);}
        if(layout_==Layout::NES){nes_enable_=0;write(0x4015,0);write(0x4017,0x40);}
        if(layout_==Layout::GB){gb_pan_=0xff;write(0xff26,0x80);write(0xff24,0x77);write(0xff25,gb_pan_);}
        if(layout_==Layout::HES)write(0x801,0xff);
        if(layout_==Layout::SID){
            unsigned mode=param(ChipSetting::SidFilter,0),cutoff=param(ChipSetting::SidCutoff,mode?1024:0);
            write(0x15,cutoff&7);write(0x16,cutoff>>3);
            write(0x17,(param(ChipSetting::SidResonance,0)<<4)|(mode?7:0));
            write(0x18,(mode<<4)|15);
        }
        if(layout_==Layout::POKEY)write(0xd208,0);
        if(layout_==Layout::FME7)write(7,0x38);
        if(layout_==Layout::N163){
            // Eight channels share the upper half of the 128-byte RAM;
            // four 32-sample, 4-bit waves occupy the lower half; custom uses bank 0.
            for(unsigned p=0;p<4;++p){
                auto sample=[&,p](unsigned i){return p==0&&settings_.custom_wave?std::min(settings_.wave[i],15u):chip_factory_wave(kind_,p,i);};
                for(unsigned i=0;i<16;++i)write(p*16+i,sample(i*2)|(sample(i*2+1)<<4));
            }
            write(0x7f,0x70);
        }
        if(layout_==Layout::OPLL){
            // Original sustained sine patch: quiet modulator, carrier
            // full sine, fast attack/release and held envelope.
            const unsigned data[]={0x20|op_param(0,0,1),0x20|op_param(1,0,1),op_param(0,1,63),param(ChipSetting::FmFeedback,0),
                (op_param(0,2,15)<<4)|op_param(0,3,0),(op_param(1,2,15)<<4)|op_param(1,3,0),
                (op_param(0,4,0)<<4)|op_param(0,5,10),(op_param(1,4,0)<<4)|op_param(1,5,10)};
            for(unsigned i=0;i<8;++i)write(i,data[i]);
        }
        voices_={};console_volume_={};
        history_={};last_={};dc_={};
        // Prime DC removal to the reset DAC idle level.
        if(kind_==ChipKind::YM2612)last_=core_->tick();
    }
public:
    void panic()override{
        reset_chip();mono_keys_={};mono_slot_=-1;mono_gate_=false;panic_muted_=true;
        for(auto& c:channels_)c.sustain=false;
    }
    bool midi(MidiMessage m)override{
        if(!m.valid())return false;
        unsigned ch=m.status&15;auto& c=channels_[ch];
        switch(m.status&0xf0){
        case 0x90:if(m.data2){note_on(ch,m.data1,m.data2);panic_muted_=false;return true;}[[fallthrough]];
        case 0x80:
            if(mono_){
                auto& k=mono_keys_[ch][m.data1];
                if(k.held){k.held=false;if(!c.sustain)k={};select_mono();}
                return true;
            }
            for(unsigned i=0;i<count_;++i){auto& v=voices_[i];if(v.note==int(m.data1)&&v.channel==ch&&v.held){v.held=false;if(c.sustain)v.sustained=true;else off(i);}}return true;
        case 0xc0:c.patch=m.data1%chip_presets(kind_).size();return true;
        case 0xe0:c.bend=m.data1|(m.data2<<7);for(unsigned i=0;i<count_;++i)if(voices_[i].channel==ch&&(voices_[i].held||voices_[i].sustained))frequency(i,!voices_[i].pending);return true;
        case 0xb0:
            if(m.data1==64){
                c.sustain=m.data2>=64;
                if(!c.sustain){
                    if(mono_){for(auto& k:mono_keys_[ch])if(!k.held)k={};select_mono();}
                    else for(unsigned i=0;i<count_;++i)if(voices_[i].channel==ch&&voices_[i].sustained)off(i);
                }return true;
            }
            if(m.data1==120||m.data1==123){
                if(mono_){
                    mono_keys_[ch]={};
                    if(m.data1==120&&mono_slot_>=0&&voices_[unsigned(mono_slot_)].channel==ch){
                        reset_chip();mono_slot_=-1;mono_gate_=false;
                    }
                    select_mono();return true;
                }
                for(unsigned i=0;i<count_;++i)if(voices_[i].note>=0&&voices_[i].channel==ch){off(i);if(m.data1==120){voices_[i].velocity=0;patch(i);}}return true;}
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
            l[i]=panic_muted_?0.f:std::clamp(sinc_.sample(history_[0],center,rate_)*gain_,-1.f,1.f);
            r[i]=panic_muted_?0.f:std::clamp(sinc_.sample(history_[1],center,rate_)*gain_,-1.f,1.f);
        }
        return true;
    }
};
}
