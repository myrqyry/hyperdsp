#include "framework/dsp/time_effect.hpp"
#include <array>
#include <cstdio>
#include <cmath>
#include <limits>
using namespace hyperdsp;
int main(){
    auto near=[](float a,float b){return std::abs(a-b)<.0002f;};
    // A logical reset must hide all old samples, including the second
    // interpolation tap, until new history replaces them after a ring wrap.
    FractionalDelay ring;ring.prepare_samples(4,2);
    auto write=[&](float x){ring.write(0,x);ring.write(1,-x);ring.advance();};
    for(unsigned i=0;i<12;++i)write(9);
    ring.clear();
    bool reset_ok=ring.read(0,1)==0&&ring.read(1,4)==0;
    write(2);reset_ok=reset_ok&&near(ring.read(0,1.5f),1)&&near(ring.read(1,1.5f),-1)&&ring.read(0,2)==0;
    for(unsigned i=3;i<=10;++i)write(float(i));
    reset_ok=reset_ok&&near(ring.read(0,4),7)&&near(ring.read(1,3.5f),-7.5f);
    ring.clear();write(4);reset_ok=reset_ok&&near(ring.read(0,1),4)&&ring.read(0,4)==0;
    std::printf("DELAY_RESET_PASS=%d\n",reset_ok);
    TimeEffect e;TimeSettings s;s.mode=TimeMode::Echo;s.delay_ms=1;s.feedback=.5;s.damping=0;s.wet=1;
    e.reset(48000,2,s);
    bool ok=reset_ok;
    for(unsigned i=0;i<200;++i){
        float l=i==0?1:0,r=0;float* p[]={&l,&r};e.process(p,2,1);
        ok=ok&&near(l,i==48?1:i==96?.5:i==144?.25:i==192?.125:0)&&r==0;
    }
    s.mode=TimeMode::PingPong;e.reset(48000,2,s);
    for(unsigned i=0;i<200;++i){
        float l=i==0?1:0,r=0;float* p[]={&l,&r};e.process(p,2,1);
        ok=ok&&near(l,i==48?1:i==144?.25:0)&&near(r,i==96?.5:i==192?.125:0);
    }
    s.mode=TimeMode::Echo;s.delay_ms=1.5f/48;s.feedback=0;e.reset(48000,1,s);
    for(unsigned i=0;i<8;++i){float x=i==0?1:0;float* p[]={&x};e.process(p,1,1);ok=ok&&near(x,i==1||i==2?.5:0);}
    for(auto mode:{TimeMode::Chorus,TimeMode::Flanger,TimeMode::Vibrato}){
        s=TimeSettings{};s.mode=mode;s.delay_ms=5;s.depth_ms=2;s.rate_hz=.7;s.feedback=.3;s.wet=1;
        e.reset(48000,2,s);TimeEffect block;block.reset(48000,2,s);
        double difference=0,energy=0,stereo=0;
        for(unsigned k=0;k<200;++k){
            std::array<float,113> l{},r{};
            for(unsigned i=0;i<l.size();++i)l[i]=r[i]=.3f*std::sin(2*std::numbers::pi*700*(k*l.size()+i)/48000.);
            auto input=l;float* p[]={l.data(),r.data()};block.process(p,2,l.size());
            for(unsigned i=0;i<l.size();++i){
                float a=input[i],b=a;float* q[]={&a,&b};e.process(q,2,1);
                ok=ok&&near(a,l[i])&&near(b,r[i])&&std::isfinite(a)&&std::isfinite(b);
                if(k>10){difference+=std::abs(a-input[i]);energy+=a*a;stereo+=std::abs(a-b);}
            }
        }
        ok=ok&&difference>100&&energy>10&&stereo>10;
        std::printf("TIME_MOD mode=%d delta=%g energy=%g stereo=%g\n",int(mode),difference,energy,stereo);
    }
    // Negative feedback alternates polarity, and damping only colors repeats.
    s=TimeSettings{};s.delay_ms=1;s.feedback=-.5;s.wet=1;e.reset(48000,1,s);
    for(unsigned i=0;i<160;++i){
        float x=i==0?1:0;float* p[]={&x};e.process(p,1,1);
        ok=ok&&near(x,i==48?1:i==96?-.5:i==144?.25:0);
    }
    s.feedback=.5;s.damping=.5;e.reset(48000,1,s);
    for(unsigned i=0;i<100;++i){
        float x=i==0?1:0;float* p[]={&x};e.process(p,1,1);
        if(i==48||i==96||i==97)ok=ok&&near(x,i==48?1:i==96?.25:.125);
    }
    // Full maximum delay, including ring wrap, at several sample rates.
    for(unsigned rate:{44100u,96000u,192000u}){
        s=TimeSettings{};s.delay_ms=2000;s.feedback=0;s.wet=1;e.reset(rate,1,s);
        for(unsigned i=0;i<2*rate+8;++i){
            float x=i==0?1:0;float* p[]={&x};e.process(p,1,1);
            ok=ok&&near(x,i==2*rate?1:0);
        }
    }
    s=TimeSettings{};s.delay_ms=1;s.feedback=.95;s.wet=1;s.routes[0]={6,4,0,1,-1,10,100,0};
    e.reset(48000,1,s);e.external_values({1,0,0,0});
    float x=0;float* p[]={&x};
    for(int i=0;i<48000;++i){x=.2f;e.process(p,1,1);}
    ok=ok&&near(x,.2);
    x=std::numeric_limits<float>::quiet_NaN();e.process(p,1,1);ok=ok&&std::isfinite(x);
    s.mode=TimeMode::Bypass;e.set(s);x=.3;e.process(p,1,1);ok=ok&&near(x,.3);
    // A tempo-following echo uses the configured note fraction, without
    // modifying the manual fallback or allocating new delay storage.
    auto impulse=[&](float bpm,unsigned division,unsigned expected){
        TimeSettings t;t.delay_ms=10;t.feedback=0;t.wet=1;t.tempo_division=division;
        TimeEffect d;d.reset(48000,1,t);d.set_transport_bpm(bpm);
        for(unsigned n=0;n<480;++n){float v=0;float* a[]={&v};d.process(a,1,1);}
        bool exact=true;
        for(unsigned n=0;n<=expected+4;++n){float v=n==0?1:0;float* a[]={&v};d.process(a,1,1);exact&=near(v,n==expected?1:0);}
        return exact;
    };
    bool tempo=impulse(120,1,24000)&&impulse(120,2,12000)&&impulse(120,3,6000)&&
        impulse(120,4,18000)&&impulse(120,5,16000)&&impulse(120,6,48000)&&
        impulse(0,1,480)&&impulse(10,6,480)&&impulse(NAN,1,480)&&impulse(120,0,480);
    TimeSettings t;t.delay_ms=10;t.feedback=0;t.wet=1;t.tempo_division=2;
    e.reset(48000,1,t);e.set_transport_bpm(120);
    for(int i=0;i<480;++i){float v=0;float* a[]={&v};e.process(a,1,1);}
    e.set_transport_bpm(0);
    for(int i=0;i<480;++i){float v=0;float* a[]={&v};e.process(a,1,1);}
    for(unsigned n=0;n<=484;++n){float v=n==0?1:0;float* a[]={&v};e.process(a,1,1);tempo&=near(v,n==480?1:0);}
    std::printf("TEMPO_DELAY_PASS=%d\n",tempo);ok&=tempo;
    // A tempo change must blend two stationary taps, not sweep between
    // them. This aperiodic signal makes intermediate moving taps observable.
    auto retiming=[&](unsigned policy,bool synced){
        TimeSettings t;t.delay_ms=500;t.tempo_division=synced?1:0;
        t.feedback=0;t.wet=1;t.retime_mode=policy;
        TimeEffect d;d.reset(48000,1,t);
        if(synced)d.set_transport_bpm(120);
        auto input=[](int n){return n<0?0.f:float(.4*std::sin(.173*n)+.2*std::cos(.0713*n));};
        constexpr int change=25000,fade=480;
        bool pass=true;
        double error=0;
        for(int i=0;i<change+2*fade+16;++i){
            if(i==change){if(synced)d.set_transport_bpm(150);else{t.delay_ms=400;d.set(t);}}
            // Requests during a fade are coalesced to the latest target.
            if(i==change+100){if(synced)d.set_transport_bpm(100);else{t.delay_ms=600;d.set(t);}}
            if(i==change+200){if(synced)d.set_transport_bpm(200);else{t.delay_ms=300;d.set(t);}}
            float x=input(i);float* a[]={&x};d.process(a,1,1);
            float expected=input(i-24000);
            if(i>=change){
                int n=i-change;
                float u=std::min(1.f,float(n%fade+1)/fade),w=u*u*(3-2*u);
                if(n<fade)expected=std::lerp(input(i-24000),input(i-19200),w);
                else if(n<2*fade)expected=std::lerp(input(i-19200),input(i-14400),w);
                else expected=input(i-14400);
            }
            error=std::max(error,double(std::abs(x-expected)));
            pass&=near(x,expected);
        }
        std::printf("RETIME_TAPS policy=%u synced=%d max_error=%g pass=%d\n",policy,synced,error,pass);
        return pass;
    };
    bool retime=retiming(0,true)&&retiming(2,false);
    // The legacy manual glide is still the default. Explicit glide also
    // overrides the synchronized default, and host block size is irrelevant.
    for(bool synced:{false,true}){
        TimeSettings t;t.delay_ms=10;t.feedback=0;t.wet=1;t.tempo_division=synced?3:0;t.retime_mode=synced?1:0;
        TimeEffect d;d.reset(48000,1,t);
        if(synced)d.set_transport_bpm(120);
        int from=synced?6000:480,to=synced?4800:960;
        auto signal=[](int n){return n<0?0.f:float(.4*std::sin(.173*n));};
        LinearRamp reference;reference.reset(float(from)/48);
        for(int i=0;i<8000;++i){
            if(i==7000){if(synced)d.set_transport_bpm(150);else{t.delay_ms=20;d.set(t);}reference.set(float(to)/48,480);}
            float x=signal(i);float* a[]={&x};d.process(a,1,1);
            if(i>=7000){
                const float tap=float(double(reference.next())*48000/1000.0);
                const int delay=int(tap);const float f=tap-delay;
                retime&=near(x,std::lerp(signal(i-delay),signal(i-delay-1),f));
            }
        }
    }
    TimeSettings partition;partition.delay_ms=17;partition.feedback=.7f;partition.wet=1;partition.retime_mode=2;
    TimeEffect single,blocks;single.reset(44100,2,partition);blocks.reset(44100,2,partition);
    for(unsigned k=0;k<100;++k){
        if(k%2==0){partition.delay_ms=float(1+(k*71)%400);single.set(partition);blocks.set(partition);}
        std::array<float,137> l{},r{};for(unsigned j=0;j<l.size();++j){l[j]=float(.2*std::sin((k*l.size()+j)*.073));r[j]=-.4f*l[j];}
        auto a=l,b=r;float* p[]={l.data(),r.data()};blocks.process(p,2,l.size());
        for(unsigned j=0;j<l.size();++j){float* q[]={&a[j],&b[j]};single.process(q,2,1);retime&=near(a[j],l[j])&&near(b[j],r[j]);}
    }
    // Default manual mode and explicit glide retain the continuous-tap
    // behavior; feedback stays bounded under repeated crossfaded changes.
    for(auto mode:{TimeMode::Echo,TimeMode::PingPong}){
        TimeSettings t;t.mode=mode;t.delay_ms=1;t.feedback=-.95f;t.wet=1;t.retime_mode=2;
        TimeEffect d;d.reset(48000,2,t);
        double peak=0;
        for(int i=0;i<96000;++i){
            if(i%127==0){t.delay_ms=(i%254==0)?1:7;d.set(t);}
            float l=i<4800?.04f:0,r=0;float* a[]={&l,&r};d.process(a,2,1);
            retime&=std::isfinite(l)&&std::isfinite(r);
            peak=std::max({peak,double(std::abs(l)),double(std::abs(r))});
            if(i>95000)retime&=std::abs(l)<.0002f&&std::abs(r)<.0002f;
        }
        retime&=peak<=.801;
    }
    std::printf("RETIME_PASS=%d\n",retime);ok&=retime;
    bool pitch_ok=true;
    for(unsigned rate:{44100u,48000u,96000u})for(float semitones:{-12.f,0.f,12.f}){
        TimeSettings p;p.mode=TimeMode::Pitch;p.pitch=semitones;p.wet=1;
        TimeEffect a,b;a.reset(rate,2,p);b.reset(rate,2,p);
        const double hz=1200*std::exp2(semitones/12.);
        double re=0,im=0,energy=0;unsigned n=0,measured=0;
        for(unsigned k=0;k<rate/137+1;++k){
            std::array<float,137> l{},r{};
            for(unsigned j=0;j<l.size();++j)l[j]=.2f*std::sin(2*std::numbers::pi*1200*(n+j)/rate);
            auto original=l;float* block[]={l.data(),r.data()};b.process(block,2,l.size());
            for(unsigned j=0;j<l.size();++j,++n){
                float x=original[j],silent=0;float* q[]={&x,&silent};a.process(q,2,1);
                pitch_ok&=std::isfinite(x)&&x==l[j]&&silent==0&&r[j]==0;
                if(semitones==0)pitch_ok&=x==original[j];
                if(n>rate/4){const double angle=2*std::numbers::pi*hz*n/rate;re+=x*std::cos(angle);im+=x*std::sin(angle);energy+=x*x;++measured;}
            }
        }
        const double amplitude=2*std::hypot(re,im)/measured;
        pitch_ok&=amplitude>.15&&amplitude<.22&&std::sqrt(energy/measured)<.16;
        std::printf("DELAY_PITCH rate=%u st=%g amplitude=%g\n",rate,semitones,amplitude);
        p.pitch=12;p.wet=0;a.reset(rate,2,p);
        float x=.37f,z=0;float* q[]={&x,&z};a.process(q,2,1);pitch_ok&=x==.37f&&z==0;
    }
    std::printf("DELAY_PITCH_PASS=%d\n",pitch_ok);ok&=pitch_ok;
    bool window_ok=true;
    for(unsigned rate:{44100u,48000u,96000u}){
        TimeSettings t;t.mode=TimeMode::Pitch;t.pitch=12;t.wet=1;t.pitch_window_ms=40;
        TimeEffect live,old,next;live.reset(rate,2,t);old.reset(rate,2,t);
        t.pitch_window_ms=80;next.reset(rate,2,t);
        const unsigned edit=rate*4/25,fade=rate/100; // both phases wrap here
        double maxerr=0;
        for(unsigned i=0;i<edit+fade+rate/10;++i){
            if(i==edit)live.set(t);
            float x=.2f*std::sin(.113*i),y=-.4f*x,a=x,b=y,c=x,d=y;
            float* p[]={&x,&y};float* q[]={&a,&b};float* r[]={&c,&d};
            live.process(p,2,1);old.process(q,2,1);next.process(r,2,1);
            const float u=i<edit?0:std::min(1.f,float(i-edit+1)/fade);
            const float w=u*u*(3-2*u);
            maxerr=std::max({maxerr,double(std::abs(x-std::lerp(a,c,w))),double(std::abs(y-std::lerp(b,d,w)))});
        }
        window_ok&=maxerr<.0002;
        std::printf("PITCH_WINDOW_XFADE rate=%u error=%g\n",rate,maxerr);
        // Repeated updates, including changes while a fade is in flight,
        // must preserve block partition invariance and stereo isolation.
        t.pitch=7;t.pitch_window_ms=10;
        TimeEffect single,chunk;single.reset(rate,2,t);chunk.reset(rate,2,t);
        for(unsigned k=0;k<120;++k){
            t.pitch_window_ms=k%3==0?120:k%3==1?20:40;
            single.set(t);chunk.set(t);
            std::array<float,137> l{},r{};
            for(unsigned j=0;j<l.size();++j)l[j]=.2f*std::sin(.117*(k*l.size()+j));
            auto original=l;float* p[]={l.data(),r.data()};chunk.process(p,2,l.size());
            for(unsigned j=0;j<l.size();++j){
                float x=original[j],z=0;float* q[]={&x,&z};single.process(q,2,1);
                window_ok&=x==l[j]&&z==0&&r[j]==0&&std::isfinite(x)&&std::abs(x)<=.20001f;
            }
        }
    }
    std::printf("PITCH_WINDOW_PASS=%d\n",window_ok);ok&=window_ok;
    std::printf("TIME_CORE_PASS=%d\n",ok);return ok?0:1;
}
