#include "framework/dsp/vocoder.hpp"
#include <cmath>
#include <cstdio>
#include <vector>
#include <numbers>
using namespace hyperdsp;
int main(){
    constexpr unsigned rate=48000,n=48000;
    VocoderSettings s;s.bands=24;s.low=150;s.high=6000;s.pitch=100;s.noise=0;
    s.attack=2;s.release=30;s.output_db=0;
    auto measure=[&](double hz){
        Vocoder v;v.apply(VocoderConfig::prepare(rate,s));
        std::vector<float> l(n),r(n,0);
        for(unsigned i=0;i<n;++i)l[i]=.4f*std::sin(2*std::numbers::pi*hz*i/rate);
        float* p[]={l.data(),r.data()};v.process(p,2,n);
        double a=0,b=0,as=0,bs=0,energy=0,right=0;bool finite=true;
        for(unsigned i=n/2;i<n;++i){
            finite&=std::isfinite(l[i])&&std::isfinite(r[i]);
            const double phase=2*std::numbers::pi*i/rate;
            a+=l[i]*std::cos(500*phase);b+=l[i]*std::cos(2000*phase);
            as+=l[i]*std::sin(500*phase);bs+=l[i]*std::sin(2000*phase);
            energy+=l[i]*l[i];right+=r[i]*r[i];
        }
        return std::array<double,5>{std::hypot(a,as),std::hypot(b,bs),energy,right,finite?1.:0.};
    };
    auto low=measure(500),high=measure(2000);
    bool ok=low[0]>4*low[1]&&high[1]>4*high[0]&&low[2]>1&&high[2]>1&&low[3]==0&&high[3]==0&&low[4]&&high[4];
    Vocoder a,b;a.apply(VocoderConfig::prepare(rate,s));b.apply(VocoderConfig::prepare(rate,s));
    std::vector<float> x(n),y(n);
    for(unsigned i=0;i<n;++i)x[i]=y[i]=.3f*std::sin(2*std::numbers::pi*780*i/rate);
    float* p[]={x.data()};a.process(p,1,n);
    for(unsigned i=0;i<n;i+=137){float* q[]={y.data()+i};b.process(q,1,std::min(137u,n-i));}
    ok=ok&&x==y;
    std::fill(x.begin(),x.end(),0);a.process(p,1,n);
    double tail=0;for(unsigned i=n/2;i<n;++i)tail+=x[i]*x[i];
    ok=ok&&tail<1e-6;
    s.wet=0;Vocoder dry;dry.apply(VocoderConfig::prepare(rate,s));x=y;dry.process(p,1,n);ok=ok&&x==y;
    std::printf("VOCODER low=%g/%g high=%g/%g energy=%g/%g tail=%g partition=%d pass=%d\n",low[0],low[1],high[0],high[1],low[2],high[2],tail,x==y,ok);
    return ok?0:1;
}
