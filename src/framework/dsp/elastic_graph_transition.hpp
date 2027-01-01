#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace hyperdsp {
// Native-latency transition. All storage is allocated at construction, which
// must be on the control thread. Stationary taps avoid continuous Doppler
// warping; a bounded deadline can still require an imperfect splice.
class ElasticGraphCrossfade {
public:
    static constexpr unsigned max_delta=16384;
    enum class Phase { Warm, PreEqualize, Fade, PostDrain, Settled };
private:
    // 256-sample smoothstep splice: halves the blend-derivative term
    // of an incoherent (forced/deadline) splice vs 128 samples.
    static constexpr unsigned chunk=256, window=32, probe_interval=128, splice_samples=256;
    struct History {
        std::vector<float> samples;
        unsigned length, channels, pos=0;
        History(unsigned delay,unsigned count):samples(size_t(delay+window+2)*count),length(delay+window+2),channels(count){}
        void push(float*const* p,unsigned j) noexcept {
            for(unsigned c=0;c<channels;++c){
                const float v=p[c]?p[c][j]:0.f;
                samples[size_t(c)*length+pos]=std::isfinite(v)?v:0.f;
            }
            if(++pos==length)pos=0;
        }
        float read(unsigned c,unsigned delay)const noexcept {
            const unsigned back=delay+1;
            const unsigned idx=pos>=back?pos-back:pos+length-back;
            return samples[size_t(c)*length+idx];
        }
    };
    unsigned channels_, old_latency_, new_latency_, delta_, fade_total_, budget_;
    History a_, b_;
    std::array<std::array<float,chunk>,8> scratch_{};
    Phase phase_=Phase::Warm;
    unsigned remaining_, delay_=0, target_=0, elapsed_=0, probe_=0;
    unsigned splice_to_=0, splice_left_=0, splice_total_=0;
    unsigned glide_left_=0,glide_total_=0;
    bool forced_=false;
    static unsigned checked_delta(unsigned a,unsigned b,unsigned channels,unsigned rate,unsigned fade,unsigned deadline) {
        if(channels<1||channels>8||rate<8000||rate>192000||a>max_delta||b>max_delta||
            !fade||!deadline||deadline>rate*10u)throw std::invalid_argument("Elastic transition limits exceeded");
        return a>b?a-b:b-a;
    }
    static float smooth(unsigned done,unsigned length)noexcept {
        const float t=float(done)/float(length);
        return t*t*(3.f-2.f*t);
    }
    // Inspect BOTH taps in every channel. Mono downmix can falsely report
    // silence on an antiphase stereo signal. Normalize per channel to avoid
    // a loud channel concealing an incompatible quiet one.
    double mismatch(const History& h,unsigned from,unsigned to)const noexcept {
        double worst=0;
        for(unsigned c=0;c<channels_;++c){
            double energy=0, difference=0, peak=0;
            for(unsigned k=0;k<window;++k){
                const double x=h.read(c,from+k),y=h.read(c,to+k);
                const double dx=x-h.read(c,from+k+1),dy=y-h.read(c,to+k+1);
                peak=std::max({peak,std::abs(x),std::abs(y)});
                energy+=std::abs(x)+std::abs(y)+.5*(std::abs(dx)+std::abs(dy));
                difference+=std::abs(x-y)+.5*std::abs(dx-dy);
            }
            if(peak>.0018)worst=std::max(worst,difference/std::max(energy,1e-12));
        }
        return worst;
    }
    void begin_adjust(Phase phase,unsigned from,unsigned to)noexcept {
        phase_=phase;delay_=from;target_=to;elapsed_=0;probe_=0;splice_left_=0;glide_left_=0;
    }
    void finish_adjust()noexcept {
        if(phase_==Phase::PreEqualize){phase_=Phase::Fade;remaining_=fade_total_;}
        else phase_=Phase::Settled;
    }
    void choose_splice(const History& h)noexcept {
        if(splice_left_||glide_left_||elapsed_>=budget_)return;
        const unsigned left=budget_-elapsed_;
        unsigned chosen=delay_;
        const unsigned distance=target_>delay_?target_-delay_:delay_-target_;
        // A short remainder can be absorbed with <3.5 cents of pitch shift.
        // Use the whole bounded interval, rather than forcing a bad tap jump.
        if(distance && uint64_t(distance)*500u<=left && mismatch(h,delay_,target_)>.045){
            glide_total_=glide_left_=distance*500u;return;
        }
        if(left<=splice_samples){
            chosen=target_;
            forced_|=mismatch(h,delay_,chosen)>.045;
        }else if(mismatch(h,delay_,target_)<=.045){
            chosen=target_; // includes quiet-to-quiet, not just quiet current tap
        }else{
            const unsigned diff=target_>delay_?target_-delay_:delay_-target_;
            const unsigned limit=std::min(diff,1024u);
            auto tap=[&](unsigned step){return target_>delay_?delay_+step:delay_-step;};
            double best=1.;
            unsigned best_step=0;
            // Bounded coarse search, then refine around the best candidate.
            // Prefer large coherent hops, never arbitrarily repeat a tiny hop.
            for(unsigned step=limit;step>=32;){
                const double cost=mismatch(h,delay_,tap(step));
                if(cost<best){best=cost;best_step=step;}
                if(step<40)break;
                step-=8;
            }
            if(best_step){
                const unsigned lo=std::max(32u,best_step-std::min(best_step,7u));
                const unsigned hi=std::min(limit,best_step+7u);
                for(unsigned step=lo;step<=hi;++step){
                    const double cost=mismatch(h,delay_,tap(step));
                    if(cost<best){best=cost;best_step=step;}
                }
                if(best<=.045)chosen=tap(best_step);
            }
        }
        if(chosen!=delay_){
            splice_to_=chosen;splice_total_=splice_left_=std::min(splice_samples,left);
        }
        probe_=std::min(probe_interval,left>splice_samples?left-splice_samples:1u);
    }
    void after_warm()noexcept {
        if(new_latency_>old_latency_)begin_adjust(Phase::PreEqualize,0,delta_);
        else {phase_=Phase::Fade;remaining_=fade_total_;}
    }
    void after_fade()noexcept {
        if(new_latency_<old_latency_)begin_adjust(Phase::PostDrain,delta_,0);
        else phase_=Phase::Settled;
    }
public:
    ElasticGraphCrossfade(unsigned a,unsigned b,unsigned channels,unsigned rate,unsigned fade,unsigned deadline)
        :channels_(channels),old_latency_(a),new_latency_(b),
         delta_(checked_delta(a,b,channels,rate,fade,deadline)),fade_total_(fade),
         budget_(std::max(1u,deadline)),a_(delta_,channels),b_(delta_,channels),
         remaining_(std::max(a,b)+delta_+window+2){}
    bool complete()const noexcept{return phase_==Phase::Settled;}
    bool requires_old_graph()const noexcept{return phase_!=Phase::PostDrain&&phase_!=Phase::Settled;}
    Phase phase()const noexcept{return phase_;}
    bool forced_splice()const noexcept{return forced_;}
    template<class Old,class Next>
    void process(float*const* p,unsigned channels,unsigned frames,Old old,Next next) {
        if(channels!=channels_)return; // graph format is fixed at preparation
        for(unsigned at=0;at<frames;){
            unsigned n=std::min(chunk,frames-at);
            std::array<float*,8> input{},prior{};
            for(unsigned c=0;c<channels;++c)input[c]=p[c]?p[c]+at:nullptr;
            if(complete()){next(input.data(),channels,n);at+=n;continue;}
            const bool adjusting=phase_==Phase::PreEqualize||phase_==Phase::PostDrain;
            const bool use_old=phase_!=Phase::PostDrain;
            History& active=use_old?a_:b_;
            if(adjusting){
                if(!splice_left_&&!glide_left_&&!probe_)choose_splice(active);
                n=std::min(n,glide_left_?glide_left_:splice_left_?splice_left_:probe_);
            }else n=std::min(n,remaining_);
            if(use_old){
                for(unsigned c=0;c<channels;++c){
                    prior[c]=scratch_[c].data();
                    if(input[c])std::copy_n(input[c],n,prior[c]);
                    else std::fill_n(prior[c],n,0.f);
                }
                old(prior.data(),channels,n);
            }
            next(input.data(),channels,n);
            for(unsigned j=0;j<n;++j){
                if(use_old)a_.push(prior.data(),j);
                b_.push(input.data(),j);
                for(unsigned c=0;c<channels;++c)if(input[c]){
                    if(phase_==Phase::Warm)input[c][j]=a_.read(c,0);
                    else if(phase_==Phase::Fade){
                        const float w=smooth(fade_total_-remaining_+j+1,fade_total_);
                        const unsigned da=new_latency_>old_latency_?delta_:0u;
                        const unsigned db=new_latency_<old_latency_?delta_:0u;
                        input[c][j]=std::lerp(a_.read(c,da),b_.read(c,db),w);
                    }else {
                        const float x=active.read(c,delay_);
                        if(glide_left_){
                            const double t=double(glide_total_-glide_left_+j+1)/glide_total_;
                            const double d=double(delay_)+(double(target_)-delay_)*t;
                            const unsigned k=unsigned(d);
                            input[c][j]=std::lerp(active.read(c,k),active.read(c,k+1),float(d-k));
                        }else input[c][j]=splice_left_?std::lerp(x,active.read(c,splice_to_),
                            smooth(splice_total_-splice_left_+j+1,splice_total_)):x;
                    }
                }
            }
            if(adjusting){
                elapsed_+=n;
                if(glide_left_){
                    glide_left_-=n;
                    if(!glide_left_){delay_=target_;finish_adjust();}
                }else if(splice_left_){
                    splice_left_-=n;
                    if(!splice_left_){
                        delay_=splice_to_;probe_=0;
                        if(delay_==target_)finish_adjust();
                    }
                }else probe_-=n;
            }else{
                remaining_-=n;
                if(!remaining_){if(phase_==Phase::Warm)after_warm();else after_fade();}
            }
            at+=n;
        }
    }
};
}
