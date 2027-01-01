#include "framework/dsp/chip_instrument.hpp"
#include "framework/dsp/chip_patch_import.hpp"
#include <vector>
#include <cstdio>
#include <cmath>
using namespace hyperdsp;
static std::vector<float> render(ChipInstrument& s,unsigned n,unsigned block){
    std::vector<float> l(n),r(n);
    for(unsigned i=0;i<n;){auto k=std::min(block,n-i);if(!s.render(l.data()+i,r.data()+i,k))throw 1;i+=k;}
    for(float v:l)if(!std::isfinite(v)||std::abs(v)>1.1)throw 2;
    return l;
}
static double rms(const std::vector<float>& a,unsigned start=0){double e=0;for(unsigned i=start;i<a.size();++i)e+=a[i]*a[i];return std::sqrt(e/(a.size()-start));}
static double pitch(const std::vector<float>& a,unsigned rate){
    // Hysteresis: an upward crossing only counts after the signal has
    // been well below zero, so DAC ripple near zero (visible when a
    // high-native-rate chip is rendered at 192 kHz) cannot split a
    // period into spurious crossings.
    unsigned start=rate/4,cross=0;double first=0,last=0,peak=0;
    for(unsigned i=start;i<a.size();++i)peak=std::max(peak,double(std::abs(a[i])));
    bool armed=false;
    for(unsigned i=start+1;i<a.size();++i){
        if(a[i]<-0.25*peak)armed=true;
        if(armed&&a[i-1]<=0&&a[i]>0){
            double t=i-1-double(a[i-1])/(double(a[i])-a[i-1]);
            if(!cross)first=t;last=t;++cross;armed=false;
        }
    }
    return cross>1?(cross-1)*double(rate)/(last-first):0;
}
static std::array<double,2> stereo_rms(ChipInstrument& s,unsigned blocks){
    std::array<float,480> l{},r{};std::array<double,2> e{};
    for(unsigned b=0;b<blocks;++b){
        if(!s.render(l.data(),r.data(),480))throw 3;
        for(unsigned i=0;i<480;++i){
            if(!std::isfinite(l[i])||!std::isfinite(r[i]))throw 4;
            e[0]+=l[i]*l[i];e[1]+=r[i]*r[i];
        }
    }
    for(auto& v:e)v=std::sqrt(v/(480*blocks));return e;
}
static void put32(std::string& bytes,size_t pos,uint32_t v){
    for(unsigned i=0;i<4;++i)bytes[pos+i]=char(v>>(8*i));
}
static std::string vgm_fixture(bool opm){
    std::string data(64,0);data.replace(0,4,"Vgm ");put32(data,8,0x150);
    put32(data,opm?0x30:0x2c,opm?3579545:7670454);
    auto append=[&](std::initializer_list<unsigned> values){for(auto b:values)data+=char(b);};
    auto wr=[&](unsigned r,unsigned v){append({opm?0x54u:0x53u,r,v});};
    for(unsigned op=0;op<4;++op){
        unsigned slot=op*(opm?8:4);
        wr((opm?0x40:0x30)+slot,op+1);
        wr((opm?0x60:0x40)+slot,12+op);
        wr((opm?0x80:0x50)+slot,31);
        wr((opm?0xa0:0x60)+slot,8);
        wr((opm?0xc0:0x70)+slot,3);
        wr((opm?0xe0:0x80)+slot,0x37);
    }
    wr(opm?0x20:0xb0,opm?0xd7:0x17);
    if(!opm)wr(0xb4,0xc0);
    append({0x67,0x66,0,3,0,0,0,0x52,0x28,0xf0});
    if(opm)append({0x54,8,0x78});else append({0x52,0x28,0xf4});
    append({0x61,0x44,0xac});
    if(opm)append({0x54,8,0,0x54,8,0x78});else append({0x52,0x28,4,0x52,0x28,0xf4});
    append({0x66});put32(data,4,uint32_t(data.size()-4));return data;
}
// Panic is all-sounds-off, not merely an envelope release. Some hardware
// cores emit an idle DAC reset transient even after the voices are cleared.
static bool verify_panic_silence(){
    bool ok=true;
    for(unsigned model=0;model<chip_count;++model)for(bool mono:{false,true}){
        ChipInstrument s(ChipKind(model),48000,.6f,0,{},mono);
        s.midi({0x90,69,110});
        const auto before=stereo_rms(s,35);
        s.panic();
        bool quiet=true;
        for(unsigned b=0;b<24;++b){
            const auto level=stereo_rms(s,1);
            quiet&=level[0]==0&&level[1]==0;
        }
        s.midi({0xb0,7,100});
        s.midi({0x90,69,0});
        s.midi({0xe0,0,64});
        const auto controls=stereo_rms(s,1);
        quiet&=controls[0]==0&&controls[1]==0;
        s.midi({0x90,69,110});
        const auto resumed=stereo_rms(s,12);
        s.panic();
        s.midi({0x90,69,110});
        const auto immediate=stereo_rms(s,12);
        const bool passed=quiet&&std::max(before[0],before[1])>.005&&
            std::max(resumed[0],resumed[1])>.005&&std::max(immediate[0],immediate[1])>.005;
        if(!passed)std::printf("CHIP_PANIC_CASE model=%u mono=%d quiet=%d resumed=%g immediate=%g\n",model,mono,quiet,std::max(resumed[0],resumed[1]),std::max(immediate[0],immediate[1]));
        ok&=passed;
    }
    std::printf("CHIP_PANIC_ALL_MODES_PASS=%d\n",ok);
    return ok;
}
int main(){
    if(!verify_panic_silence())return 120;
    for(bool opm:{false,true}){
        auto k=opm?ChipKind::YM2151:ChipKind::YM2612;
        auto fixture=vgm_fixture(opm);std::string error;
        auto patches=import_chip_patches(k,"vgm","Synthetic log",fixture,error);
        if(patches.size()!=1||patches[0].settings.values[unsigned(CS::Op2Multiple)]!=2||
            patches[0].settings.values[unsigned(CS::Op4Decay2)]!=3||patches[0].settings.values[unsigned(CS::FmAlgorithm)]!=7){
            std::printf("VGM_EXTRACT_FAIL %s\n",error.c_str());return 110;
        }
        ChipInstrument chip(k,48000,.6f,0,patches[0].settings);chip.midi({0x90,60,110});
        if(rms(render(chip,12000,317))<.001)return 111;
#ifdef HYPERDSP_VGM_ZLIB
        z_stream z{};std::string packed(1024,'\0');
        if(deflateInit2(&z,Z_BEST_SPEED,Z_DEFLATED,16+MAX_WBITS,8,Z_DEFAULT_STRATEGY)!=Z_OK)return 113;
        z.next_in=reinterpret_cast<Bytef*>(fixture.data());z.avail_in=unsigned(fixture.size());
        z.next_out=reinterpret_cast<Bytef*>(packed.data());z.avail_out=unsigned(packed.size());
        int status=deflate(&z,Z_FINISH);packed.resize(z.total_out);deflateEnd(&z);
        if(status!=Z_STREAM_END)return 114;
        auto gz=import_chip_patches(k,"vgz","Synthetic log",packed,error);
        if(gz.size()!=1||gz[0].settings!=patches[0].settings)return 115;
        packed.pop_back();if(!import_chip_patches(k,"vgz","Truncated gzip",packed,error).empty())return 116;
#endif
        auto wrong=import_chip_patches(opm?ChipKind::YM2612:ChipKind::YM2151,"vgm","Wrong chip",fixture,error);
        if(!wrong.empty())return 117;
        // Keep EOF valid but corrupt the data block's length.
        auto bad=fixture;auto block=bad.find(std::string("\x67\x66",2),64);
        if(block==std::string::npos)return 118;
        put32(bad,block+3,0x70000000);
        if(!import_chip_patches(k,"vgm","Invalid data block",bad,error).empty())return 119;
        fixture.pop_back();if(!import_chip_patches(k,"vgm","Truncated",fixture,error).empty())return 112;
    }

    {
        std::string error;
        std::string tfi(42,0);tfi[0]=7;tfi[1]=2;
        for(unsigned slot=0;slot<4;++slot){
            const unsigned i=2+slot*10;
            tfi[i]=char(slot+1);tfi[i+1]=3;tfi[i+2]=char(12+slot);
            tfi[i+4]=31;tfi[i+5]=8;tfi[i+7]=7;tfi[i+8]=3;
        }
        auto bank=import_chip_patches(ChipKind::YM2612,"tfi","Synthetic",tfi,error);
        if(bank.size()!=1||bank[0].settings.values[unsigned(CS::Op2Multiple)]!=2||
           bank[0].settings.values[unsigned(CS::FmAlgorithm)]!=7||bank[0].approximate){
            std::printf("CHIP_IMPORT missing TFI: %s\n",error.c_str());return 101;
        }
        if(!import_chip_patches(ChipKind::YM2612,"tfi","Bad",tfi.substr(0,41),error).empty()||
           !import_chip_patches(ChipKind::OPL3,"tfi","Wrong chip",tfi,error).empty())return 102;
        const std::string opm="// original test fixture\n@:0 Synthetic A\nLFO: 0 0 0 0 0\nCH: 64 2 7 0 0 120 0\nM1: 31 8 0 7 3 12 0 1 0 0 0\nC1: 31 8 0 7 3 14 0 3 0 0 0\nM2: 31 8 0 7 3 13 0 2 0 0 0\nC2: 31 8 0 7 3 15 0 4 0 0 0\n";
        auto op=import_chip_patches(ChipKind::YM2612,"opm","Synthetic bank",opm,error);
        if(op.size()!=1||op[0].settings!=bank[0].settings||op[0].name!="Synthetic A")return 103;
        // VOPM rows are logical M1,C1,M2,C2; hardware order is M1,M2,C1,C2.
        if(op[0].settings.values[unsigned(CS::Op2Multiple)]!=2||
           op[0].settings.values[unsigned(CS::Op3Multiple)]!=3)return 106;
        auto opmNative=import_chip_patches(ChipKind::YM2151,"opm","Synthetic bank",opm,error);
        if(opmNative.size()!=1||opmNative[0].settings.values[unsigned(CS::Op2Multiple)]!=2)return 106;
        std::string vgi=tfi;vgi.insert(vgi.begin()+2,char(0x21));vgi[4]=7;vgi[8]=char(0x88);
        auto vg=import_chip_patches(ChipKind::YM2612,"vgi","Synthetic",vgi,error);
        if(vg.size()!=1||!vg[0].approximate||vg[0].settings.values[unsigned(CS::Op1Detune)]!=7||
           vg[0].settings.values[unsigned(CS::Op1Decay)]!=8){std::puts("VGI native detune/AM import failed");return 107;}
        // Some MDX converters emit wider slot-mask metadata. It is
        // unsupported, never written to the chip, and must flag partial.
        auto wide=opm;wide.replace(wide.find("120 0"),5,"1976 0");
        auto wideBank=import_chip_patches(ChipKind::YM2151,"opm","Wide mask",wide,error);
        if(wideBank.size()!=1||!wideBank[0].approximate||wideBank[0].settings!=opmNative[0].settings){
            std::puts("OPM wider slot metadata rejected or changed sound settings");return 108;
        }
        if(!import_chip_patches(ChipKind::YM2151,"opm","Empty","// header only",error).empty())return 109;
        if(!import_chip_patches(ChipKind::YM2612,"opm","Broken",opm+"@:1 incomplete\n",error).empty())return 104;
        ChipInstrument a(ChipKind::YM2612,48000,.6f,0,bank[0].settings),b(ChipKind::YM2612,48000,.6f,0,op[0].settings);
        a.midi({0x90,60,110});b.midi({0x90,60,110});
        auto x=render(a,12000,317),y=render(b,12000,1);
        if(x!=y||rms(x)<.001)return 105;
    }
    for(auto k:{ChipKind::GameBoy,ChipKind::PCEngine,ChipKind::SCC,ChipKind::SCCPlus,ChipKind::Namco163}){
        ChipSettings custom,flat;
        const int max=chip_wave_max(k);
        std::array<unsigned,32> samples{},zero{};
        for(unsigned i=0;i<32;++i){samples[i]=i<16?unsigned(max):0;zero[i]=unsigned(max/2);}
        auto encoded=encode_chip_wave(samples);
        if(!decode_chip_wave(k,encoded,custom.wave)||custom.wave!=samples||!decode_chip_wave(k,encode_chip_wave(zero),flat.wave))return 90;
        custom.custom_wave=flat.custom_wave=true;
        std::array<unsigned,32> unchanged=samples;
        if(decode_chip_wave(k,"bad",unchanged)||unchanged!=samples)return 91;
        ChipInstrument a(k,48000,.6f,0,custom,true),b(k,48000,.6f,0,custom,true),c(k,48000,.6f,0,flat,true);
        for(auto* p:{&a,&b,&c})p->midi({0x90,69,110});
        auto x=render(a,24000,317),y=render(b,24000,1),z=render(c,24000,317);
        std::printf("CUSTOM_WAVE chip=%u rms=%g flat=%g exact=%d\n",unsigned(k),rms(x,12000),rms(z,12000),x==y);
        if(x!=y||rms(x,12000)<.005||rms(z,12000)>.001)return 92;
        a.panic();a.midi({0x90,69,110});if(rms(render(a,24000,317),12000)<.005)return 93;
    }

    for(auto chip:{ChipKind::YM2612,ChipKind::YM2151,ChipKind::OPL3,ChipKind::YM3438,ChipKind::YMF276,ChipKind::YM2164,ChipKind::YM3526,ChipKind::YM3812,ChipKind::Y8950,ChipKind::YMF289B,ChipKind::YM2203,ChipKind::YM2608,ChipKind::YM2610,ChipKind::YM2610B,ChipKind::YMF288}){
        ChipInstrument a(chip,48000,.6f,0),b(chip,48000,.6f,0);
        if(!a.midi({0x90,69,110})||!b.midi({0x90,69,110}))return 1;
        auto x=render(a,48000,317),y=render(b,48000,1);
        auto f=pitch(x,48000);
        std::printf("CHIP %u native=%u voices=%u sine_rms=%g pitch=%g exact=%d\n",unsigned(chip),a.native_rate(),a.polyphony(),rms(x,12000),f,x==y);
        if(x!=y||rms(x,12000)<.005||std::abs(f-440)>4)return 2;
        a.midi({0xe0,127,127});auto bent=render(a,48000,480);if(std::abs(pitch(bent,48000)-493.88)>5)return 3;
        a.midi({0xe0,0,64});a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,480),12000)<.005)return 4;
        a.midi({0xb0,64,0});a.panic();
        if(rms(render(a,48000,480),24000)>.0001)return 5;
        a.midi({0xc0,2,0});a.midi({0x90,69,110});auto bell=render(a,48000,317);
        if(rms(bell)<.003||bell==x)return 6;
        // Repeated note-on must re-trigger the hardware phase/envelope,
        // not just leave key-on asserted across both register writes.
        ChipInstrument repeated(chip,48000,.6f,0), fresh(chip,48000,.6f,0);
        repeated.midi({0x90,69,110});render(repeated,12233,317);
        repeated.midi({0x90,69,110});fresh.midi({0x90,69,110});
        auto retrigger=render(repeated,4800,317),initial=render(fresh,4800,317);
        double xy=0,xx=0,yy=0;
        for(unsigned i=2400;i<4800;++i){xy+=retrigger[i]*initial[i];xx+=retrigger[i]*retrigger[i];yy+=initial[i]*initial[i];}
        double correlation=xy/std::sqrt(xx*yy);
        std::printf("CHIP_RETRIGGER %u correlation=%g\n",unsigned(chip),correlation);
        if(correlation<.97)return 10;
        a.panic();a.midi({0xc0,0,0});
        for(unsigned i=0;i<a.polyphony()+2;++i)a.midi({0x90,48+i,100});
        if(rms(render(a,24000,480),6000)<.005)return 7;
        a.panic();if(rms(render(a,48000,480),24000)>.0001)return 8;
        for(unsigned patch=0;patch<4;++patch){
            ChipInstrument c(chip,48000,.6f,patch);
            c.midi({0x90,60,110});auto e=stereo_rms(c,30);
            if(e[0]<.002||e[1]<.002)return 11;
        }
        ChipInstrument pan(chip,48000,.6f,0);
        pan.midi({0xb0,10,0});pan.midi({0x90,69,110});stereo_rms(pan,30);
        auto left=stereo_rms(pan,20);
        pan.midi({0xb0,10,127});stereo_rms(pan,30);
        auto right=stereo_rms(pan,20);
        if(chip_hardware_stereo(chip)){if(left[0]<.005||left[1]>.001||right[1]<.005||right[0]>.001)return 12;}else if(left[0]<.005||std::abs(left[0]-left[1])>.000001||std::abs(right[0]-right[1])>.000001)return 12;
        pan.midi({0x80,69,0});stereo_rms(pan,100);auto released=stereo_rms(pan,30);
        if(released[0]>.001||released[1]>.001)return 13;
        std::printf("CHIP_PAN %u left=%g,%g right=%g,%g release=%g,%g\n",unsigned(chip),left[0],left[1],right[0],right[1],released[0],released[1]);
        for(unsigned rate:{44100u,96000u,192000u}){ChipInstrument c(chip,rate,.6f,0);c.midi({0x90,69,110});auto z=render(c,rate,257);if(std::abs(pitch(z,rate)-440)>4)return 9;}
    }
    for(auto chip:{ChipKind::YM2149,ChipKind::SN76489}){
        ChipInstrument a(chip,48000,.6f),b(chip,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        double f=pitch(x,48000);
        std::printf("PSG %u native=%u voices=%u rms=%g pitch=%g exact=%d\n",unsigned(chip),a.native_rate(),a.polyphony(),rms(x,12000),f,x==y);
        double expected=chip==ChipKind::YM2149?250000./(2*std::round(250000./880)):223721./(2*std::round(223721./880));
        if(x!=y||rms(x,12000)<.003||std::abs(f-expected)>.2)return 14;
        a.midi({0xe0,127,127});
        if(std::abs(pitch(render(a,48000,480),48000)-493.88)>5)return 15;
        a.midi({0x80,69,0});if(rms(render(a,48000,317),24000)>.0001)return 16;
        a.midi({0x99,36,110});if(rms(render(a,48000,317),12000)<.003)return 17;
        a.panic();if(rms(render(a,48000,317),24000)>.0001)return 18;
    }
    for(auto chip:{ChipKind::NES,ChipKind::GameBoy,ChipKind::PCEngine}){
        ChipInstrument a(chip,48000,.6f),b(chip,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        double f=pitch(x,48000);
        std::printf("CONSOLE %u rate=%u voices=%u rms=%g pitch=%g exact=%d\n",unsigned(chip),a.native_rate(),a.polyphony(),rms(x,12000),f,x==y);
        double expected=chip==ChipKind::NES?1789773./(16*254):chip==ChipKind::GameBoy?131072./298:7159090./(64*254);
        if(x!=y||rms(x,12000)<.003||std::abs(f-expected)>.06)return 19;
        a.midi({0xe0,127,127});double bend=pitch(render(a,48000,480),48000);
        if(std::abs(bend-493.88)>8)return 20;
        a.midi({0x80,69,0});if(rms(render(a,48000,317),24000)>.001)return 21;
        ChipInstrument control(chip,48000,.6f);
        control.midi({0x90,69,110});auto before=stereo_rms(control,40);
        control.midi({0xb0,7,0});stereo_rms(control,40);auto muted=stereo_rms(control,20);
        control.midi({0xb0,7,127});auto restored=stereo_rms(control,40);
        std::printf("CONSOLE_VOLUME %u before=%g mute=%g restored=%g\n",unsigned(chip),before[0],muted[0],restored[0]);
        if(muted[0]>.001||restored[0]<.003)return 25;
        if(chip_hardware_stereo(chip)){
            control.midi({0xb0,10,0});stereo_rms(control,30);auto left=stereo_rms(control,20);
            control.midi({0xb0,10,127});stereo_rms(control,30);auto right=stereo_rms(control,20);
            if(left[0]<.003||left[1]>.001||right[1]<.003||right[0]>.001)return 26;
        }
        a.panic();a.midi({0x99,36,110});double noise=rms(render(a,48000,317),12000);
        std::printf("CONSOLE_NOISE %u rms=%g\n",unsigned(chip),noise);
        if(noise<.003)return 22;
        a.panic();if(rms(render(a,48000,317),24000)>.001)return 23;
        // Fill the melodic slots in order, then mute all but the most
        // recently allocated channel to verify the triangle/wave hardware.
        a.panic();
        for(unsigned i=0;i<a.polyphony()-1;++i)a.midi({0x90+i,60+i,110});
        for(unsigned i=0;i<a.polyphony()-2;++i)a.midi({0x80+i,60+i,0});
        double last=rms(render(a,48000,317),12000);
        std::printf("CONSOLE_LAST_MELODIC %u rms=%g\n",unsigned(chip),last);
        if(last<.003)return 24;
    }
    for(auto chip:{ChipKind::SID6581,ChipKind::SID8580,ChipKind::SID6581NTSC,ChipKind::SID8580NTSC,ChipKind::SCC,ChipKind::SCCPlus}){
        ChipInstrument a(chip,48000,.6f),b(chip,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        const bool sid=unsigned(chip)<unsigned(ChipKind::SCC);
        double clock=chip==ChipKind::SID6581NTSC||chip==ChipKind::SID8580NTSC?1022727:985248;
        double expected=sid?clock*std::round(440.0*16777216/clock)/16777216:3579545./(32*std::round(3579545./(32*440)));
        double f=pitch(x,48000);
        std::printf("SID_SCC %u voices=%u rms=%g pitch=%.6f expected=%.6f exact=%d\n",unsigned(chip),a.polyphony(),rms(x,12000),f,expected,x==y);
        double maxerr=0,err=0;unsigned first=0;for(unsigned i=0;i<x.size();++i){double diff=std::abs(x[i]-y[i]);if(diff&&!first)first=i;maxerr=std::max(maxerr,diff);err+=diff*diff;}std::printf("SID_DIFF first=%u max=%g rms=%g\n",first,maxerr,std::sqrt(err/x.size()));
        if(x!=y||rms(x,12000)<.003||std::abs(f-expected)>.2)return 27;
        a.midi({0xe0,127,127});
        double bent=440*std::exp2((8191./4096)/12);
        double bent_expected=sid?clock*std::round(bent*16777216/clock)/16777216:3579545./(32*std::round(3579545./(32*bent)));
        if(std::abs(pitch(render(a,48000,480),48000)-bent_expected)>.25)return 28;
        a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,317),12000)<.003)return 29;
        a.midi({0xb0,64,0});if(rms(render(a,48000,317),36000)>.001)return 30;
        a.panic();if(rms(render(a,48000,317),24000)>.001)return 31;
        for(unsigned p=0;p<4;++p){
            ChipInstrument c(chip,48000,.6f,p);c.midi({0x90,60,110});
            if(rms(render(c,24000,317),12000)<.002)return 32;
        }
        a.panic();for(unsigned v=0;v<a.polyphony();++v)a.midi({0x90+v,60+v,110});
        for(unsigned v=0;v+1<a.polyphony();++v)a.midi({0x80+v,60+v,0});
        if(rms(render(a,48000,317),12000)<.003)return 33;
    }
    for(auto chip:{ChipKind::YM2413,ChipKind::YM2423,ChipKind::YMF281,ChipKind::VRC7,ChipKind::YM2414}){
        ChipInstrument a(chip,48000,.6f),b(chip,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        double f=pitch(x,48000);
        std::printf("OPLL_OPZ %u voices=%u rms=%g pitch=%.6f exact=%d\n",unsigned(chip),a.polyphony(),rms(x,12000),f,x==y);
        if(x!=y||rms(x,12000)<.003||std::abs(f-440)>4)return 34;
        a.midi({0xe0,127,127});
        if(std::abs(pitch(render(a,48000,480),48000)-493.87)>5)return 35;
        a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,317),12000)<.003)return 36;
        a.midi({0xb0,64,0});if(rms(render(a,96000,317),72000)>.001)return 37;
        a.panic();if(rms(render(a,48000,317),24000)>.001)return 38;
        for(unsigned p=0;p<4;++p){
            ChipInstrument c(chip,48000,.6f,p);c.midi({0x90,60,110});
            if(rms(render(c,24000,317))<.002)return 39;
        }
        a.panic();for(unsigned v=0;v<a.polyphony();++v)a.midi({0x90+v,60+v,110});
        for(unsigned v=0;v+1<a.polyphony();++v)a.midi({0x80+v,60+v,0});
        if(rms(render(a,48000,317),24000)<.003)return 40;
    }
    for(auto chip:{ChipKind::VRC6,ChipKind::POKEY}){
        ChipInstrument a(chip,48000,.6f),b(chip,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        double divisor=chip==ChipKind::VRC6?16:56;
        double expected=1789773./(divisor*std::round(1789773./(divisor*440)));
        double f=pitch(x,48000);
        std::printf("EXPANSION %u voices=%u rms=%g pitch=%.6f expected=%.6f exact=%d\n",unsigned(chip),a.polyphony(),rms(x,12000),f,expected,x==y);
        if(x!=y||rms(x,12000)<.003||std::abs(f-expected)>.1)return 41;
        a.midi({0xe0,127,127});
        double hz=440*std::exp2((8191./4096)/12);
        double bend=1789773./(divisor*std::round(1789773./(divisor*hz)));
        if(std::abs(pitch(render(a,48000,317),48000)-bend)>.2)return 42;
        a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,317),12000)<.003)return 43;
        a.midi({0xb0,64,0});if(rms(render(a,48000,317),24000)>.001)return 44;
        a.panic();if(rms(render(a,48000,317),24000)>.001)return 45;
        for(unsigned p=0;p<4;++p){
            ChipInstrument c(chip,48000,.6f,p);c.midi({0x90,60,110});
            if(rms(render(c,24000,317),12000)<.002)return 46;
        }
        a.panic();for(unsigned v=0;v<a.polyphony();++v)a.midi({0x90+v,60+v,110});
        for(unsigned v=0;v+1<a.polyphony();++v)a.midi({0x80+v,60+v,0});
        double last=rms(render(a,48000,317),24000);
        std::printf("EXPANSION_LAST %u rms=%g\n",unsigned(chip),last);
        if(last<.003)return 47;
        if(chip==ChipKind::POKEY){
            a.panic();a.midi({0x99,36,110});
            if(rms(render(a,48000,317),24000)<.003)return 48;
        }
    }
    for(auto chip:{ChipKind::Namco163,ChipKind::Sunsoft5B}){
        ChipInstrument a(chip,48000,.6f),b(chip,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        double hz=440,clock=1789773.;
        double expected=chip==ChipKind::Namco163?clock*std::round(hz*15*65536*8*32/clock)/(15*65536*8*32):clock/(32*std::round(clock/(32*hz)));
        double f=pitch(x,48000);
        std::printf("N163_5B %u voices=%u rms=%g pitch=%.6f expected=%.6f exact=%d\n",unsigned(chip),a.polyphony(),rms(x,12000),f,expected,x==y);
        if(x!=y||rms(x,12000)<.003||std::abs(f-expected)>.4)return 49;
        a.midi({0xe0,127,127});hz*=std::exp2((8191./4096)/12);
        expected=chip==ChipKind::Namco163?clock*std::round(hz*15*65536*8*32/clock)/(15*65536*8*32):clock/(32*std::round(clock/(32*hz)));
        if(std::abs(pitch(render(a,48000,317),48000)-expected)>.4)return 50;
        a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,317),12000)<.003)return 51;
        a.midi({0xb0,64,0});if(rms(render(a,48000,317),24000)>.001)return 52;
        a.panic();if(rms(render(a,48000,317),24000)>.001)return 53;
        for(unsigned p=0;p<4;++p){
            ChipInstrument c(chip,48000,.6f,p);c.midi({0x90,60,110});
            if(rms(render(c,24000,317),12000)<.002)return 54;
        }
        a.panic();for(unsigned v=0;v<a.polyphony();++v)a.midi({0x90+v,60+v,110});
        for(unsigned v=0;v+1<a.polyphony();++v)a.midi({0x80+v,60+v,0});
        if(rms(render(a,48000,317),24000)<.003)return 55;
    }
    {
        ChipInstrument a(ChipKind::TIA,48000,.6f),b(ChipKind::TIA,48000,.6f);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        auto x=render(a,48000,317),y=render(b,48000,1);
        double expected=3579545./(228*3*12),f=pitch(x,48000);
        std::printf("TIA voices=%u rms=%g pitch=%.6f expected=%.6f exact=%d\n",a.polyphony(),rms(x,12000),f,expected,x==y);
        if(x!=y||rms(x,12000)<.003||std::abs(f-expected)>.5)return 56;
        a.midi({0xe0,127,127});
        if(std::abs(pitch(render(a,48000,317),48000)-3579545./(228*32))>.5)return 57;
        a.midi({0xb0,64,127});a.midi({0x80,69,0});
        if(rms(render(a,48000,317),12000)<.003)return 58;
        a.midi({0xb0,64,0});if(rms(render(a,48000,317),24000)>.001)return 59;
        for(unsigned p=0;p<4;++p){
            ChipInstrument c(ChipKind::TIA,48000,.6f,p);c.midi({0x90,60,110});
            if(rms(render(c,48000,317),12000)<.002)return 60;
        }
        a.panic();a.midi({0x90,69,110});a.midi({0x91,72,110});a.midi({0x80,69,0});
        if(rms(render(a,48000,317),24000)<.003)return 61;
        a.panic();if(rms(render(a,48000,317),24000)>.001)return 62;
    }
    // Register overrides must change actual synthesized audio, not merely UI.
    for(unsigned i=0;i<chip_count;++i){
        auto k=ChipKind(i);ChipSettings settings;
        ChipSetting field=ChipSetting::FmFeedback;unsigned preset=3;int value=0;
        if(chip_sid(k)){field=ChipSetting::SidPulse;value=512;preset=1;}
        else if(chip_opll(k)){field=ChipSetting::Op2Multiple;value=2;preset=0;}
        else if(chip_scc(k)||k==ChipKind::PCEngine||k==ChipKind::Namco163){field=ChipSetting::Wave;value=1;preset=0;}
        else if(k==ChipKind::NES||k==ChipKind::GameBoy||k==ChipKind::VRC6){field=ChipSetting::Duty;value=0;preset=0;}
        else if(k==ChipKind::YM2149){field=ChipSetting::SsgNoise;value=3;preset=2;}
        else if(k==ChipKind::SN76489){field=ChipSetting::SnNoise;value=0;preset=0;}
        else if(k==ChipKind::POKEY){field=ChipSetting::PokeyDistortion;value=12;preset=0;}
        else if(k==ChipKind::Sunsoft5B){field=ChipSetting::FmeLevel;value=4;preset=0;}
        else if(k==ChipKind::TIA){field=ChipSetting::TiaMode;value=1;preset=0;}
        if(chip_setting_max(k,field)<value)return 63;
        settings.set(field,value);
        ChipInstrument a(k,48000,.6f,preset),b(k,48000,.6f,preset,settings),c(k,48000,.6f,preset,settings);
        unsigned status=k==ChipKind::SN76489?0x99:0x90;
        a.midi({status,69,110});b.midi({status,69,110});c.midi({status,69,110});
        auto x=render(a,24000,317),y=render(b,24000,317),z=render(c,24000,1);
        double diff=0;for(unsigned j=0;j<x.size();++j)diff+=(x[j]-y[j])*(x[j]-y[j]);
        diff=std::sqrt(diff/x.size());
        std::printf("CHIP_SETTINGS %u field=%u delta=%g rms=%g exact=%d\n",i,unsigned(field),diff,rms(y),y==z);
        if(y!=z||diff<.0005||rms(y)<.001)return 64;
        b.panic();if(rms(render(b,24000,317),12000)>.001)return 65;
    }
    {
        ChipSettings octave;octave.set(ChipSetting::Op4Multiple,2);
        ChipInstrument fm(ChipKind::YM2612,48000,.6f,0,octave);
        fm.midi({0x90,69,110});double f=pitch(render(fm,48000,317),48000);
        std::printf("CHIP_FM_MULTIPLE pitch=%g\n",f);if(std::abs(f-880)>5)return 66;
        ChipSettings low,high;
        low.set(ChipSetting::SidFilter,1);low.set(ChipSetting::SidCutoff,0);
        high.set(ChipSetting::SidFilter,1);high.set(ChipSetting::SidCutoff,2047);
        ChipInstrument a(ChipKind::SID8580,48000,.6f,0,low),b(ChipKind::SID8580,48000,.6f,0,high);
        a.midi({0x90,69,110});b.midi({0x90,69,110});
        double l=rms(render(a,48000,317),12000);
        auto samples=render(b,48000,317);double h=rms(samples,12000);
        ChipInstrument c(ChipKind::SID8580,48000,.6f,0,high);
        c.midi({0x90,69,110});if(render(c,48000,1)!=samples)return 67;
        std::printf("CHIP_SID_FILTER low=%g high=%g\n",l,h);if(h<.005||l>h*.5)return 67;
        ChipSettings bounds;bounds.set(ChipSetting::Op1Attack,999);
        if(bounds.get(ChipKind::YM2612,ChipSetting::Op1Attack,0)!=31||bounds.get(ChipKind::OPL3,ChipSetting::Op1Attack,0)!=15||bounds.get(ChipKind::SID6581,ChipSetting::Op1Attack,3)!=3)return 68;
    }
    if(std::size(bank_sid)!=18||std::size(bank_fm4)!=17||std::size(bank_opl)!=16||std::size(bank_gb)!=14||std::size(bank_hes)!=14||chip_presets(ChipKind::SCC).size()!=12||chip_presets(ChipKind::SCCPlus).size()!=12||chip_presets(ChipKind::Namco163).size()!=8||std::size(bank_vrc6)!=10){std::puts("Missing modern factory patches");return 72;}
    // The SID's one physical filter is shared by all voices. A factory
    // recipe must actually program it; explicit settings still win.
    for(auto k:{ChipKind::SID6581,ChipKind::SID8580,ChipKind::SID6581NTSC,ChipKind::SID8580NTSC}){
        for(unsigned program:{12u,13u,14u,15u,16u,17u}){
            const auto& recipe=bank_sid[program].registers;
            ChipSettings explicit_filter,bypass;
            for(auto field:{CS::SidFilter,CS::SidCutoff,CS::SidResonance})
                explicit_filter.set(field,recipe.values[unsigned(field)]);
            bypass.set(CS::SidFilter,0);
            ChipInstrument a(k,48000,.6f,program),b(k,48000,.6f,0),c(k,48000,.6f,program,explicit_filter),d(k,48000,.6f,program,bypass);
            b.midi({0xc0,program,0});
            for(auto* synth:{&a,&b,&c,&d})synth->midi({0x90,60,110});
            auto x=render(a,12000,317),y=render(b,12000,1),z=render(c,12000,317),dry=render(d,12000,317);
            double delta=0;for(unsigned i=0;i<x.size();++i)delta+=std::pow(x[i]-dry[i],2);
            delta=std::sqrt(delta/x.size());
            if(x!=y||x!=z||delta<.0001){
                std::printf("SID_FACTORY_FILTER_FAIL chip=%u program=%u delta=%g explicit=%d midi=%d\n",unsigned(k),program,delta,x==z,x==y);return 73;
            }
        }
    }
    // Factory tables reach the real hardware RAM, with the same sound
    // as a manually copied wave, and explicit user choices override them.
    for(auto k:{ChipKind::GameBoy,ChipKind::PCEngine,ChipKind::SCC,ChipKind::SCCPlus}){
        const unsigned first=k==ChipKind::GameBoy||k==ChipKind::PCEngine?10:8;
        for(unsigned program=first;program<first+4;++program){
            const auto& recipe=chip_presets(k)[program];
            ChipSettings copy,flat,shape;
            copy.custom_wave=flat.custom_wave=true;
            shape.set(CS::Wave,2);
            for(unsigned i=0;i<32;++i){
                copy.wave[i]=chip_preset_wave(k,recipe,recipe.base,false,i);
                flat.wave[i]=unsigned(chip_wave_max(k)/2);
                if(copy.wave[i]>unsigned(chip_wave_max(k)))return 74;
            }
            ChipInstrument a(k,48000,.6f,program),b(k,48000,.6f,program,copy),c(k,48000,.6f,program,flat),d(k,48000,.6f,program,shape);
            for(auto* synth:{&a,&b,&c,&d})synth->midi({0x90,60,110});
            auto x=render(a,12000,317),y=render(b,12000,1),z=render(c,12000,317),w=render(d,12000,317);
            double delta=0;for(unsigned i=0;i<x.size();++i)delta+=std::pow(x[i]-w[i],2);
            delta=std::sqrt(delta/x.size());
            std::printf("FACTORY_WAVE chip=%u program=%u rms=%g copy=%d flat=%g override_delta=%g\n",unsigned(k),program,rms(x),x==y,rms(z,6000),delta);
            if(x!=y||rms(x)<.0005||rms(z,6000)>.001||delta<.0001)return 74;
        }
    }
    unsigned entries=0;
    for(unsigned i=0;i<chip_count;++i){
        auto k=ChipKind(i);auto bank=chip_presets(k);
        if(bank.size()<8||bank.size()>128)return 69;
        entries+=bank.size();
        std::vector<std::vector<float>> sounds;
        for(unsigned program=0;program<bank.size();++program){
            ChipInstrument a(k,48000,.6f,program),b(k,48000,.6f,0);
            b.midi({0xc0,program,0});
            a.midi({0x90,60,110});b.midi({0x90,60,110});
            auto x=render(a,12000,317),y=render(b,12000,1);
            if(x!=y||rms(x)<.0005){
                std::printf("BANK_FAIL chip=%u program=%u label=%s rms=%g exact=%d\n",i,program,bank[program].name,rms(x),x==y);return 70;
            }
            if(program>=4)for(unsigned old=0;old<sounds.size();++old){
                if(sounds[old]==x){std::printf("BANK_DUP chip=%u program=%u old=%u\n",i,program,old);return 71;}
            }
            sounds.push_back(std::move(x));
        }
        std::printf("CHIP_BANK %u programs=%zu\n",i,bank.size());
    }
    std::printf("CHIP_BANK_TOTAL %u\n",entries);
}
