#pragma once
#include <opus.h>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace hyperdsp {
struct DredReceiverStats { uint64_t decoded=0,dred=0,fec=0,plc=0,errors=0,rejected=0; };
// Transport-independent receiver for 20-ms Opus payloads. The caller owns
// session identity, RTP sequence extension, jitter deadlines and synchronization.
// Submit and render are serialized on a worker, not on the OBS audio callback.
class OpusDredReceiver {
    static constexpr unsigned frame=960,window=8,max_packet=4000;
    struct Packet {uint64_t seq=0;int size=0;std::array<unsigned char,max_packet> data{};};
    using Decoder=std::unique_ptr<OpusDecoder,decltype(&opus_decoder_destroy)>;
    using DredDecoder=std::unique_ptr<OpusDREDDecoder,decltype(&opus_dred_decoder_destroy)>;
    using Dred=std::unique_ptr<OpusDRED,decltype(&opus_dred_free)>;
    Decoder decoder_{nullptr,opus_decoder_destroy};
    DredDecoder dred_decoder_{nullptr,opus_dred_decoder_destroy};
    Dred dred_{nullptr,opus_dred_free};
    std::array<Packet,window> slots_{};
    const unsigned channels_;
    const bool enable_dred_,enable_fec_,enable_bwe_;
    const int complexity_;
    uint64_t next_=0;
    DredReceiverStats stats_{};
    static void check(int rc){if(rc!=OPUS_OK)throw std::runtime_error(opus_strerror(rc));}
    const Packet* packet(uint64_t seq)const noexcept{
        const auto& p=slots_[seq%window];
        return p.size&&p.seq==seq?&p:nullptr;
    }
public:
    explicit OpusDredReceiver(unsigned channels,bool dred=true,bool fec=true,int complexity=7,bool bwe=false)
        :channels_(channels),enable_dred_(dred),enable_fec_(fec),enable_bwe_(bwe),
         complexity_(std::clamp(std::max(complexity,bwe?4:0),0,10)){
        if(channels!=1&&channels!=2)throw std::invalid_argument("DRED requires mono/stereo");
        int err=0;
        decoder_.reset(opus_decoder_create(48000,int(channels),&err));check(err);
        // Same neural PLC setting with or without DRED, so comparisons isolate
        // received redundancy rather than changing the concealment model.
        check(opus_decoder_ctl(decoder_.get(),OPUS_SET_COMPLEXITY(complexity_)));
        check(opus_decoder_ctl(decoder_.get(),OPUS_SET_OSCE_BWE(bwe?1:0)));
        if(enable_dred_){
            dred_decoder_.reset(opus_dred_decoder_create(&err));check(err);
            dred_.reset(opus_dred_alloc(&err));check(err);
        }
    }
    void reset(uint64_t first=0) noexcept {
        for(auto& p:slots_)p.size=0;
        next_=first;stats_={};
        int rc=enable_bwe_?opus_decoder_init(decoder_.get(),48000,int(channels_)):
            opus_decoder_ctl(decoder_.get(),OPUS_RESET_STATE);
        if(enable_bwe_&&rc==OPUS_OK)rc=opus_decoder_ctl(decoder_.get(),OPUS_SET_COMPLEXITY(complexity_));
        if(enable_bwe_&&rc==OPUS_OK)rc=opus_decoder_ctl(decoder_.get(),OPUS_SET_OSCE_BWE(1));
        if(rc!=OPUS_OK)++stats_.errors;
    }
    DredReceiverStats stats()const noexcept{return stats_;}
    bool submit(uint64_t seq,const unsigned char* data,int len) noexcept {
        if(!data||len<=0||len>int(max_packet)||seq<next_||seq-next_>=window||
            opus_packet_get_nb_samples(data,len,48000)!=int(frame)||packet(seq)){
            ++stats_.rejected;return false;
        }
        const unsigned char* frames[48];opus_int16 sizes[48];
        if(opus_packet_parse(data,len,nullptr,frames,sizes,nullptr)<0){++stats_.rejected;return false;}
        auto& p=slots_[seq%window];p.seq=seq;p.size=len;std::memcpy(p.data.data(),data,len);return true;
    }
    bool render_next(float* pcm) noexcept {
        if(!pcm||next_==UINT64_MAX)return false;
        int n=0;
        if(auto* p=packet(next_)){
            n=opus_decode_float(decoder_.get(),p->data.data(),p->size,pcm,frame,0);
            if(n==int(frame))++stats_.decoded;
        }else{
            const auto* following=packet(next_+1);
            if(enable_fec_&&following&&opus_packet_has_lbrr(following->data.data(),following->size)==1){
                n=opus_decode_float(decoder_.get(),following->data.data(),following->size,pcm,frame,1);
                if(n==int(frame))++stats_.fec;
            }else{
                bool attempted=false;
                if(enable_dred_){
                    for(unsigned distance=1;distance<window&&distance<=UINT64_MAX-next_;++distance){
                        const auto* p=packet(next_+distance);
                        if(!p)continue;
                        const int offset=int(distance*frame);
                        int end=0;
                        const int start=opus_dred_parse(dred_decoder_.get(),dred_.get(),p->data.data(),p->size,offset,48000,&end,0);
                        // Do not call recovery outside the reported coverage.
                        if(start<offset||end>offset-int(frame))continue;
                        attempted=true;
                        n=opus_decoder_dred_decode_float(decoder_.get(),dred_.get(),offset,pcm,frame);
                        if(n==int(frame))++stats_.dred;
                        break;
                    }
                }
                if(!attempted){
                    n=opus_decode_float(decoder_.get(),nullptr,0,pcm,frame,0);
                    if(n==int(frame))++stats_.plc;
                }
            }
        }
        slots_[next_%window].size=0;++next_;
        if(n!=int(frame)){++stats_.errors;std::fill_n(pcm,frame*channels_,0.f);return false;}
        return true;
    }
};
}
