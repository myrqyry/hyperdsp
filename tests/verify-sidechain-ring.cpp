#include "interop/sidechain_ring.hpp"
#include <algorithm>
#include <cstdio>
#include <vector>
using hyperdsp::SidechainRing;
static bool equal(const std::vector<float>& a,const std::vector<float>& b){
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin());
}
int main(){
    bool ok=true;
    {
        SidechainRing ring;
        std::vector<float> input(480),output(480);
        for(std::size_t i=0;i<input.size();++i)input[i]=float(i)/480.f;
        ok=ok&&ring.write(input.data(),1000,input.size());
        ok=ok&&ring.read(output.data(),output.size(),1000)==input.size()&&equal(input,output);
    }
    {
        SidechainRing ring;
        std::vector<float> old(480,.25f),fresh(480,.75f),output(480);
        const auto fresh_ts=1000+SidechainRing::stale_after_ns+1000;
        ok=ok&&ring.write(old.data(),1000,old.size());
        ok=ok&&ring.write(fresh.data(),fresh_ts,fresh.size());
        ok=ok&&ring.read(output.data(),output.size(),fresh_ts)==fresh.size()&&equal(fresh,output);
    }
    {
        SidechainRing ring;
        std::vector<float> stale(480,.5f),fresh(480,.75f),output(480);
        ok=ok&&ring.write(stale.data(),1000,stale.size());
        ok=ok&&ring.read(output.data(),output.size(),1000+SidechainRing::stale_after_ns+1)==0;
        const auto fresh_ts=2000+SidechainRing::stale_after_ns;
        ok=ok&&ring.write(fresh.data(),fresh_ts,fresh.size());
        ok=ok&&ring.read(output.data(),output.size(),fresh_ts)==fresh.size()&&equal(fresh,output);
    }
    {
        SidechainRing ring;
        std::vector<float> input(SidechainRing::capacity+1,.5f),output(SidechainRing::capacity+1);
        ok=ok&&!ring.write(input.data(),1000,input.size());
        ok=ok&&ring.read(output.data(),output.size(),1000)==0;
        std::vector<float> fresh(480,.75f);
        ok=ok&&ring.write(fresh.data(),2000,fresh.size());
        ok=ok&&ring.read(output.data(),fresh.size(),2000)==fresh.size()&&std::equal(fresh.begin(),fresh.end(),output.begin());
    }
    std::printf("SIDECHAIN_RING pass=%d\n",ok);
    return ok?0:1;
}
