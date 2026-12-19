#include "framework/dsp/opus_async.hpp"
#include <vector>
#include <cmath>
#include <cstdio>
#include <thread>
#include <chrono>
#include <algorithm>
using namespace hyperdsp;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(int argc,char**){
    constexpr unsigned frame=960,n=frame*70;
    OpusLabSettings cfg;cfg.bandwidth=2;cfg.neural=argc>1?0:7;cfg.bwe=true;
    std::vector<float> input(n),reference(n),output(n);
    for(unsigned i=0;i<n;++i)input[i]=.2f*std::sin(i*.047f)+.1f*std::sin(i*.191f);
    reference=input;OpusLab direct(1,cfg);float* p[]={reference.data()};direct.process(p,n);
    AsyncOpusLab lab(1,cfg);
    CHECK(lab.latency_samples()==direct.latency_samples()+2*frame);
    std::vector<uint64_t> times;
    for(unsigned i=0;i<n;i+=frame){
        std::copy_n(input.data()+i,frame,output.data()+i);
        float* ptr[]={output.data()+i};auto t=std::chrono::steady_clock::now();
        lab.process(ptr,frame);
        times.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-t).count());
        // Simulate the cadence of a real device, never an artificial
        // catch-up burst after the CI process wakes late. Deliberate
        // unpaced stress is tested independently below.
        std::this_thread::sleep_until(t+std::chrono::milliseconds(20));
    }
    auto stats=lab.health();
    std::printf("ASYNC_HEALTH frames=%llu missed=%llu dropped=%llu result_drops=%llu worker_max_ns=%llu\n",
        (unsigned long long)stats.worker_frames,(unsigned long long)stats.missed,(unsigned long long)stats.dropped,
        (unsigned long long)stats.result_drops,(unsigned long long)stats.worker_max_ns);
    CHECK(stats.missed==0&&stats.dropped==0&&stats.worker_frames>=68);
    CHECK(std::equal(reference.begin(),reference.end()-2*frame,output.begin()+2*frame));
    std::sort(times.begin(),times.end());
    std::printf("ASYNC_PACED latency=%u frames=%llu p95_us=%.2f max_us=%.2f worker_max_us=%.2f\n",
       lab.latency_samples(),(unsigned long long)stats.worker_frames,times[times.size()*95/100]/1000.,times.back()/1000.,stats.worker_max_ns/1000.);
    // Deliberately overrun the worker: exact delayed dry output when mix=0,
    // no callback waits; no queued pre-reset audio may leak across reset.
    cfg.mix=0;
    AsyncOpusLab dry(1,cfg);output=input;
    float* ptr[]={output.data()};dry.process(ptr,n);
    auto delay=dry.latency_samples();
    CHECK(std::all_of(output.begin(),output.begin()+delay,[](float x){return x==0;}));
    CHECK(std::equal(input.begin(),input.end()-delay,output.begin()+delay));
    CHECK(dry.health().missed>0);
    dry.reset();std::fill(output.begin(),output.end(),0);
    dry.process(ptr,n);
    CHECK(std::all_of(output.begin(),output.end(),[](float x){return x==0;}));
    std::printf("ASYNC_STRESS missed=%llu dropped=%llu reset_clean=1\n",(unsigned long long)dry.health().missed,(unsigned long long)dry.health().dropped);
}
