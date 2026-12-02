#include "framework/dsp/opus_dred_receiver.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
using namespace hyperdsp;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(){
    constexpr unsigned frame=960,n=160;
    int error=0;
    auto enc=std::unique_ptr<OpusEncoder,decltype(&opus_encoder_destroy)>(opus_encoder_create(48000,1,OPUS_APPLICATION_VOIP,&error),opus_encoder_destroy);
    CHECK(error==OPUS_OK);
    CHECK(opus_encoder_ctl(enc.get(),OPUS_SET_BITRATE(48000))==OPUS_OK);
    CHECK(opus_encoder_ctl(enc.get(),OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_WIDEBAND))==OPUS_OK);
    CHECK(opus_encoder_ctl(enc.get(),OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE))==OPUS_OK);
    CHECK(opus_encoder_ctl(enc.get(),OPUS_SET_DRED_DURATION(16))==OPUS_OK);
    CHECK(opus_encoder_ctl(enc.get(),OPUS_SET_PACKET_LOSS_PERC(30))==OPUS_OK);
    struct P{std::array<unsigned char,4000> bytes;int size;};
    std::array<P,n> packets;
    std::array<float,frame> in{},out{},plain{};
    for(unsigned k=0;k<n;++k){
        for(unsigned i=0;i<frame;++i){
            double t=(k*frame+i)/48000.;
            in[i]=float((.18+.08*std::sin(t*8.))*std::sin(t*850.+4*std::sin(t*6.))+.09*std::sin(t*2300.)+.04*std::sin(t*3700.));
        }
        packets[k].size=opus_encode_float(enc.get(),in.data(),frame,packets[k].bytes.data(),4000);
        CHECK(packets[k].size>0);
    }
    OpusDredReceiver receiver(1,true),control(1,false);
    CHECK(!receiver.submit(1000,packets[0].bytes.data(),packets[0].size));
    CHECK(!receiver.submit(0,nullptr,0));
    unsigned dropped=0;double delta=0,energy=0;
    auto loss=[](unsigned k){return k>=30&&k%10>=7;};
    for(unsigned k=0;k<n-4;++k){
        // Fill bounded future window deliberately out of order.
        for(unsigned j=k+4;j>=k;--j){
            if(!loss(j)){
                auto& p=packets[j];receiver.submit(j,p.bytes.data(),p.size);control.submit(j,p.bytes.data(),p.size);
            }
            if(j==k)break;
        }
        if(loss(k))++dropped;
        CHECK(receiver.render_next(out.data())&&control.render_next(plain.data()));
        for(unsigned i=0;i<frame;++i){
            CHECK(std::isfinite(out[i])&&std::isfinite(plain[i]));
            if(loss(k)){delta+=double(out[i]-plain[i])*(out[i]-plain[i]);energy+=double(out[i])*out[i];}
        }
    }
    auto stats=receiver.stats();
    CHECK(stats.dred>0&&stats.dred+stats.fec+stats.plc==dropped&&stats.errors==0);
    CHECK(control.stats().dred==0&&delta>1&&energy>1);
    CHECK(!receiver.submit(0,packets[0].bytes.data(),packets[0].size));
    receiver.reset(1000);CHECK(receiver.submit(1000,packets[0].bytes.data(),packets[0].size));
    CHECK(!receiver.submit(1000,packets[0].bytes.data(),packets[0].size));
    CHECK(receiver.render_next(out.data())&&receiver.stats().decoded==1);
    // A BWE-enabled transport decoder must restart with fresh neural
    // and mode-transition state, not crossfade from the previous epoch.
    OpusDredReceiver bwe(1,true,true,5,true),fresh(1,true,true,5,true);
    for(unsigned k=0;k<80;++k){
        CHECK(bwe.submit(k,packets[k].bytes.data(),packets[k].size));
        CHECK(bwe.render_next(out.data()));
    }
    bwe.reset();
    for(unsigned k=0;k<80;++k){
        CHECK(bwe.submit(k,packets[k].bytes.data(),packets[k].size));
        CHECK(fresh.submit(k,packets[k].bytes.data(),packets[k].size));
        CHECK(bwe.render_next(out.data())&&fresh.render_next(plain.data()));
        CHECK(out==plain);
    }
    std::printf("DRED_RECEIVER_PASS lost=%u dred=%llu fec=%llu plc=%llu delta=%g energy=%g\n",dropped,(unsigned long long)stats.dred,(unsigned long long)stats.fec,(unsigned long long)stats.plc,delta,energy);
}
