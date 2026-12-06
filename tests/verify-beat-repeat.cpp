#include "framework/dsp/time_effect.hpp"
#include <cmath>
#include <cstdio>
#include <array>
using namespace hyperdsp;
int main(){
    TimeSettings s;s.mode=TimeMode::BeatRepeat;s.wet=1;s.delay_ms=10;s.repeat_count=2;s.repeat_fade_ms=0;
    TimeEffect e;e.reset(48000,2,s);
    auto run=[&](float x,float y){float* p[]={&x,&y};e.process(p,2,1);return std::array<float,2>{x,y};};
    for(int i=0;i<50;++i)if(run(.1f,.2f)!=std::array<float,2>{.1f,.2f})return 1;
    s.repeat_trigger=1;e.set(s);
    for(int i=0;i<480;++i){float x=.1f+float(i)*.0005f;if(run(x,-x)!=std::array<float,2>{x,-x})return 2;}
    for(int i=0;i<960;++i){float x=.1f+float(i%480)*.0005f;auto r=run(.8f,-.7f);
        if(std::abs(r[0]-x)>1e-6||std::abs(r[1]+x)>1e-6)return 3;}
    for(int i=0;i<500;++i)if(run(.8f,-.7f)!=std::array<float,2>{.8f,-.7f})return 4;
    s.repeat_trigger=0;e.set(s);run(0,0);s.repeat_trigger=1;e.set(s);
    for(int i=0;i<480;++i)run(.25f,-.5f);
    for(int i=0;i<960;++i)if(run(0,0)!=std::array<float,2>{.25f,-.5f})return 5;
    if(run(.3f,.4f)!=std::array<float,2>{.3f,.4f})return 6;
    std::puts("BEAT_REPEAT capture, repeats, held trigger, rearm and channel isolation passed");
}
