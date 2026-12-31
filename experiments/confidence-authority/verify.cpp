#include "confidence_authority.hpp"
#include "framework/dsp/modulation_matrix.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <limits>
using namespace hyperdsp;
using hyperdsp::experiment::ConfidenceAuthority;
namespace {
constexpr unsigned quantum=64;
constexpr auto pack(std::uint64_t ms,unsigned value){return (ms<<16)|std::uint64_t(value&65535);}
constexpr float raw(std::uint64_t packet){return float(packet&65535)/65535.f;}
bool near(float a,float b,float eps=1e-4f){return std::abs(a-b)<=eps;}
unsigned failures=0;
void require(bool result,const char* name){
    if(!result){if(failures<20)std::printf("FAIL %s\n",name);++failures;}
}
void advance(ConfidenceAuthority& route,unsigned n){for(unsigned i=0;i<n;++i)route.next();}
void semantics(){
    ConfidenceAuthority r(48000);
    require(r.next()==0&&r.confidence()==0,"uninitialized has no authority");
    r.observe(pack(10,65535),9,true); // future
    advance(r,1000);require(r.confidence()==0,"future timestamp rejected");
    r.observe(pack(10,65535),10,true);advance(r,480);
    require(near(r.next(),1)&&r.confidence()==1,"fresh observation acquired");
    r.observe(pack(10,0),11,true);advance(r,480);
    require(near(r.next(),1),"duplicate timestamp cannot replace value");
    r.observe(pack(9,0),400,true);advance(r,480);
    require(near(r.next(),1),"older packet doesn't replace still-fresh observation");
    r.observe(pack(10,65535),410,true);
    require(r.fresh()&&r.confidence()==1,"400 ms stall below 500 ms is not a dropout");
    r.observe(pack(10,65535),510,true);require(r.fresh(),"expiry inclusive at 500 ms");
    r.observe(pack(10,65535),511,true);require(!r.fresh(),"expiry at 501 ms");
    float prior=r.next();
    for(int i=0;i<48000;++i){
        if(i%480==0)r.observe(pack(10,65535),512+i/48,true);
        float next=r.next();require(next<=prior+1e-7f&&next>=0,"monotonic held-value retreat");prior=next;
    }
    require(prior<.001f,"return near manual base");
    r.observe(pack(10,65535),100,true); // clock regression
    advance(r,480);require(!r.fresh(),"clock regression cannot resurrect old sample");
    r.observe(pack(10,65535),1600,true);advance(r,480);
    require(!r.fresh(),"stale replay cannot reacquire");
    r.observe(pack(1600,0),1600,true);advance(r,480);
    require(r.fresh()&&r.confidence()==1&&r.next()==0,"valid zero retains authority");
    r.observe(pack(1610,65535),1610,true);advance(r,120);
    auto before=r.next();r.observe(pack(1610,65535),1611,false);
    auto after=r.next();require(after<=before&&before-after<.001f,"binding loss freezes in-flight estimate");
    r.observe(pack(1610,65535),1612,true);
    require(!r.fresh(),"removed binding requires genuinely new stamp");
    r.observe(pack(1613,0),1613,true);
    float last=after;
    for(unsigned i=0;i<480;++i){
      float current=r.next();require(current<=last+1e-6f&&current>=0,"valid-zero recovery never overshoots");last=current;
    }
    require(r.fresh()&&r.confidence()==1&&near(last,0),"recovered zero is fresh");
    r.reset();require(r.next()==0&&!r.fresh()&&r.confidence()==0,"route rebinding clears history");
    r.observe(pack(2,32768),2,true);advance(r,480);
    require(r.fresh()&&near(r.next(),raw(pack(2,32768))),"new binding can start with lower timestamp");
}
void freshParity(){
    ConfidenceAuthority candidate(48000);
    ModulationMatrix legacy;
    legacy.configure(0,48000,{6,0,0,1,-.5,10,100,0},true);
    float maxError=0;
    for(unsigned n=0;n<48000;++n){
        if(n%4800==0){
            unsigned value=(n/4800)%3==0?0:((n*7919u)&65535u);
            auto packet=pack(1+n/48,value);
            candidate.observe(packet,1+n/48,true);
            legacy.external_values({raw(packet),0,0,0});
        }
        const auto actual=candidate.next()*-.5f,expected=legacy.next(nullptr,0).sum(0);
        maxError=std::max(maxError,std::abs(actual-expected));
    }
    require(maxError<1e-6f&&candidate.confidence()==1.f,"fresh time-varying values match existing route");
    printf("FRESH_PARITY max_error=%g\n",maxError);
}
struct Result {double sampleLegacy=0,sampleCandidate=0,quantumLegacy=0,quantumCandidate=0;float tail=0;};
Result compare(unsigned rate,float amount,bool jitter=false,int source=6){
    ConfidenceAuthority candidate(rate);
    ModulationMatrix legacy;
    legacy.configure(0,rate,{source,0,0,1,amount,10,100,0},true);
    const unsigned callback=rate/100,sampleEnd=3*rate;
    const float level=raw(pack(1,52428)),base=.5f;
    std::uint64_t packet=0;
    float oldPrev=0,newPrev=0,oldQPrev=0,newQPrev=0;
    double oldSum=0,newSum=0;
    unsigned qCount=0,nextCallback=0,block=0;bool qInDrop=false,drop=false,qualified=false;
    Result result;
    for(unsigned n=0;n<sampleEnd;++n){
        const auto now=std::uint64_t(1)+std::uint64_t(n)*1000/rate;
        if(n==nextCallback){
            static constexpr std::array<unsigned,5> irregular{128,512,240,997,64};
            nextCallback+=jitter?irregular[block++%irregular.size()]:callback;
            // Producer publishes at 100ms cadence independently of callbacks.
            const auto published=1+std::min<std::uint64_t>((now-1)/100,9)*100;
            packet=pack(published,52428);
            auto stamp=packet>>16;
            const bool valid=stamp&&now>=stamp&&now-stamp<=500;
            legacy.external_values({valid?raw(packet):0,0,0,0});
            candidate.observe(packet,now,true);
            drop=n>=rate&&!valid;
        }
        float old=legacy.next(nullptr,0).sum(0);
        float next=candidate.next()*amount;
        require(std::isfinite(next)&&std::abs(next)<=std::abs(amount)+1e-6f,"finite bounded route");
        if(n==rate-1){
            require(near(old,level*amount)&&near(next,old),"established live output matches existing route");
            qualified=true;
        }
        if(drop){
            result.sampleLegacy=std::max(result.sampleLegacy,double(std::abs(old-oldPrev)));
            result.sampleCandidate=std::max(result.sampleCandidate,double(std::abs(next-newPrev)));
            require(std::abs(next)<=std::abs(newPrev)+1e-7f,"signed contribution retreats monotonically");
            const float effective=std::clamp(base+next,0.f,1.f);
            require(amount>=0?effective>=base:effective<=base,"no overshoot across manual baseline");
        }
        oldPrev=old;newPrev=next;
        oldSum+=old;newSum+=next;qInDrop|=drop;
        if(++qCount==quantum){
            float a=float(oldSum/quantum),b=float(newSum/quantum);
            if(qInDrop){
                result.quantumLegacy=std::max(result.quantumLegacy,double(std::abs(a-oldQPrev)));
                result.quantumCandidate=std::max(result.quantumCandidate,double(std::abs(b-newQPrev)));
            }
            oldQPrev=a;newQPrev=b;oldSum=newSum=0;qCount=0;qInDrop=false;
        }
    }
    result.tail=newPrev;
    require(qualified&&candidate.confidence()==0&&result.tail==0,"complete loss reaches exact zero");
    require(result.sampleLegacy>0&&result.sampleCandidate>0&&result.sampleLegacy/result.sampleCandidate>=10,"tenfold sample step reduction vs real linear ramp");
    require(result.quantumLegacy>0&&result.quantumCandidate>0&&result.quantumLegacy/result.quantumCandidate>=10,"tenfold 64-sample quantum reduction");
    printf("DROPOUT %s source=%d rate=%u gain=%g sample_step legacy=%.9g candidate=%.9g ratio=%.2f quantum_step legacy=%.9g candidate=%.9g ratio=%.2f tail=%.6g\n",jitter?"jitter":"fixed",source,rate,amount,result.sampleLegacy,result.sampleCandidate,result.sampleLegacy/result.sampleCandidate,result.quantumLegacy,result.quantumCandidate,result.quantumLegacy/result.quantumCandidate,result.tail);
    return result;
}
void audit(){
    using Begin=void(*)();using End=void(*)(std::uint64_t*,std::uint64_t*);
    auto begin=reinterpret_cast<Begin>(dlsym(RTLD_DEFAULT,"hyperdsp_bench_alloc_begin"));
    auto end=reinterpret_cast<End>(dlsym(RTLD_DEFAULT,"hyperdsp_bench_alloc_end"));
    require(begin&&end,"allocation shim present");
    if(!begin||!end)return;
    std::array<ConfidenceAuthority,4> routes{};
    std::array<float,4> gains{.5f,-.5f,1.f,-1.f};
    double checksum=0;
    begin();
    for(unsigned block=0;block<2500;++block){
        unsigned ms=block*10+1;
        for(unsigned i=0;i<routes.size();++i){
            const unsigned obs=(((block/10+i)*7919u)&65535u);
            routes[i].observe(pack(ms,obs),ms,(block%1800)<900);
        }
        for(unsigned j=0;j<480;++j)for(unsigned i=0;i<routes.size();++i)
            checksum+=routes[i].next()*gains[i];
    }
    std::uint64_t allocs=0,releases=0;end(&allocs,&releases);
    require(allocs==0&&releases==0,"four-route callback simulation no allocation or release");
    printf("ALLOCATION four_routes calls=%u alloc=%llu free=%llu checksum=%.5f sizeof_route=%zu\n",2500*480*4,(unsigned long long)allocs,(unsigned long long)releases,checksum,sizeof(ConfidenceAuthority));
    require(std::isfinite(checksum),"finite audit checksum");
}
}
int main(){
    semantics();freshParity();
    for(unsigned rate:{8000u,44100u,48000u,96000u,192000u})for(float amount:{.5f,-.5f})compare(rate,amount);
    for(int source=6;source<=10;++source)for(float amount:{.5f,-.5f})compare(48000,amount,true,source);
    audit();
    printf("CONFIDENCE_AUTHORITY_PASS=%d failures=%u\n",failures==0,failures);
    return failures?EXIT_FAILURE:EXIT_SUCCESS;
}
