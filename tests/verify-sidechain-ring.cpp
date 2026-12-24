#include "interop/sidechain_ring.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
using hyperdsp::SidechainRing;
static bool equal(const std::vector<float>& a,const std::vector<float>& b){
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin());
}
int main(){
    bool ok=true;
    constexpr std::uint32_t rate=48000;
    constexpr std::uint64_t packet_duration=480*1'000'000'000ULL/rate;
    {
        SidechainRing ring;
        std::vector<float> input(480),output(480);
        for(std::size_t i=0;i<input.size();++i)input[i]=float(i)/480.f;
        ok=ok&&ring.write(input.data(),1000,rate,0,input.size());
        ok=ok&&ring.read(output.data(),output.size(),1000)==input.size()&&equal(input,output);
    }
    {
        SidechainRing ring;
        std::vector<float> old(480,.25f),fresh(480,.75f),output(480);
        const auto fresh_ts=1000+SidechainRing::stale_after_ns+packet_duration;
        ok=ok&&ring.write(old.data(),1000,rate,0,old.size());
        ok=ok&&ring.write(fresh.data(),fresh_ts,rate,0,fresh.size());
        ok=ok&&ring.read(output.data(),output.size(),fresh_ts)==fresh.size()&&equal(fresh,output);
    }
    {
        SidechainRing ring;
        std::vector<float> stale(480,.5f),fresh(480,.75f),output(480);
        ok=ok&&ring.write(stale.data(),1000,rate,0,stale.size());
        const auto stale_read=1000+SidechainRing::stale_after_ns+packet_duration+1;
        ok=ok&&ring.read(output.data(),output.size(),stale_read)==0;
        const auto fresh_ts=stale_read+1;
        ok=ok&&ring.write(fresh.data(),fresh_ts,rate,0,fresh.size());
        ok=ok&&ring.read(output.data(),output.size(),fresh_ts)==fresh.size()&&equal(fresh,output);
    }
    {
        SidechainRing ring;
        constexpr std::uint64_t packet=1000;
        std::vector<float> input(SidechainRing::capacity,.5f),output(SidechainRing::capacity);
        for(std::size_t pos=0;pos<input.size();pos+=256){
            const auto n=std::min<std::size_t>(256,input.size()-pos);
            ok=ok&&ring.write(input.data()+pos,packet,rate,pos,n);
        }
        const auto first=ring.read(output.data(),4800,packet+100'000'000);
        const auto second=ring.read(output.data()+4800,input.size()-4800,packet+110'000'000);
        ok=ok&&first==4800&&second==input.size()-4800&&std::all_of(output.begin(),output.end(),[](float v){return v==.5f;});
    }
    {
        SidechainRing ring;
        std::vector<float> input(SidechainRing::capacity+1,.5f),output(SidechainRing::capacity+1);
        ok=ok&&!ring.write(input.data(),1000,rate,0,input.size());
        ok=ok&&ring.read(output.data(),output.size(),1000)==0;
        std::vector<float> fresh(480,.75f);
        ok=ok&&ring.write(fresh.data(),2000,rate,0,fresh.size());
        ok=ok&&ring.read(output.data(),fresh.size(),2000)==fresh.size()&&std::equal(fresh.begin(),fresh.end(),output.begin());
    }
    std::printf("SIDECHAIN_RING pass=%d\n",ok);
    return ok?0:1;
}
