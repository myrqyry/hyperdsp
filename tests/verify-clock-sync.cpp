#include "framework/dsp/clock_sync.hpp"
#include <cstdio>
#include <cmath>
#include <limits>
using namespace hyperdsp;
int main(){
    bool ok=true;
    for(double ppm:{-400.,400.,0.}){
        ClockSync clock;
        ok=clock.prepare(48000,2,1,1000)&&ok;
        std::array<float,480> l{},r{};
        const float* in[]={l.data(),r.data()};
        uint64_t base=1000000000000ULL,previous=0,total=0;
        double tailError=0,sum=0;unsigned n=0;
        for(unsigned block=0;block<15000;++block){
            for(unsigned i=0;i<480;++i){
                l[i]=.4f*std::sin((block*480+i)*.071);r[i]=-.4f*l[i];
            }
            auto ts=base+uint64_t(block*10000000.0*(1+ppm/1e6)+200000.0*std::sin(block*.23));
            auto out=clock.process(in,480,ts);
            ok=ok&&out.valid&&out.frames<=512;
            if(out.frames){
                if(previous)ok=ok&&out.timestamp==previous;
                total+=out.frames;previous=base+total*1000000000ULL/48000;
                for(unsigned i=0;i<out.frames;++i){
                    ok=ok&&std::isfinite(out.data[0][i])&&std::abs(out.data[1][i]+.4f*out.data[0][i])<1e-5;
                    if(block>14000){sum+=out.data[0][i]*out.data[0][i];++n;}
                }
            }
            if(block>14000)tailError=std::max(tailError,std::abs(double(total)-double((block+1)*480)*(1+ppm/1e6)));
        }
        auto d=clock.diagnostics();
        ok=ok&&d.reference_valid&&std::abs(d.reference_ppm-ppm)<5&&
            d.input_frames==7200000&&d.output_frames==total&&
            d.peak_interval_error_ms>0&&d.peak_interval_error_ms<.1;

        auto rms=std::sqrt(sum/n);
        ok=ok&&d.locked&&std::abs(d.correction_ppm-ppm)<35&&tailError<250&&std::abs(rms-.282843)<.003;
        std::printf("CLOCK ppm=%g correction=%g drift=%g error_ms=%g frame_error=%g rms=%g lock=%d\
",ppm,d.correction_ppm,d.drift_ppm,d.error_ms,tailError,rms,d.locked);
        auto reset=clock.process(in,480,base+200000000000ULL);
        ok=ok&&reset.valid&&!clock.diagnostics().locked&&clock.diagnostics().relocks==1&&reset.timestamp==base+200000000000ULL;
        ok=ok&&!clock.process(in,480,0).valid;
        ok=ok&&!clock.process(in,9000,base).valid;
        auto invalid=clock.diagnostics();
        ok=ok&&invalid.invalid_packets==2&&invalid.input_frames==0&&
            !invalid.reference_valid&&invalid.last_reset==ClockSync::ResetReason::invalid_packet;

    }
    // Variable packet sizes, a different rate and every quality setting.
    for(unsigned quality=0;quality<3;++quality){
        ClockSync clock;ok=clock.prepare(44100,1,quality,500)&&ok;
        std::array<float,2048> mono{};mono.fill(.2);const float* p[]={mono.data()};
        uint64_t input=0,output=0,base=2000000000000ULL;
        for(unsigned i=0;i<400;++i){
            unsigned frames=std::array<unsigned,4>{1,257,1024,2048}[i%4];
            auto out=clock.process(p,frames,base+input*1000000000ULL/44100);
            ok=ok&&out.valid&&out.timestamp==base+output*1000000000ULL/44100;
            output+=out.frames;input+=frames;
        }
        ok=ok&&input>=output&&input-output<256;
    }
    // A one-channel interleaved converter already produces planar audio.
    // Its application-owned scratch must not reserve a redundant output plane.
    ClockSync monoScratch;
    ok=ok&&monoScratch.prepare(48000,1,1,1000)&&
        monoScratch.scratchSamples()==ClockSync::max_frames+ClockSync::capacity;
    ClockSync stereoScratch;
    ok=ok&&stereoScratch.prepare(48000,2,1,1000)&&
        stereoScratch.scratchSamples()==2*(ClockSync::max_frames+2*ClockSync::capacity);
    // Verify exact output against a second mono engine receiving explicitly
    // sanitized input, including zero-frame priming and discontinuity reset.
    for(unsigned quality=0;quality<3;++quality){
        ClockSync a,b;ok=ok&&a.prepare(48000,1,quality,1000)&&b.prepare(48000,1,quality,1000);
        std::array<float,8192> dirty{},clean{};
        const float* da[]={dirty.data()},*cb[]={clean.data()};
        uint64_t count=0;
        for(unsigned block=0;block<32;++block){
            unsigned frames=std::array<unsigned,5>{1,120,480,8192,257}[block%5];
            for(unsigned j=0;j<frames;++j){
                clean[j]=dirty[j]=float(std::sin(double(count+j)*.037));
                if(j%37==0){clean[j]=0;dirty[j]=j%2?std::numeric_limits<float>::infinity():std::numeric_limits<float>::quiet_NaN();}
            }
            auto ts=1000000000000ULL+count*1000000000ULL/48000+(block>=16?1000000000ULL:0);
            auto x=a.process(da,frames,ts),y=b.process(cb,frames,ts);
            ok=ok&&x.valid&&y.valid&&x.frames==y.frames&&x.timestamp==y.timestamp;
            if(x.valid&&y.valid&&x.frames==y.frames)for(unsigned j=0;j<x.frames;++j)
                ok=ok&&std::isfinite(x.data[0][j])&&x.data[0][j]==y.data[0][j];
            count+=frames;
        }
        ok=ok&&a.diagnostics().relocks==1&&a.diagnostics().converter_failures==0;
    }
    // Input rate and packet arrival jitter are distinct from the PI correction.
    ClockSync measured;ok=measured.prepare(48000,1,0,100)&&ok;
    std::array<float,480> measurement{};const float* mp[]={measurement.data()};
    for(unsigned i=0;i<1001;++i)
        ok=ok&&measured.process(mp,480,1000000000000ULL+uint64_t(i)*10004000ULL).valid;
    auto md=measured.diagnostics();
    ok=ok&&md.reference_valid&&std::abs(md.reference_ppm-400)<.01&&md.limited&&
        std::abs(md.interval_error_ms-.004)<.00001&&md.input_frames==480480;
    // A regression in reference time is a discontinuity, not an unsigned wrap.
    auto rewind=measured.process(mp,480,1000000000000ULL);
    md=measured.diagnostics();
    ok=ok&&rewind.valid&&md.relocks==1&&md.last_reset==ClockSync::ResetReason::discontinuity&&
        md.input_frames==480&&!md.reference_valid&&md.peak_interval_error_ms==0;
    // Overflowing a packet's timestamp range cannot silently wrap.
    ok=ok&&!measured.process(mp,480,UINT64_MAX-1).valid;
    ok=ok&&measured.diagnostics().invalid_packets==1;
    ClockSync limited;ok=limited.prepare(48000,1,0,100)&&ok;
    std::array<float,480> mono{};const float* p[]={mono.data()};
    for(unsigned i=0;i<3000;++i)ok=limited.process(p,480,1000000000000ULL+uint64_t(i)*10010000ULL).valid&&ok;
    auto cap=limited.diagnostics();ok=ok&&cap.limited&&!cap.locked&&std::abs(cap.correction_ppm-100)<1e-6;
    std::printf("CLOCK_LIMIT correction=%g limited=%d\n",cap.correction_ppm,cap.limited);
    std::printf("CLOCK_CORE_PASS=%d\
",ok);return ok?0:1;
}
