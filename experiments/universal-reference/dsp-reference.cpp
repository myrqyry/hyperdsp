#include "framework/dsp/color.hpp"
#include <universal/number/fixpnt/core.hpp>
#include <universal/number/quire/quire.hpp>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <bit>
using namespace sw::universal;
using namespace hyperdsp;
template<unsigned B> bool test_quant() {
    constexpr int scale=1<<(B-1);
    using Q=fixpnt<B,B-1,Saturate,uint32_t>;
    hyperdsp::Color effect; ColorSettings s; s.mode=ColorMode::Crush;s.bits=B;s.reduce=1;
    effect.reset(48000,s);
    unsigned mismatch=0,tie_diff=0,other_diff=0, count=0;
    auto check=[&](float v,bool tie) {
        float actual=v; float* p[]={&actual};effect.process(p,1,1);
        const double z=double(v)*scale;
        const double rounded=std::copysign(std::floor(std::abs(z)+.5),z);
        const float expected=float(std::clamp(rounded,double(-scale),double(scale-1))/scale);
        const float alternative=float(Q(v));
        mismatch+=actual!=expected;
        if(actual!=alternative) {if(tie)++tie_diff;else ++other_diff;}
        ++count;
    };
    check(-2,false);check(2,false);check(-1,false);check(1,false);
    for(int k=-scale;k<scale;++k) {
        check(float(k)/scale,false);
        if(k<scale-1){
            float mid=(float(k)+.5f)/scale;
            check(std::nextafter(mid,-std::numeric_limits<float>::infinity()),false);
            check(mid,true);
            check(std::nextafter(mid,std::numeric_limits<float>::infinity()),false);
        }
    }
    std::printf("Q%u cases=%u policy_mismatch=%u universal_tie_differences=%u other_differences=%u\n",B,count,mismatch,tie_diff,other_diff);
    return mismatch==0&&other_diff==0;
}
template<unsigned... I> bool all_quant(std::integer_sequence<unsigned,I...>){
    bool ok=true;((ok=test_quant<I+2>()&&ok),...);return ok;
}
int main(){
    bool ok=all_quant(std::make_integer_sequence<unsigned,15>{});
    quire<float> q; q.clear();
    for(float v:{1e20f,1.f,-1e20f}) accumulator_add_product(q,v,1.f);
    auto recovered=accumulator_value(q,std::type_identity<float>{});
    std::printf("CANCELLATION exact=%g expected=1\n",recovered);ok&=recovered==1;
    constexpr unsigned n=97, cases=2048;
    std::array<float,n> taps{};
    double norm=0;
    for(unsigned i=0;i<n;++i){
        double k=double(i)-48,cut=.45/4;
        double sinc=k==0?2*cut:std::sin(2*std::numbers::pi*cut*k)/(std::numbers::pi*k);
        double a=2*std::numbers::pi*i/(n-1);
        taps[i]=float(sinc*(.42-.5*std::cos(a)+.08*std::cos(2*a)));norm+=taps[i];
    }
    for(auto& t:taps)t=float(t/norm);
    std::vector<std::array<float,n>> inputs(cases);
    std::mt19937 rng(42);
    for(auto& v:inputs)for(auto& x:v)x=float(int(rng()%65537)-32768)/32768.f;
    using Clock=std::chrono::steady_clock;
    std::vector<float> old(cases),wide(cases),exact(cases);
    auto timed=[&](auto&& op){auto start=Clock::now();op();return std::chrono::duration<double,std::milli>(Clock::now()-start).count();};
    auto t1=timed([&]{for(unsigned j=0;j<cases;++j){double sum=0;for(unsigned i=0;i<n;++i)sum+=inputs[j][i]*taps[i];old[j]=float(sum);}});
    auto t2=timed([&]{for(unsigned j=0;j<cases;++j){double sum=0;for(unsigned i=0;i<n;++i)sum+=double(inputs[j][i])*double(taps[i]);wide[j]=float(sum);}});
    auto t3=timed([&]{for(unsigned j=0;j<cases;++j){quire<float> acc;acc.clear();for(unsigned i=0;i<n;++i)accumulator_add_product(acc,inputs[j][i],taps[i]);exact[j]=accumulator_value(acc,std::type_identity<float>{});}});
    unsigned old_diff=0,wide_diff=0,oracle_diff=0;double old_max=0,wide_max=0;
    for(unsigned j=0;j<cases;++j){
        long double oracle=0;for(unsigned i=0;i<n;++i)oracle+=static_cast<long double>(inputs[j][i])*taps[i];
        oracle_diff+=exact[j]!=float(oracle);
        old_diff+=old[j]!=exact[j];wide_diff+=wide[j]!=exact[j];
        old_max=std::max(old_max,std::abs(double(old[j])-exact[j]));wide_max=std::max(wide_max,std::abs(double(wide[j])-exact[j]));
    }
    std::printf("FIR cases=%u taps=%u old_diff=%u wide_diff=%u oracle_diff=%u old_max=%g wide_max=%g\n",cases,n,old_diff,wide_diff,oracle_diff,old_max,wide_max);
    std::printf("FIR combined_ms old=%g wide=%g quire=%g\n",t1,t2,t3);
    ok&=oracle_diff==0&&wide_diff==0;
    std::printf("PASS=%d\n",ok);return ok?0:1;
}
