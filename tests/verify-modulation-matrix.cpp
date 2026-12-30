#include "framework/dsp/modulation_matrix.hpp"
#include "framework/dsp/gap_bridge.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
using namespace hyperdsp;
int main(){
    ModulationMatrix matrix;
    RouteConfig a{2,0,0,1,.5,10,100,0}, b=a,c=a,d=a;
    b.amount=.25;c.destination=3;c.amount=-.5;d.amount=-.25;
    matrix.configure(0,48000,a,true);matrix.configure(1,48000,b,true);
    matrix.configure(2,48000,c,true);
    float x[]={.8f,-.8f};
    ModulationFrame frame{};
    for(int i=0;i<48000;++i)frame=matrix.next(x,2);
    auto near=[](float a,float b){return std::abs(a-b)<.001f;};
    bool ok=near(frame.sum(0),.6)&&near(frame.sum(3),-.4)&&frame.sum(1)==0;
    matrix.configure(3,48000,d,false);
    for(int i=0;i<48000;++i)frame=matrix.next(x,2);
    ok=ok&&near(frame.sum(0),.4);
    b.source=0;matrix.configure(1,48000,b,false);
    d.source=0;matrix.configure(3,48000,d,false);
    frame=matrix.next(x,2);
    ok=ok&&near(frame.sum(0),.4)&&near(frame.sum(3),-.4);
    a.destination=2;matrix.configure(0,48000,a,false);
    frame=matrix.next(x,2);
    ok=ok&&frame.sum(0)==0&&std::abs(frame.sum(2))<.01;
    // Source 11 must expose real, independent attack and recovery timing.
    // Repeated host packets must not restart a ramp toward an unchanged value.
    ModulationMatrix side;
    side.configure(0,48000,{11,0,0,1,1,20,350,0},true);
    side.external_values({1,0,0,0});
    for(int i=0;i<480;++i)frame=side.next(x,2);
    const float half_attack=frame.sum(0);
    side.external_values({1,0,0,0});
    for(int i=0;i<480;++i)frame=side.next(x,2);
    const float attack=frame.sum(0);
    side.external_values({0,0,0,0});
    for(int i=0;i<8400;++i)frame=side.next(x,2);
    const float half_release=frame.sum(0);
    side.external_values({0,0,0,0});
    for(int i=0;i<8400;++i)frame=side.next(x,2);
    const float release=frame.sum(0);
    const bool timing=near(half_attack,.5)&&near(attack,1)&&near(half_release,.5)&&near(release,0);
    std::printf("SIDECHAIN_TIMING half_attack=%g attack=%g half_release=%g release=%g pass=%d\n",half_attack,attack,half_release,release,timing);
    ok=ok&&timing;
    ModulationMatrix crowd;
    crowd.configure(0,48000,{12,0,0,1,-.5,20,350,0},true);
    crowd.external_values({1,0,0,0});
    for(int i=0;i<960;++i)frame=crowd.next(x,2);
    const bool crowd_active=near(frame.sum(0),-.5);
    crowd.external_values({0,0,0,0});
    for(int i=0;i<8400;++i)frame=crowd.next(x,2);
    const bool crowd_release=near(frame.sum(0),-.25);
    std::printf("CROWD_MATRIX active=%d release=%d\n",crowd_active,crowd_release);
    ok=ok&&crowd_active&&crowd_release;
    // Compare matrix output against independently advanced followers.
    // Each follower must retain its own attack/release history even
    // when routes start late, are retargeted, or change source.
    ModulationMatrix shared;
    std::array<ReactiveSource,4> reference{};
    std::array<LinearRamp,4> amount{};
    std::array<RouteConfig,4> configs{};
    auto configure=[&](unsigned i,RouteConfig c,bool reset){
        if(reset)reference[i]=ReactiveSource{};
        const bool changed=configs[i].source!=c.source||configs[i].destination!=c.destination;
        reference[i].configure(48000,c.source,c.shape,c.hz,c.attack,c.release,c.sensitivity);
        const float a=c.source?float(c.amount):0;
        if(reset)amount[i].reset(a);else{
            if(changed)amount[i].reset(0);
            amount[i].set(a,480);
        }
        configs[i]=c;shared.configure(i,48000,c,reset);
    };
    configure(0,{2,0,0,1,.5,10,100,0},true);
    configure(1,{2,0,0,1,-.7,40,300,0},true);
    configure(2,{1,2,0,.73,.9,10,100,0},true);
    configure(3,{0,-1,0,1,0,10,100,0},true);
    bool exact=true;
    for(unsigned n=0;n<96000;++n){
        if(n==1000)configure(3,{2,1,0,1,.8,10,100,0},false);
        if(n==6000)configure(0,{2,3,0,1,.4,10,100,0},false);
        if(n==17000)configure(1,{2,0,0,1,-.7,15,80,0},false);
        if(n==31000)configure(3,{4,1,0,1,.8,10,100,0},false);
        if(n==47000)configure(3,{2,1,0,1,.8,10,100,0},false);
        if(n==67000)configure(1,{0,-1,0,1,0,10,100,0},false);
        if(n==75000)configure(1,{2,0,0,1,-.7,15,80,0},true);
        std::array<float,8> input{};
        for(unsigned c=0;c<8;++c)input[c]=.8f*std::sin(.037*n+.19*c)*(n%9000<4500?1.f:.1f);
        if(n%997==0)input[0]=std::numeric_limits<float>::quiet_NaN();
        unsigned count=n%2?8:2;
        auto out=shared.next(input.data(),count);
        for(unsigned i=0;i<4;++i)if(configs[i].source){
            const float expected=reference[i].next(input.data(),count)*amount[i].next();
            exact&=out.entries[i].value==expected&&out.entries[i].destination==configs[i].destination;
        }else exact&=out.entries[i].destination==-1;
    }
    std::printf("ROUTE_HISTORY_PARITY_PASS=%d\n",exact);ok&=exact;
    GapBridge bridge;
    bridge.configure({48000,250,50,5,4,0});
    bridge.reset(.25f);
    bool gap_ok=true;
    bridge.update(.75f,0);
    for(unsigned i=0;i<4800;++i)bridge.next();
    gap_ok&=near(bridge.value(),.75f)&&bridge.confidence()==1;
    bridge.update(.9f,10'000'000ULL);
    for(unsigned i=0;i<480;++i)bridge.next();
    float previous=bridge.value(),max_step=0,peak=previous;
    const float zero_snap=std::abs(previous);
    unsigned onsets=0;
    bool monotonic=true;
    bridge.invalidate();
    for(unsigned i=0;i<60000;++i){
        const float prior_confidence=bridge.confidence();
        const float v=bridge.next();
        max_step=std::max(max_step,std::abs(v-previous));
        previous=v;peak=std::max(peak,v);
        onsets+=bridge.gap_onset();
        monotonic&=bridge.confidence()<=prior_confidence;
        gap_ok&=v>=0&&v<=1;
    }
    gap_ok&=onsets==1&&monotonic&&max_step<.01f&&max_step<zero_snap&&bridge.confidence()<.01f;
    for(unsigned i=0;i<60000;++i)bridge.next();
    gap_ok&=bridge.confidence()==0&&near(bridge.value(),0);
    const float return_before=bridge.value();
    bridge.update(.2f,20'000'000ULL);
    gap_ok&=std::abs(bridge.next()-return_before)<.01f;
    for(unsigned i=0;i<4800;++i)bridge.next();
    gap_ok&=near(bridge.value(),.2f)&&bridge.confidence()==1;
    bridge.update(.9f,20'000'000ULL);
    gap_ok&=near(bridge.value(),.2f);
    bridge.update(std::numeric_limits<float>::quiet_NaN(),30'000'000ULL);
    bridge.next();
    gap_ok&=bridge.gap_depth()>0;
    const double pi=3.14159265358979323846;
    const auto wave=[&](double t){return .5+.5*std::sin(2*pi*2*t);};
    const double old_value=wave(0),last_value=wave(.1),actual=wave(.2);
    const double linear=std::clamp(last_value+(last_value-old_value),0.,1.);
    const bool adversarial=std::abs(linear-actual)>std::abs(last_value-actual);
    GapBridge damped;
    damped.configure({48000,250,50,5,4,0});
    damped.reset(.5f);
    damped.update(.5f,0);
    for(unsigned i=0;i<4800;++i)damped.next();
    damped.update(float(last_value),100'000'000ULL);
    for(unsigned i=0;i<4800;++i)damped.next();
    damped.invalidate();
    bool railed=false;
    for(unsigned i=0;i<4800;++i){damped.next();railed|=damped.value()>=1.f;}
    gap_ok&=adversarial&&!railed;
    ModulationMatrix gaps;
    gaps.configure(0,48000,{6,0,0,1,1,20,350,0},true);
    GapBridge gap_signal;
    gap_signal.reset(1);
    gap_signal.invalidate();
    for(unsigned i=0;i<12000;++i)gap_signal.next();
    gaps.external_values({gap_signal.gap_depth(),0,0,0});
    float silence[]={0,0};
    frame=gaps.next(silence,2);
    for(unsigned i=0;i<480;++i)frame=gaps.next(silence,2);
    gap_ok&=frame.entries[0].destination==0&&near(frame.sum(0),gap_signal.gap_depth());
    std::printf("GAP_BRIDGE_PASS=%d max_step=%g peak=%g adversarial=%d railed=%d sizeof=%zu\n",gap_ok,max_step,peak,adversarial,railed,sizeof(GapBridge));
    ok=ok&&gap_ok;
    std::printf("MOD_MATRIX_PASS=%d\n",ok);return ok?0:1;
}
