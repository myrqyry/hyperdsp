#include "interop/sidechain_ring.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
using hyperdsp::SidechainRing;
static bool equal(const std::vector<float>& a,const std::vector<float>& b){
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin());
}
static bool all_available(const bool* a,std::size_t n){
    return std::all_of(a,a+n,[](bool v){return v;});
}
int main(){
    bool ok=true;
    constexpr std::uint32_t rate=48000;
    constexpr std::uint64_t packet_duration=480*1'000'000'000ULL/rate;
    auto frames_ns=[](std::uint64_t frames){return frames*1'000'000'000ULL/rate;};
    {
        SidechainRing ring;
        std::vector<float> input(480),output(480);
        auto available=std::make_unique<bool[]>(480);
        for(std::size_t i=0;i<input.size();++i)input[i]=float(i)/480.f;
        ok=ok&&ring.write(input.data(),1000,rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),output.size(),1000,rate)==input.size()
            &&equal(input,output)&&all_available(available.get(),output.size());
    }
    {
        // Stale packet before a fresh covering packet is discarded.
        SidechainRing ring;
        std::vector<float> old(480,.25f),fresh(480,.75f),output(480);
        auto available=std::make_unique<bool[]>(480);
        const auto fresh_ts=1000+SidechainRing::stale_after_ns+packet_duration;
        ok=ok&&ring.write(old.data(),1000,rate,0,old.size());
        ok=ok&&ring.write(fresh.data(),fresh_ts,rate,0,fresh.size());
        ok=ok&&ring.read(output.data(),available.get(),output.size(),fresh_ts,rate)==fresh.size()
            &&equal(fresh,output)&&all_available(available.get(),output.size());
    }
    {
        // Only stale data: no frames are backed, caller falls back.
        SidechainRing ring;
        std::vector<float> stale(480,.5f),fresh(480,.75f),output(480);
        auto available=std::make_unique<bool[]>(480);
        ok=ok&&ring.write(stale.data(),1000,rate,0,stale.size());
        const auto stale_read=1000+SidechainRing::stale_after_ns+packet_duration+1;
        ok=ok&&ring.read(output.data(),available.get(),output.size(),stale_read,rate)==0
            &&!all_available(available.get(),output.size());
        const auto fresh_ts=stale_read+1;
        ok=ok&&ring.write(fresh.data(),fresh_ts,rate,0,fresh.size());
        ok=ok&&ring.read(output.data(),available.get(),output.size(),fresh_ts,rate)==fresh.size()
            &&equal(fresh,output)&&all_available(available.get(),output.size());
    }
    {
        // Alignment offset: sidechain starts 240 frames into the main
        // block. The first half has no data (unavailable, not silent);
        // the second half lands at its true offset, and the remainder
        // is held for the next block at the advancing timestamp.
        SidechainRing ring;
        std::vector<float> input(720),output(480);
        auto available=std::make_unique<bool[]>(480);
        for(std::size_t i=0;i<input.size();++i)input[i]=float(i+1)/720.f;
        const std::uint64_t block_ts=10'000'000'000ULL;
        ok=ok&&ring.write(input.data(),block_ts+frames_ns(240),rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts,rate)==240;
        ok=ok&&std::none_of(available.get(),available.get()+240,[](bool v){return v;})
            &&std::all_of(available.get()+240,available.get()+480,[](bool v){return v;})
            &&std::equal(input.begin(),input.begin()+240,output.begin()+240);
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts+frames_ns(480),rate)==480
            &&std::equal(input.begin()+240,input.end(),output.begin())
            &&all_available(available.get(),output.size());
    }
    {
        // Early sidechain: samples before the block are skipped so the
        // covering remainder starts at frame zero of the main block.
        SidechainRing ring;
        std::vector<float> input(720),output(480);
        auto available=std::make_unique<bool[]>(480);
        for(std::size_t i=0;i<input.size();++i)input[i]=float(i+1)/720.f;
        const std::uint64_t block_ts=10'000'000'000ULL;
        ok=ok&&ring.write(input.data(),block_ts-frames_ns(240),rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts,rate)==480
            &&std::equal(input.begin()+240,input.end(),output.begin())
            &&all_available(available.get(),output.size());
    }
    {
        // Future sidechain is held, not consumed early: two blocks of
        // no data, then the packet lands exactly on its timestamp.
        SidechainRing ring;
        std::vector<float> input(480,.625f),output(480);
        auto available=std::make_unique<bool[]>(480);
        const std::uint64_t block_ts=10'000'000'000ULL;
        ok=ok&&ring.write(input.data(),block_ts+frames_ns(960),rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts,rate)==0;
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts+frames_ns(480),rate)==0;
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts+frames_ns(960),rate)==480
            &&equal(input,output)&&all_available(available.get(),output.size());
    }
    {
        // Lagging delivery (capture after the main filter): the most
        // recent packet inside the stale window drives the block
        // instead of being discarded as past.
        SidechainRing ring;
        std::vector<float> input(480),output(480);
        auto available=std::make_unique<bool[]>(480);
        for(std::size_t i=0;i<input.size();++i)input[i]=float(i+1)/480.f;
        const std::uint64_t block_ts=10'000'000'000ULL;
        ok=ok&&ring.write(input.data(),block_ts-frames_ns(480),rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts,rate)==480
            &&equal(input,output)&&all_available(available.get(),output.size());
        // Consumed: the next block has no data until a new packet.
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts+frames_ns(480),rate)==0;
    }
    {
        // Present-but-silent sidechain: zeros are available data.
        SidechainRing ring;
        std::vector<float> input(480,0.f),output(480,1.f);
        auto available=std::make_unique<bool[]>(480);
        const std::uint64_t block_ts=10'000'000'000ULL;
        ok=ok&&ring.write(input.data(),block_ts,rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),480,block_ts,rate)==480
            &&equal(input,output)&&all_available(available.get(),output.size());
    }
    {
        // Chunked reads with advancing timestamps (the filter reads in
        // 512-frame chunks): an impulse at frame 600 of a 1024-frame
        // block lands in the second chunk at offset 88.
        SidechainRing ring;
        std::vector<float> input(1024,0.f),output(512);
        auto available=std::make_unique<bool[]>(512);
        input[600]=1.f;
        const std::uint64_t block_ts=10'000'000'000ULL;
        ok=ok&&ring.write(input.data(),block_ts,rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),512,block_ts,rate)==512
            &&std::all_of(output.begin(),output.end(),[](float v){return v==0.f;});
        ok=ok&&ring.read(output.data(),available.get(),512,block_ts+frames_ns(512),rate)==512
            &&output[88]==1.f&&all_available(available.get(),output.size());
    }
    {
        SidechainRing ring;
        constexpr std::uint64_t packet=1000;
        std::vector<float> input(SidechainRing::capacity,.5f),output(SidechainRing::capacity);
        auto available=std::make_unique<bool[]>(SidechainRing::capacity);
        for(std::size_t pos=0;pos<input.size();pos+=256){
            const auto n=std::min<std::size_t>(256,input.size()-pos);
            ok=ok&&ring.write(input.data()+pos,packet,rate,pos,n);
        }
        const auto first=ring.read(output.data(),available.get(),4800,packet,rate);
        const auto second=ring.read(output.data()+4800,available.get()+4800,
            input.size()-4800,packet+frames_ns(4800),rate);
        ok=ok&&first==4800&&second==input.size()-4800
            &&std::all_of(output.begin(),output.end(),[](float v){return v==.5f;})
            &&all_available(available.get(),output.size());
    }
    {
        SidechainRing ring;
        std::vector<float> input(SidechainRing::capacity+1,.5f),output(SidechainRing::capacity+1);
        auto available=std::make_unique<bool[]>(SidechainRing::capacity+1);
        ok=ok&&!ring.write(input.data(),1000,rate,0,input.size());
        ok=ok&&ring.read(output.data(),available.get(),output.size(),1000,rate)==0;
        std::vector<float> fresh(480,.75f);
        ok=ok&&ring.write(fresh.data(),2000,rate,0,fresh.size());
        ok=ok&&ring.read(output.data(),available.get(),fresh.size(),2000,rate)==fresh.size()
            &&std::equal(fresh.begin(),fresh.end(),output.begin());
    }
    std::printf("SIDECHAIN_RING pass=%d\n",ok);
    return ok?0:1;
}
