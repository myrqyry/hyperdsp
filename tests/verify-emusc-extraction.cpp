// Feasibility fixture: real upstream effect kernels, no ROM or full synth.
#include "reverb.h"
#include "chorus.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
using namespace EmuSCEffectsProbe;
struct Result {double energy=0,side=0,late=0;unsigned first=0;uint64_t fingerprint=14695981039346656037ULL;};
static Result reverb(unsigned character,unsigned level,unsigned time,unsigned feedback){
    EffectSettings settings;
    settings.set(PatchParam::ReverbCharacter,character);
    settings.set(PatchParam::ReverbLevel,level);
    settings.set(PatchParam::ReverbTime,time);
    settings.set(PatchParam::ReverbDelayFeedback,feedback);
    auto engine=std::make_unique<Reverb>(&settings);engine->update();
    Result result;
    for(unsigned i=0;i<128000;++i){
        float out[2]{};
        engine->process_sample(i==0?.25f:0.f,out);
        if(!std::isfinite(out[0])||!std::isfinite(out[1])||std::abs(out[0])>8||std::abs(out[1])>8)throw 1;
        const double power=double(out[0])*out[0]+double(out[1])*out[1];
        if(!result.first&&power>1e-14)result.first=i+1;
        result.energy+=power;result.side+=std::abs(out[0]-out[1]);if(i>=32000)result.late+=power;
        result.fingerprint^=uint64_t(int64_t(std::llround(out[0]*1e8)));result.fingerprint*=1099511628211ULL;
        result.fingerprint^=uint64_t(int64_t(std::llround(out[1]*1e8)));result.fingerprint*=1099511628211ULL;
    }
    return result;
}
static Result chorus(unsigned level,unsigned send){
    EffectSettings settings;
    settings.set(PatchParam::ChorusLevel,level);
    settings.set(PatchParam::ChorusSendToReverb,send);
    auto engine=std::make_unique<Chorus>(&settings);engine->update();
    Result r;
    for(unsigned i=0;i<64000;++i){
        float out[2]{},to_reverb=0;
        engine->process_sample(.1f*std::sin(i*.0863938f),out,&to_reverb);
        if(!std::isfinite(out[0])||!std::isfinite(out[1])||!std::isfinite(to_reverb))throw 2;
        r.energy+=double(out[0])*out[0]+double(out[1])*out[1];
        r.side+=std::abs(out[0]-out[1]);r.late+=std::abs(to_reverb);
    }
    return r;
}
int main(){
    try{
        std::array<uint64_t,8> signatures{};
        for(unsigned c=0;c<8;++c){
            auto r=reverb(c,64,64,32);
            std::printf("EMUSC_REVERB character=%u energy=%g side=%g first=%u late=%g\n",c,r.energy,r.side,r.first-1,r.late);
            if(r.energy<1e-9||!r.first)return 1;
            for(unsigned j=0;j<c;++j)if(signatures[j]==r.fingerprint)return 2;
            signatures[c]=r.fingerprint;
        }
        const auto base=reverb(4,64,64,0),quiet=reverb(4,32,64,0),off=reverb(4,0,64,0);
        if(off.energy!=0||std::abs(quiet.energy/base.energy-.25)>1e-6)return 3;
        const auto short_delay=reverb(6,64,16,0),long_delay=reverb(6,64,64,0);
        if(long_delay.first<=short_delay.first)return 4;
        const auto dry_send=chorus(64,0),wet_send=chorus(64,64),muted=chorus(0,0);
        std::printf("EMUSC_CHORUS energy=%g side=%g send=%g muted=%g\n",wet_send.energy,wet_send.side,wet_send.late,muted.energy);
        if(dry_send.energy<1||dry_send.side<1||dry_send.late!=0||wet_send.late<1||muted.energy!=0||wet_send.energy!=dry_send.energy)return 5;
        std::puts("EMUSC_EXTRACTION eight distinct responses, level scaling, delay timing, stereo chorus and reverb send passed");
        return 0;
    }catch(...){return 6;}
}
