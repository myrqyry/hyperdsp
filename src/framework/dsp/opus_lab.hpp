#pragma once
#include <opus.h>
#include "opus_dred_receiver.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>

namespace hyperdsp {
struct OpusLabSettings {
    int bitrate_kbps=32, bandwidth=0, drop_period=0, drop_burst=1, neural=0;
    bool voice=true, fec=false, bwe=false, dred=false;
    float mix=1.f;
    bool operator==(const OpusLabSettings&) const = default;
};
struct OpusLabStats { uint64_t encoded=0,lost=0,plc=0,fec=0,errors=0,bytes=0,dred=0; };
// 48 kHz mono/stereo, fixed 20-ms frames, one-packet recovery lookahead.
// State and all working storage are prepared on the control thread.
class OpusLab {
    static constexpr unsigned frame=960, max_channels=2, max_delay=frame*5;
    static constexpr unsigned packet_size=4000;
    struct Packet {
        std::array<unsigned char,packet_size> data{};
        int length=0;
        bool lost=false;
    };
    using Encoder=std::unique_ptr<OpusEncoder,decltype(&opus_encoder_destroy)>;
    using Decoder=std::unique_ptr<OpusDecoder,decltype(&opus_decoder_destroy)>;
    Encoder enc_{nullptr,opus_encoder_destroy};
    Decoder dec_{nullptr,opus_decoder_destroy};
    std::unique_ptr<OpusDredReceiver> recovery_;
    OpusLabSettings cfg_;
    unsigned channels_,delay_=0,pos_=0,dry_pos_=0;
    uint64_t sequence_=0;
    bool pending_=false;
    Packet previous_{},current_{};
    std::array<float,frame*max_channels> input_{},wet_{};
    std::array<float,max_delay*max_channels> dry_{};
    OpusLabStats stats_{};
    static void check(int rc){if(rc!=OPUS_OK)throw std::runtime_error(opus_strerror(rc));}
    void finish_frame() noexcept {
        int n=opus_encode_float(enc_.get(),input_.data(),frame,current_.data.data(),packet_size);
        current_.length=std::max(n,0);
        if(n>0){++stats_.encoded;stats_.bytes+=unsigned(n);}
        else ++stats_.errors;
        current_.lost=n<=0||(cfg_.drop_period>0&&
            sequence_%unsigned(cfg_.drop_period)>=unsigned(cfg_.drop_period-cfg_.drop_burst));
        const auto index=sequence_++;
        if(recovery_){
            if(!current_.lost&&!recovery_->submit(index,current_.data.data(),current_.length))++stats_.errors;
            if(index>=3){
                if(!recovery_->render_next(wet_.data()))++stats_.errors;
                auto s=recovery_->stats();
                stats_.lost=s.dred+s.fec+s.plc;stats_.dred=s.dred;stats_.fec=s.fec;stats_.plc=s.plc;
            }else wet_.fill(0);
            return;
        }
        if(pending_){
            int decoded=0;
            if(previous_.lost){
                ++stats_.lost;
                // FEC is only valid from the immediately following received
                // packet, and only when that packet actually carries LBRR.
                if(cfg_.fec&&!current_.lost&&opus_packet_has_lbrr(current_.data.data(),current_.length)==1){
                    decoded=opus_decode_float(dec_.get(),current_.data.data(),current_.length,wet_.data(),frame,1);
                    if(decoded==int(frame))++stats_.fec;
                    else ++stats_.errors;
                }else{
                    decoded=opus_decode_float(dec_.get(),nullptr,0,wet_.data(),frame,0);
                    if(decoded==int(frame))++stats_.plc;
                }
            }else decoded=opus_decode_float(dec_.get(),previous_.data.data(),previous_.length,wet_.data(),frame,0);
            if(decoded!=int(frame)){++stats_.errors;wet_.fill(0);}
        }else wet_.fill(0);
        std::swap(previous_,current_);pending_=true;
    }
public:
    OpusLab(unsigned channels,OpusLabSettings cfg):cfg_(cfg),channels_(channels){
        if(channels<1||channels>2)throw std::invalid_argument("Opus Lab requires mono or stereo");
        cfg_.bitrate_kbps=std::clamp(cfg_.bitrate_kbps,6,256);
        cfg_.bandwidth=std::clamp(cfg_.bandwidth,0,3);
        cfg_.drop_period=cfg_.drop_period<2?0:std::min(cfg_.drop_period,100);
        cfg_.drop_burst=cfg_.drop_period?std::clamp(cfg_.drop_burst,1,cfg_.drop_period-1):0;
        cfg_.neural=cfg_.neural==6||cfg_.neural==7?cfg_.neural:0;
        cfg_.mix=std::isfinite(cfg_.mix)?std::clamp(cfg_.mix,0.f,1.f):1.f;
        int error=0;enc_.reset(opus_encoder_create(48000,int(channels),cfg_.voice?OPUS_APPLICATION_VOIP:OPUS_APPLICATION_AUDIO,&error));check(error);
        dec_.reset(opus_decoder_create(48000,int(channels),&error));check(error);
        check(opus_encoder_ctl(enc_.get(),OPUS_SET_BITRATE(cfg_.bitrate_kbps*1000)));
        check(opus_encoder_ctl(enc_.get(),OPUS_SET_COMPLEXITY(cfg_.dred?10:4)));
        check(opus_encoder_ctl(enc_.get(),OPUS_SET_SIGNAL(cfg_.voice?OPUS_SIGNAL_VOICE:OPUS_SIGNAL_MUSIC)));
        if(cfg_.bandwidth){
            const int bands[]={OPUS_AUTO,OPUS_BANDWIDTH_NARROWBAND,OPUS_BANDWIDTH_WIDEBAND,OPUS_BANDWIDTH_FULLBAND};
            check(opus_encoder_ctl(enc_.get(),OPUS_SET_MAX_BANDWIDTH(bands[cfg_.bandwidth])));
            check(opus_encoder_ctl(enc_.get(),OPUS_SET_BANDWIDTH(bands[cfg_.bandwidth])));
        }
        check(opus_encoder_ctl(enc_.get(),OPUS_SET_INBAND_FEC(cfg_.fec?1:0)));
        check(opus_encoder_ctl(enc_.get(),OPUS_SET_PACKET_LOSS_PERC(cfg_.drop_period?100*cfg_.drop_burst/cfg_.drop_period:0)));
        // Opus 1.6.1 requires decoder complexity >=4 for BWE;
        // deep PLC starts at 5, LACE at 6 and NoLACE at 7.
        // Keep the user's independent enhancement choice intact.
        check(opus_decoder_ctl(dec_.get(),OPUS_SET_COMPLEXITY(std::max(cfg_.neural,cfg_.bwe?4:0))));
        check(opus_decoder_ctl(dec_.get(),OPUS_SET_OSCE_BWE(cfg_.bwe?1:0)));
        int lookahead=0;check(opus_encoder_ctl(enc_.get(),OPUS_GET_LOOKAHEAD(&lookahead)));
        if(lookahead<0||lookahead>int(frame))throw std::runtime_error("Unexpected codec lookahead");
        if(cfg_.dred){
            check(opus_encoder_ctl(enc_.get(),OPUS_SET_DRED_DURATION(16)));
            recovery_=std::make_unique<OpusDredReceiver>(channels,true,cfg_.fec,std::max(5,cfg_.neural),cfg_.bwe);
        }
        delay_=(cfg_.dred?4:2)*frame+unsigned(lookahead);
    }
    unsigned latency_samples()const noexcept{return delay_;}
    unsigned channels()const noexcept{return channels_;}
    OpusLabStats stats()const noexcept{return stats_;}
    void reset() noexcept {
        int e=opus_encoder_ctl(enc_.get(),OPUS_RESET_STATE);
        // RESET_STATE retains parts of SILK's previous extended-mode
        // negotiation. Reinitialize the already allocated decoder for
        // BWE so its first frame matches a fresh stream.
        int d=cfg_.bwe?opus_decoder_init(dec_.get(),48000,int(channels_)):
            opus_decoder_ctl(dec_.get(),OPUS_RESET_STATE);
        if(cfg_.bwe&&d==OPUS_OK)
            d=opus_decoder_ctl(dec_.get(),OPUS_SET_COMPLEXITY(std::max(cfg_.neural,4)));
        if(cfg_.bwe&&d==OPUS_OK)
            d=opus_decoder_ctl(dec_.get(),OPUS_SET_OSCE_BWE(1));
        // Opus 1.6.1 puts dred_duration inside OPUS_ENCODER_RESET_START.
        // Reapply the explicit duration after resetting an epoch.
        if(recovery_){
            recovery_->reset();
            if(e==OPUS_OK)e=opus_encoder_ctl(enc_.get(),OPUS_SET_DRED_DURATION(16));
        }
        sequence_=0;pos_=dry_pos_=0;pending_=false;
        input_.fill(0);wet_.fill(0);dry_.fill(0);stats_={};
        if(e!=OPUS_OK||d!=OPUS_OK)++stats_.errors;
    }
    void process(float* const* data,unsigned count) noexcept {
        if(!data||!data[0]||(channels_==2&&!data[1]))return;
        for(unsigned i=0;i<count;++i){
            for(unsigned c=0;c<channels_;++c){
                float x=data[c][i];if(!std::isfinite(x))x=0;
                auto offset=pos_*channels_+c, dry_offset=dry_pos_*channels_+c;
                input_[offset]=std::clamp(x,-1.f,1.f);
                float dry=dry_[dry_offset];dry_[dry_offset]=x;
                float wet=wet_[offset];if(!std::isfinite(wet))wet=0;
                wet=std::clamp(wet,-1.f,1.f);
                data[c][i]=dry+(wet-dry)*cfg_.mix;
            }
            if(++dry_pos_==delay_)dry_pos_=0;
            if(++pos_==frame){pos_=0;finish_frame();}
        }
    }
};
}
