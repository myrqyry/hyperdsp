#include "retro-tract.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
namespace hyperdsp {
VocalTract::VocalTract(){
    std::array<double,10> areas{};areas.fill(1);set_areas(areas);
}
void VocalTract::set_areas(const std::array<double,10>& areas){
    auto safe=[](double a){return std::isfinite(a)?std::clamp(a,.05,12.):1.;};
    for(unsigned i=0;i<9;++i){
        const double a=safe(areas[i]),b=safe(areas[i+1]);
        const double k=(a-b)/(a+b);
        reflection_[i]=k;
        transmission_[i]=std::sqrt(1-k*k);
    }
}
double VocalTract::step(double glottal,unsigned noise_section,double noise){
    constexpr double loss=.995,glottis=.88,lips=-.92;
    std::array<double,10> f{},b{};
    f[0]=glottal+glottis*backward_[0];
    for(unsigned i=0;i<9;++i){
        const double k=reflection_[i],t=transmission_[i];
        b[i]=k*forward_[i]+t*backward_[i+1];
        f[i+1]=t*forward_[i]-k*backward_[i+1];
    }
    const double output=forward_.back();
    b.back()=lips*output;
    if(noise_section<10)f[noise_section]+=noise;
    for(unsigned i=0;i<10;++i){forward_[i]=loss*f[i];backward_[i]=loss*b[i];}
    return output;
}
namespace {
// Original coarse illustrative oral area targets (cm^2), not measured
// Bell Labs, Fant or proprietary voice-bank data. Glottis -> lips.
// Rounded vowels constrict at lips; front vowels constrict near palate.
struct Phone {std::string_view name;std::array<double,10> area;double voice,noise;unsigned noise_at;};
constexpr Phone phones[]={
    {"AA",{.6,.8,1.2,1.8,3,5,7,8,7,5},1,0,0},
    {"AH",{.8,1.2,2.1,2.8,3,3.2,3.5,3.8,3.5,3},1,0,0},
    {"AE",{.7,1.3,2.6,4,4.8,2.8,1.7,3.2,5,4},1,0,0},
    {"EH",{.8,1.8,3.8,5.2,4.7,2.0,.9,1.6,3.5,3},1,0,0},
    {"IY",{.8,2.5,5.5,7,5.5,1.4,.35,.45,2,3},1,0,0},
    {"IH",{.8,2,4.3,5.4,4.3,1.8,.8,1.0,2.6,3},1,0,0},
    {"OW",{.7,.9,1.5,3.3,5.2,5.7,5.2,3.4,1.8,.6},1,0,0},
    {"UW",{.8,2,4,5.6,2.3,.6,1.5,4.0,2.2,.3},1,0,0},
    {"UH",{.8,1.5,3.2,4.5,2.8,1.2,2.0,3,2.3,1.0},1,0,0},
    {"L",{.8,1.5,2.8,3.5,3.3,2.7,1.9,.7,2.1,3},.8,0,0},
    {"W",{.8,2,4,5.6,2.3,.6,1.5,4.0,2.2,.3},.8,0,0},
    {"Y",{.8,2.5,5.5,7,5.5,1.4,.35,.45,2,3},.8,0,0},
    {"HH",{.8,1.2,2.1,2.8,3,3.2,3.5,3.8,3.5,3},0,.12,0},
    {"S",{.8,1.4,2.5,3.4,3.3,2.5,1.8,.12,.3,1.8},0,.22,8},
    {"SH",{.8,1.8,3,4,3,2,.2,.4,2.2,2.8},0,.2,7},
    {"F",{.8,1.2,2.1,2.8,3,3.2,3.5,3.8,1,.2},0,.15,9},
    {"SIL",{1,1,1,1,1,1,1,1,1,1},0,0,0}
};
struct Segment {const Phone* phone;unsigned ms,hz;};
bool integer(std::string_view s,unsigned& v){
    if(s.empty())return false;
    auto r=std::from_chars(s.data(),s.data()+s.size(),v);
    return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
bool parse(std::string_view score,std::vector<Segment>& segments){
    if(score.empty()||score.size()>2048)return false;
    unsigned duration=0;bool audible=false;
    while(!score.empty()){
        const auto start=score.find_first_not_of(" \t\r\n");
        if(start==std::string_view::npos)break;
        score.remove_prefix(start);
        const auto end=score.find_first_of(" \t\r\n");
        const auto token=score.substr(0,end);
        score=end==std::string_view::npos?std::string_view{}:score.substr(end);
        const auto a=token.find(':'),b=a==std::string_view::npos?a:token.find(':',a+1);
        if(a==std::string_view::npos||b==std::string_view::npos||segments.size()>=64)return false;
        const auto it=std::find_if(std::begin(phones),std::end(phones),[&](const Phone& p){return p.name==token.substr(0,a);});
        unsigned ms=0,hz=0;
        if(it==std::end(phones)||!integer(token.substr(a+1,b-a-1),ms)||!integer(token.substr(b+1),hz)||
           ms<20||ms>2000||hz<50||hz>500||duration+ms>9000)return false;
        duration+=ms;audible|=it->voice>0||it->noise>0;segments.push_back({it,ms,hz});
    }
    return audible;
}
}
bool render_tract_score(std::string_view score,std::vector<int16_t>& out){
    std::vector<Segment> segments;
    if(!parse(score,segments))return false;
    VocalTract tract;
    std::array<double,10> area=segments.front().phone->area;
    tract.set_areas(area);
    double phase=0,previous=0,voice=0,noise_level=0,hz=segments.front().hz;
    uint32_t rng=0x418793ab;
    std::vector<double> samples; samples.reserve(tract_rate*9);
    for(const auto& seg:segments){
        const unsigned count=seg.ms*(tract_rate/1000);
        const auto start_area=area;
        const double start_voice=voice,start_noise=noise_level,start_hz=hz;
        const unsigned transition=std::min(count/2,tract_rate*30/1000);
        for(unsigned i=0;i<count;++i){
            const double t=std::min(1.,double(i+1)/transition);
            for(unsigned j=0;j<10;++j)area[j]=std::lerp(start_area[j],seg.phone->area[j],t);
            tract.set_areas(area);
            voice=std::lerp(start_voice,seg.phone->voice,t);
            noise_level=std::lerp(start_noise,seg.phone->noise,t);
            hz=std::lerp(start_hz,double(seg.hz),t);
            // Approximate glottal flow pulse, open for 60% of cycle.
            const double pulse=phase<.6?.5-.5*std::cos(2*std::numbers::pi*phase/.6):0;
            phase+=hz/tract_rate;phase-=std::floor(phase);
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            const double noise=(double(rng>>8)/8388608.-1)*noise_level;
            const double wave=tract.step(.4*voice*pulse,seg.phone->noise_at,noise);
            // Simple lip-radiation derivative of the outgoing wave.
            samples.push_back(wave-previous);previous=wave;
        }
    }
    double peak=0;
    const size_t fade=tract_rate/100;
    for(size_t i=0;i<samples.size();++i){
        const double envelope=std::min({1.,double(i)/fade,double(samples.size()-1-i)/fade});
        samples[i]*=envelope;
        if(!std::isfinite(samples[i]))return false;
        peak=std::max(peak,std::abs(samples[i]));
    }
    if(peak<1e-8)return false;
    const double gain=std::min(10.,.8/peak);
    std::vector<int16_t> candidate(samples.size());
    for(size_t i=0;i<samples.size();++i)candidate[i]=int16_t(std::lround(samples[i]*gain*32767));
    out=std::move(candidate);return true;
}
}
