#pragma once
#include "framework/dsp/graph_transition.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
#include <limits>

inline bool verify_elastic_graph() {
    using namespace hyperdsp;
    struct Result { std::array<std::vector<float>,2> out; unsigned finished=0, old_calls=0; bool forced=false, ok=true; };
    auto run=[](unsigned a,unsigned b,unsigned block,unsigned kind,unsigned rate=48000,unsigned limit=0) {
        const unsigned total=rate*2+std::max(a,b)*2+1024, start=std::max(a,b)+512;
        const unsigned fade=384, budget=limit?limit:rate/4;
        Result r;
        GraphOutputDelay old,next;
        old.prepare(a,2);next.prepare(b,2);
        auto signal=[&](unsigned i,unsigned c) -> float {
            const float sign=c?-1.f:1.f;
            if(kind==0)return sign*.25f;
            if(kind==1)return sign*.4f*std::sin(6.283185307179586*i/120.0);
            if(kind==4)return sign*.4f*std::sin(6.283185307179586*i*440.0/rate);
            if(kind==5)return sign*std::sin(6.283185307179586*i*997.0/rate);
            if(kind==2)return sign*((i%4000<2400)?0.f:.4f*std::sin(.071*i));
            return sign*.35f*std::sin(.019*i+.000071*i*i);
        };
        for(auto& v:r.out)v.resize(total);
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<total;++i)r.out[c][i]=signal(i,c);
        float* pre[]={r.out[0].data(),r.out[1].data()};old.process(pre,2,start);
        ElasticGraphCrossfade transition(a,b,2,rate,fade,budget);
        for(unsigned pos=start;pos<total;){
            unsigned n=std::min(total-pos,block?block:1+(pos*13+7)%511);
            float* p[]={r.out[0].data()+pos,r.out[1].data()+pos};
            const bool exact_fade=transition.phase()==ElasticGraphCrossfade::Phase::Fade&&block==1;
            transition.process(p,2,n,[&](float*const* d,unsigned c,unsigned z){r.old_calls+=z;old.process(d,c,z);},
                [&](float*const* d,unsigned c,unsigned z){next.process(d,c,z);});
            if(exact_fade)for(unsigned c=0;c<2;++c)r.ok&=std::abs(r.out[c][pos]-signal(pos-std::max(a,b),c))<1e-6f;
            if(transition.complete()&&!r.finished)r.finished=pos+n;
            pos+=n;
        }
        r.forced=transition.forced_splice();
        r.ok&=transition.complete()&&r.finished<=start+2*std::max(a,b)+128+budget+fade+512;
        for(unsigned i=start;i<total;++i) for(unsigned c=0;c<2;++c) {
            const float x=r.out[c][i],want=signal(i-b,c);
            r.ok&=std::isfinite(x)&&std::abs(x)<=(kind==5?1.001f:.401f);
            if(kind==0)r.ok&=std::abs(x-signal(i,c))<1e-6f;
            if(i>=r.finished&&r.finished)r.ok&=std::abs(x-want)<1e-6f;
            r.ok&=std::abs(r.out[0][i]+r.out[1][i])<1e-6f;
        }
        return r;
    };
    bool ok=true;
    for(auto [a,b]:{std::pair{0u,1024u},std::pair{1024u,0u},std::pair{0u,24u},std::pair{24u,0u},std::pair{0u,16384u}}){
        for(unsigned kind=0;kind<4;++kind){
            auto x=run(a,b,1,kind), y=run(a,b,0,kind);
            bool equal=x.out==y.out&&x.old_calls==y.old_calls&&x.forced==y.forced;
            ok&=x.ok&&y.ok&&equal;
            std::printf("ELASTIC_GRAPH %u->%u kind=%u finished=%u old=%u forced=%d partition=%d pass=%d\n",a,b,kind,x.finished,x.old_calls,x.forced,equal,x.ok&&y.ok&&equal);
        }
    }
    // A whole number of 400 Hz cycles can be retimed with stationary taps.
    auto tone=run(0,960,127,1);
    double max_step=0,min_rms=1.;
    for(unsigned i=1500;i+120<tone.out[0].size();i+=120){
        double e=0;
        for(unsigned j=i;j<i+120;++j){const auto v=tone.out[0][j]; e+=v*v;max_step=std::max(max_step,double(std::abs(v-tone.out[0][j-1])));}
        min_rms=std::min(min_rms,std::sqrt(e/120));
    }
    bool tonal=tone.ok&&!tone.forced&&max_step<.035&&min_rms>.26;
    std::printf("ELASTIC_TONE stationary taps max_step=%g min_rms=%g forced=%d pass=%d\n",max_step,min_rms,tone.forced,tonal);
    auto up=run(0,1024,1,4,48000,48000),down=run(1024,0,1,4,48000,48000);
    bool tone440=up.ok&&down.ok&&!up.forced&&!down.forced;
    for(auto* result:{&up,&down}){
        double min_rms440=1.,max_step440=0.;
        for(unsigned i=1600;i+109<result->out[0].size();i+=109){
            double e=0;
            for(unsigned j=i;j<i+109;++j){float v=result->out[0][j];e+=v*v;max_step440=std::max(max_step440,double(std::abs(v-result->out[0][j-1])));}
            min_rms440=std::min(min_rms440,std::sqrt(e/109));
        }
        unsigned prior=0,max_period=0,min_period=999;
        for(unsigned i=1600;i<result->out[0].size();++i)if(result->out[0][i-1]<=0&&result->out[0][i]>0){
            if(prior){max_period=std::max(max_period,i-prior);min_period=std::min(min_period,i-prior);}prior=i;
        }
        tone440&=min_rms440>.25&&max_step440<.035&&min_period>=108&&max_period<=111;
        std::printf("ELASTIC_440 periods=%u..%u samples\n",min_period,max_period);
        std::printf("ELASTIC_440 max_step=%g min_rms=%g forced=%d pass=%d\n",max_step440,min_rms440,result->forced,tone440);
    }
    // Exercise the production maximum channel count, null planes and short
    // deadlines at both ends of the admitted sample-rate range.
    for(unsigned rate:{8000u,192000u})for(bool rising:{false,true}){
        const unsigned a=rising?0u:1024u,b=rising?1024u:0u;
        GraphOutputDelay old,next;old.prepare(a,8);next.prepare(b,8);
        ElasticGraphCrossfade f(a,b,8,rate,384,rate/10);
        std::array<std::array<float,257>,8> data{};
        std::array<float*,8> ptr{};
        for(unsigned c=0;c<8;++c)ptr[c]=c==5?nullptr:data[c].data();
        auto fill=[&]{for(unsigned c=0;c<8;++c)data[c].fill(c%2?-.2f:.2f);};
        for(unsigned j=0;j<5;++j){fill();old.process(ptr.data(),8,257);}
        unsigned elapsed=0;
        while(!f.complete()&&elapsed<rate/10+3000){
            fill();f.process(ptr.data(),8,257,[&](float*const* d,unsigned c,unsigned n){old.process(d,c,n);},
                [&](float*const* d,unsigned c,unsigned n){next.process(d,c,n);});
            for(unsigned c=0;c<8;++c)if(ptr[c])for(float v:data[c])ok&=std::abs(v-(c%2?-.2f:.2f))<1e-6f;
            elapsed+=257;
        }
        ok&=f.complete();
    }
    // 997 Hz production splice step (natural 0.1304), including a
    // short-deadline forced splice.
    bool step997=true;
    for(auto [a,b,limit]:{std::tuple{0u,1024u,48000u},std::tuple{1024u,0u,48000u},std::tuple{1024u,0u,4800u}}){
        auto r=run(a,b,256,5,48000,limit);
        double step=0;
        for(unsigned i=1537;i<r.out[0].size();++i)
            step=std::max(step,double(std::abs(r.out[0][i]-r.out[0][i-1])));
        std::printf("ELASTIC_GRAPH_997 %u->%u limit=%u max_step=%.4f forced=%d\n",a,b,limit,step,r.forced);
        step997&=r.ok&&step<0.145;
    }
    ok&=step997;
    bool rejected=false;
    try{ElasticGraphCrossfade invalid(0,16385,2,48000,384,48000);}catch(const std::invalid_argument&){rejected=true;}
    return ok&&tonal&&tone440&&rejected;
}
