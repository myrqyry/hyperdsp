// Standalone isolated C++ allocation/free probe; see docs/effect-graph.md.
// No global allocator replacement is linked into the OBS module or other tests.
#include <atomic>
#include <cstdlib>
#include <new>
static std::atomic<bool> watching{false};
static std::atomic<unsigned> allocations{0},releases{0};
void* operator new(std::size_t n){if(watching)++allocations;if(void* p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept{if(watching)++releases;std::free(p);}
void operator delete(void* p,std::size_t) noexcept{::operator delete(p);}
#include "framework/dsp/graph_transition.hpp"
#include <cstdio>
int main(){
    using namespace hyperdsp;
    bool good=true;
    unsigned stages=0;
    for(unsigned rate:{8000u,48000u,192000u})for(unsigned c:{1u,2u,8u})for(bool up:{false,true})for(unsigned kind:{0u,1u,2u}){
        unsigned a=up?0:1024,b=up?1024:0;
        GraphOutputDelay old,next;old.prepare(a,c);next.prepare(b,c);
        ElasticGraphCrossfade f(a,b,c,rate,480,rate);
        std::array<std::array<float,513>,8> buf{};
        std::array<float*,8> p{};
        for(unsigned i=0;i<c;++i)p[i]=buf[i].data();
        for(unsigned k=0;k<5;++k){for(unsigned i=0;i<c;++i)buf[i].fill(.3f);old.process(p.data(),c,513);}
        unsigned processed=0,seed=123;
        watching=true;
        while(!f.complete()&&processed<rate+5000){
            for(unsigned i=0;i<c;++i)for(unsigned j=0;j<513;++j){
                seed=seed*1664525u+1013904223u;
                const float v=kind==0?.25f:kind==1?.25f*std::sin(float(processed+j)*.0576f):
                    .25f*float(int(seed>>16)-32768)/32768.f;
                buf[i][j]=i%2?-v:v;
            }
            unsigned n=1+(processed*13+7)%513;
            f.process(p.data(),c,n,[&](float*const* d,unsigned ch,unsigned z){old.process(d,ch,z);},[&](float*const* d,unsigned ch,unsigned z){next.process(d,ch,z);});
            for(unsigned i=0;i<c;++i)for(unsigned j=0;j<n;++j)good&=std::isfinite(buf[i][j])&&std::abs(buf[i][j])<=.301f;
            processed+=n;
        }
        watching=false;
        good&=f.complete();
        ++stages;
    }
    std::printf("ELASTIC_ALLOC cases=%u allocations=%u frees=%u pass=%d\n",stages,allocations.load(),releases.load(),good);
    return good&&!allocations&&!releases?0:1;
}
