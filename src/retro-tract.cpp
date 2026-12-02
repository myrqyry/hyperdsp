#include "retro-tract.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
namespace hyperdsp {
namespace {

constexpr std::array<double,7> nasal_area={1.5,2.1,2.8,3.1,2.6,1.9,1.2};
}
void TractRadiation::configure(double area_cm2,unsigned sample_rate,double gain){
    gain_=std::isfinite(gain)?std::clamp(gain,0.,.98):.92;
    const double area=std::isfinite(area_cm2)?std::clamp(area_cm2,.05,12.):1.;
    const unsigned rate=std::clamp(sample_rate,8000u,192000u);
    if(area==area_&&rate==rate_)return;
    area_=area;rate_=rate;
    // First-order open-end model with a characteristic aperture transit
    // time r/c. A circular-equivalent radius follows the current area.
    const double radius=.01*std::sqrt(area/std::numbers::pi);
    pole_=std::exp(-343./(radius*rate));
}
double TractRadiation::step(double incident){
    state_=(1-pole_)*incident+pole_*state_;
    return -gain_*state_;
}
template<unsigned O> void VocalTractModel<O>::set_radiation(bool enabled){
    if(enabled==radiation_)return;
    radiation_=enabled;mouth_radiation_.reset();nose_radiation_.reset();
    if(enabled){
        mouth_radiation_.configure(mouth_area_,simulation_rate_,.92);
        nose_radiation_.configure(nasal_area.back(),simulation_rate_,.90);
    }
}
template<unsigned O> bool VocalTractModel<O>::set_length(double cm){
    if(!std::isfinite(cm)||cm<14.||cm>22.)return false;
    simulation_rate_=unsigned(std::lround(34300.*oral_sections/cm));
    propagation_loss_=simulation_rate_==tract_rate?.995:std::pow(.995,double(tract_rate)/simulation_rate_);
    if(radiation_){
        mouth_radiation_.configure(mouth_area_,simulation_rate_,.92);
        nose_radiation_.configure(nasal_area.back(),simulation_rate_,.90);
    }
    return true;
}
template<unsigned O> VocalTractModel<O>::VocalTractModel(){
    set_length(17.15);
    std::array<double,oral_sections> areas{};areas.fill(1);set_areas(areas);
    for(unsigned i=0;i<nasal_sections-1;++i){
        const double a=nasal_area[i/O],b=nasal_area[(i+1)/O];
        const double k=(a-b)/(a+b);
        nasal_reflection_[i]=k;nasal_transmission_[i]=std::sqrt(1-k*k);
    }
}
template<unsigned O> void VocalTractModel<O>::set_areas(const std::array<double,oral_sections>& areas){
    constexpr unsigned branch=4*O-1;
    auto safe=[](double a){return std::isfinite(a)?std::clamp(a,.05,12.):1.;};
    junction_left_=safe(areas[branch]);junction_right_=safe(areas[branch+1]);
    constexpr unsigned lateral_entry=6*O-1,lateral_exit=9*O-1;
    lateral_left_={safe(areas[lateral_entry]),safe(areas[lateral_exit])};
    lateral_right_={safe(areas[lateral_entry+1]),safe(areas[lateral_exit+1])};
    mouth_area_=safe(areas.back());
    if(radiation_)mouth_radiation_.configure(mouth_area_,simulation_rate_,.92);
    for(unsigned i=0;i<oral_sections-1;++i){
        const double a=safe(areas[i]),b=safe(areas[i+1]);
        const double k=(a-b)/(a+b);
        reflection_[i]=k;
        transmission_[i]=std::sqrt(1-k*k);
    }
}
template<unsigned O> void VocalTractModel<O>::set_velum(double area){
    velum_=std::isfinite(area)?std::clamp(area,0.,3.):0.;
}
template<unsigned O> void VocalTractModel<O>::set_lateral(double area){
    const double next=std::isfinite(area)?std::clamp(area,0.,2.):0.;
    if(lateral_area_>0&&next==0){
        // The approximation discards isolated branch energy on closure.
        lateral_forward_.fill(0);lateral_backward_.fill(0);
    }
    lateral_area_=next;
}
template<unsigned O> double VocalTractModel<O>::step(double glottal,unsigned noise_section,double noise){
    constexpr unsigned branch=4*O-1;
    // Preserve attenuation per physical propagation distance, not per
    // oversampled step. The legacy one-step model remains unchanged.
    const double loss=propagation_loss_;
    constexpr double glottis=.88,lips=-.92;
    std::array<double,oral_sections> f{},b{};
    f[0]=glottal+glottis*backward_[0];
    for(unsigned i=0;i<oral_sections-1;++i){
        const double k=reflection_[i],t=transmission_[i];
        b[i]=k*forward_[i]+t*backward_[i+1];
        f[i+1]=t*forward_[i]-k*backward_[i+1];
    }
    // A three-port lossless scattering junction in power-normalized
    // coordinates. A zero-area branch exactly restores the oral path.
    std::array<double,nasal_sections> nf{},nb{};
    if(velum_>0){
        const double a=std::sqrt(junction_left_),b0=std::sqrt(junction_right_),c=std::sqrt(velum_);
        const double incoming=2*(a*forward_[branch]+b0*backward_[branch+1]+c*nasal_backward_[0])/
                              (junction_left_+junction_right_+velum_);
        b[branch]=a*incoming-forward_[branch];
        f[branch+1]=b0*incoming-backward_[branch+1];
        nf[0]=c*incoming-nasal_backward_[0];
    }else nf[0]=-nasal_backward_[0];
    if(lateral_area_>0){
        constexpr unsigned entry=6*O-1,exit=9*O-1;
        const double side=std::sqrt(lateral_area_);
        auto junction=[&](unsigned position,unsigned which,double side_in){
            const double left=std::sqrt(lateral_left_[which]),right=std::sqrt(lateral_right_[which]);
            const double sum=2*(left*forward_[position]+right*backward_[position+1]+side*side_in)/
                (lateral_left_[which]+lateral_right_[which]+lateral_area_);
            b[position]=left*sum-forward_[position];
            f[position+1]=right*sum-backward_[position+1];
            return side*sum-side_in;
        };
        const double entry_out=junction(entry,0,lateral_backward_.front());
        const double exit_out=junction(exit,1,lateral_forward_.back());
        // Uniform side tube: no internal scattering; shift both directions
        // without reading state that has already been overwritten.
        for(size_t i=lateral_forward_.size()-1;i>0;--i)
            lateral_forward_[i]=loss*lateral_forward_[i-1];
        for(size_t i=0;i+1<lateral_backward_.size();++i)
            lateral_backward_[i]=loss*lateral_backward_[i+1];
        lateral_forward_.front()=loss*entry_out;
        lateral_backward_.back()=loss*exit_out;
    }
    for(unsigned i=0;i<nasal_sections-1;++i){
        const double k=nasal_reflection_[i],t=nasal_transmission_[i];
        nb[i]=k*nasal_forward_[i]+t*nasal_backward_[i+1];
        nf[i+1]=t*nasal_forward_[i]-k*nasal_backward_[i+1];
    }
    nasal_output_=nasal_forward_.back();
    nb.back()=radiation_?nose_radiation_.step(nasal_output_):-.90*nasal_output_;
    for(unsigned i=0;i<nasal_sections;++i){nasal_forward_[i]=loss*nf[i];nasal_backward_[i]=loss*nb[i];}
    const double output=forward_.back();
    b.back()=radiation_?mouth_radiation_.step(output):lips*output;
    if(noise_section<oral_sections)f[noise_section]+=noise;
    for(unsigned i=0;i<oral_sections;++i){forward_[i]=loss*f[i];backward_[i]=loss*b[i];}
    return output;
}
template class VocalTractModel<1>;
template class VocalTractModel<4>;
namespace {
// Original coarse illustrative oral area targets (cm^2), not measured
// Bell Labs, Fant or proprietary voice-bank data. Glottis -> lips.
// Rounded vowels constrict at lips; front vowels constrict near palate.
struct Phone {std::string_view name;std::array<double,10> area;double voice,noise;unsigned noise_at;double velum=0;bool stop=false;};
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
    {"M",{.8,1.2,2,3,3.5,3.5,3,2,1,.05},.8,0,0,1.5},
    {"N",{.8,1.5,2.5,3.5,3.4,2.6,1.8,.05,.9,2},.8,0,0,1.5},
    {"NG",{.8,1.5,2.5,3.2,2.7,.05,1.6,2.5,3,2.5},.8,0,0,1.5},
    {"Z",{.8,1.4,2.5,3.4,3.3,2.5,1.8,.12,.3,1.8},.55,.15,8},
    {"ZH",{.8,1.8,3,4,3,2,.2,.4,2.2,2.8},.55,.14,7},
    {"V",{.8,1.2,2.1,2.8,3,3.2,3.5,3.8,1,.2},.55,.12,9},
    {"TH",{.8,1.4,2.5,3.5,3.6,3,2.6,1.5,.2,1},0,.15,9},
    {"DH",{.8,1.4,2.5,3.5,3.6,3,2.6,1.5,.2,1},.55,.10,9},
    {"P",{.8,1.2,2,3,3.5,3.5,3,2,1,.05},0,.30,9,0,true},
    {"B",{.8,1.2,2,3,3.5,3.5,3,2,1,.05},.22,.24,9,0,true},
    {"T",{.8,1.5,2.5,3.5,3.4,2.6,1.8,.05,.9,2},0,.30,8,0,true},
    {"D",{.8,1.5,2.5,3.5,3.4,2.6,1.8,.05,.9,2},.22,.24,8,0,true},
    {"K",{.8,1.5,2.5,3.2,2.7,.05,1.6,2.5,3,2.5},0,.30,6,0,true},
    {"G",{.8,1.5,2.5,3.2,2.7,.05,1.6,2.5,3,2.5},.22,.24,6,0,true},
    {"R",{.9,1.8,3.8,4.2,2.3,.65,1.1,2.7,3.5,2.5},.85,0,0},
    {"ER",{.9,1.8,3.8,4.2,2.3,.65,1.1,2.7,3.5,2.5},1,0,0},
    {"AO",{.7,1.1,2.0,3.4,5.2,5.4,4.8,3.2,2.0,1.0},1,0,0},
    {"SIL",{1,1,1,1,1,1,1,1,1,1},0,0,0}
};
// Story, Titze & Hoffman (1996), NCVS report 9, Table 3.
// Equal-length MRI-derived tube areas (cm^2), glottis to lips.
// Numerical measurements only; no historical voice bank.
constexpr std::array<double,42> mri_iy={
 .33,.30,.36,.34,.68,.50,2.43,3.15,2.66,2.49,3.39,3.80,3.78,4.35,
 4.50,4.43,4.68,4.52,4.15,4.09,3.51,2.95,2.03,1.66,1.38,1.05,.60,
 .35,.32,.12,.10,.16,.25,.24,.38,.28,.36,.65,1.58,2.05,2.01,1.58};
constexpr std::array<double,44> mri_aa={
 .45,.20,.26,.21,.32,.30,.33,1.05,1.12,.85,.63,.39,.26,.28,.23,.32,
 .29,.28,.40,.66,1.20,1.05,1.62,2.09,2.56,2.78,2.86,3.02,3.75,4.60,
 5.09,6.02,6.55,6.29,6.27,5.94,5.28,4.70,3.87,4.13,4.25,4.27,4.69,5.03};
constexpr std::array<double,44> mri_uw={
 .32,.39,.39,.43,.56,1.46,2.20,2.06,1.58,1.11,1.11,1.26,1.30,.98,.93,
 .83,.61,.97,.75,.93,.53,.65,.95,.99,1.07,1.39,1.47,1.79,2.34,2.68,
 3.36,3.98,4.74,5.48,5.69,5.57,4.99,4.48,3.07,1.67,1.13,.64,.15,.22};
// Preserve series acoustic inertance: effective area = length /
// integral(dx / area). Normalize length to the existing fixed tract.
// Integer overlap weights in units of 1/M input section avoid
// rounding at boundaries. No optimizer or fitted formant coefficients.
template<size_t M,size_t N> constexpr std::array<double,M> reduce_area(const std::array<double,N>& input){
    std::array<double,M> output{};
    for(size_t i=0;i<M;++i){
        double inverse=0;
        for(size_t j=0;j<N;++j){
            const size_t lo=std::max(i*N,j*M),hi=std::min((i+1)*N,(j+1)*M);
            if(hi>lo)inverse+=double(hi-lo)/input[j];
        }
        output[i]=double(N)/inverse;
    }
    return output;
}
constexpr auto measured_iy=reduce_area<10>(mri_iy);
constexpr auto measured_aa=reduce_area<10>(mri_aa);
constexpr auto measured_uw=reduce_area<10>(mri_uw);
const std::array<double,10>& area_for(const Phone& phone,TractGeometry geometry){
    if(geometry==TractGeometry::MeasuredAnchors){
        if(phone.name=="IY")return measured_iy;
        if(phone.name=="AA")return measured_aa;
        if(phone.name=="UW")return measured_uw;
    }
    return phone.area;
}
constexpr auto high_iy=reduce_area<40>(mri_iy);
constexpr auto high_aa=reduce_area<40>(mri_aa);
constexpr auto high_uw=reduce_area<40>(mri_uw);
std::array<double,40> high_area_for(const Phone& phone){
    if(phone.name=="IY")return high_iy;
    if(phone.name=="AA")return high_aa;
    if(phone.name=="UW")return high_uw;
    std::array<double,40> result{};
    // Unmeasured phones retain the original piecewise geometry.
    for(unsigned i=0;i<40;++i)result[i]=phone.area[i/4];
    return result;
}
struct Segment {const Phone* phone;unsigned ms,hz,end_hz=0;};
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
        const auto c=token.find(':',b+1);
        unsigned ms=0,hz=0,end_hz=0;
        if(it==std::end(phones)||!integer(token.substr(a+1,b-a-1),ms)||
           !integer(token.substr(b+1,c==std::string_view::npos?c:c-b-1),hz)||
           ms<20||ms>2000||hz<50||hz>500||duration+ms>9000)return false;
        if(c!=std::string_view::npos&&(!integer(token.substr(c+1),end_hz)||end_hz<50||end_hz>500))return false;
        duration+=ms;audible|=it->voice>0||it->noise>0;segments.push_back({it,ms,hz,end_hz});
    }
    return audible;
}
}
bool tract_score_from_espeak(std::string_view input,unsigned pitch,unsigned speed,std::string& score,std::string_view text,unsigned expression){
    if(input.empty()||input.size()>4096||pitch<1||pitch>255||speed<1||speed>255||expression>100||text.size()>2048)return false;
    struct Map {std::string_view code,first,second;unsigned ms;bool vowel;};
    // Explicit approximation of English eSpeak mnemonic phones to our
    // own oral/nasal area targets. Compound phones split into two cues.
    constexpr Map map[]={
        {"a","AE","",105,true},{"a#","AE","",85,true},{"aa","AA","",120,true},
        {"A","AA","",115,true},{"A:","AA","",140,true},{"A@","AA","R",145,true},
        {"0","AA","",115,true},{"O","AO","",120,true},{"O:","AO","",145,true},
        {"o","AO","",110,true},{"oU","OW","UW",145,true},{"o@","AO","R",145,true},
        {"aI","AA","IY",150,true},{"aU","AA","UW",150,true},{"OI","AO","IY",150,true},
        {"eI","EH","IY",145,true},{"e@","EH","R",140,true},{"e","EH","",100,true},
        {"E","EH","",105,true},{"E:","EH","",135,true},{"I","IH","",90,true},
        {"i","IY","",95,true},{"i:","IY","",130,true},{"i@","IY","R",140,true},
        {"i@3","IY","ER",150,true},{"I@","IH","R",140,true},
        {"V","AH","",105,true},{"@","AH","",65,true},{"@2","AH","",65,true},
        {"3","ER","",100,true},{"3:","ER","",145,true},{"@3","ER","",95,true},
        {"U","UH","",95,true},{"u","UW","",105,true},{"u:","UW","",135,true},
        {"U@","UH","R",140,true},{"u@","UW","R",140,true},
        {"h","HH","",70,false},{"h#","HH","",70,false},
        {"l","L","",80,false},{"l/","L","",80,false},{"r","R","",80,false},{"r-","R","",80,false},
        {"w","W","",75,false},{"j","Y","",75,false},
        {"m","M","",95,false},{"n","N","",85,false},{"N","NG","",95,false},
        {"s","S","",90,false},{"z","Z","",90,false},{"S","SH","",95,false},{"Z","ZH","",95,false},
        {"f","F","",85,false},{"v","V","",85,false},{"T","TH","",85,false},{"D","DH","",80,false},
        {"p","P","",75,false},{"b","B","",70,false},{"t","T","",75,false},{"t#","D","",50,false},
        {"d","D","",70,false},{"k","K","",80,false},{"g","G","",75,false},
        {"tS","T","SH",120,false},{"dZ","D","ZH",115,false},{"?","SIL","",35,false}
    };
    std::string candidate;unsigned count=0,total=0;bool audible=false;
    struct Planned {std::string_view name;unsigned ms,hz;bool clause_break;};
    std::vector<Planned> plan;

    const unsigned baseHz=unsigned(std::clamp(125*std::exp2((64.-pitch)/64.),50.,500.));
    auto append=[&](std::string_view name,unsigned ms,unsigned hz,bool clause_break=false){
        ms=std::clamp(unsigned(std::lround(double(ms)*speed/72.)),20u,2000u);
        if(++count>64||ms>9000-total)return false;
        total+=ms;if(!candidate.empty())candidate+=' ';
        candidate+=name;candidate+=':';candidate+=std::to_string(ms);candidate+=':';candidate+=std::to_string(hz);
        if(expression)plan.push_back({name,ms,hz,clause_break});
        audible|=name!="SIL";return true;
    };
    bool pause=false;
    while(!input.empty()){
        const auto start=input.find_first_not_of("_ \t\r\n");
        if(start==std::string_view::npos)break;
        pause|=input.substr(0,start).find('\n')!=std::string_view::npos;
        input.remove_prefix(start);
        const auto end=input.find_first_of("_ \t\r\n");
        auto token=input.substr(0,end);
        input=end==std::string_view::npos?std::string_view{}:input.substr(end);
        unsigned stress=0;
        while(!token.empty()&&(token.front()=='\''||token.front()==',')){
            stress=std::max(stress,token.front()=='\''?2u:1u);token.remove_prefix(1);
        }
        if(token.empty())return false;
        const auto it=std::find_if(std::begin(map),std::end(map),[&](const Map& m){return m.code==token;});
        if(it==std::end(map))return false;
        if(pause&&audible&&!append("SIL",130,baseHz,true))return false;
        pause=false;
        unsigned ms=it->ms,hz=baseHz;
        if(it->vowel&&stress){ms=ms*(stress==2?125:110)/100;hz=std::min(500u,baseHz*(stress==2?112:105)/100);}
        if(it->second.empty()){if(!append(it->first,ms,hz))return false;}
        else if(!append(it->first,ms*3/5,hz)||!append(it->second,ms-ms*3/5,hz))return false;
    }
    if(!audible)return false;
    if(expression){
        // The pronunciation helper separates clauses by newlines but
        // discards the terminal punctuation. Use source punctuation only
        // when clause counts agree; always preserve the final mark.
        std::vector<char> endings;
        bool word=false;
        for(char c:text){
            if(c=='.'||c=='!'||c=='?'||c==','||c==';'||c==':'){
                if(word){endings.push_back(c);word=false;}
                else if(!endings.empty()&&(c=='?'||c=='!'))endings.back()=c;
            }else if(c!=' '&&c!='\t'&&c!='\r'&&c!='\n')word=true;
        }
        if(word)endings.push_back('.');
        size_t clauses=1;
        for(const auto& p:plan)if(p.clause_break)++clauses;
        const auto last=text.find_last_not_of(" \t\r\n");
        const char final=last!=std::string_view::npos?text[last]:'.';
        const double amount=expression/100.;
        candidate.clear();
        auto hz_at=[&](double semitones){
            return unsigned(std::lround(std::clamp(double(baseHz)*std::exp2(amount*semitones/12.),50.,500.)));
        };
        auto emit=[&](const Planned& p,unsigned start,unsigned end){
            if(!candidate.empty())candidate+=' ';
            candidate+=p.name;candidate+=':';candidate+=std::to_string(p.ms);
            candidate+=':';candidate+=std::to_string(start);candidate+=':';candidate+=std::to_string(end);
        };
        size_t begin=0,clause=0;
        unsigned previous=baseHz;
        while(begin<plan.size()){
            size_t end=begin;
            unsigned duration=0;
            while(end<plan.size()&&!plan[end].clause_break){duration+=plan[end].ms;++end;}
            if(!duration)return false;
            const char mark=endings.size()==clauses?endings[clause]:
                end==plan.size()?final:',';
            auto contour=[&](double t){
                // Declarative pitch shapes in semitones. Question rises
                // late; statement falls; exclamation starts higher.
                if(mark=='?')return 1.-3.*t+8.*std::pow(t,3);
                if(mark=='!')return 5.-8.*t;
                if(mark==','||mark==';'||mark==':')return 1.-2.*t+3.*t*t;
                return 2.-5.*t;
            };
            unsigned elapsed=0;
            previous=hz_at(contour(0));
            for(size_t i=begin;i<end;++i){
                elapsed+=plan[i].ms;
                const double t=double(elapsed)/duration;
                // A stress peak crosses a phone boundary instead of
                // resetting oscillator pitch on each syllable. Leave the
                // final endpoint to the phrase contour.
                double accent=0;
                if(i+1<end){
                    auto stress=[&](size_t j){return 12.*std::log2(double(plan[j].hz)/baseHz);};
                    accent=.8*stress(i)+.35*stress(i+1);
                }
                unsigned next=hz_at(contour(t)+accent);
                emit(plan[i],previous,next);previous=next;
            }
            if(end<plan.size()){
                emit(plan[end],previous,baseHz);
                begin=end+1;
            }else begin=end;
            ++clause;
        }
        // Validate the generated score against the same renderer bounds.
        std::vector<Segment> check;
        if(!parse(candidate,check))return false;
    }
    score=std::move(candidate);return true;
}
bool tract_phone_areas(std::string_view phone,TractGeometry geometry,std::array<double,10>& out){
    if(geometry==TractGeometry::MeasuredHighResolution)return false;
    const auto it=std::find_if(std::begin(phones),std::end(phones),[&](const Phone& p){return p.name==phone;});
    if(it==std::end(phones))return false;
    out=area_for(*it,geometry);return true;
}
bool tract_phone_areas_high_resolution(std::string_view phone,std::array<double,40>& out){
    const auto it=std::find_if(std::begin(phones),std::end(phones),[&](const Phone& p){return p.name==phone;});
    if(it==std::end(phones))return false;
    out=high_area_for(*it);return true;
}
namespace {
template<unsigned O> bool render_score(std::string_view score,std::vector<int16_t>& out,TractGeometry geometry,
                                       const std::function<bool()>& keep_going,const TractVoice& settings){
    if(!std::isfinite(settings.open_quotient)||settings.open_quotient<.3||settings.open_quotient>.85||
       !std::isfinite(settings.aspiration)||settings.aspiration<0||settings.aspiration>.1||
       !std::isfinite(settings.nasal_scale)||settings.nasal_scale<0||settings.nasal_scale>2)return false;
    auto cancelled=[&]{return keep_going&&!keep_going();};
    if(cancelled())return false;
    std::vector<Segment> segments;
    if(!parse(score,segments))return false;
    VocalTractModel<O> tract;
    if(!tract.set_length(settings.length_cm))return false;
    tract.set_radiation(settings.radiation);
    const unsigned rate=tract.simulation_rate();
    const double rate_ratio=double(rate)/tract_rate;
    const double noise_scale=std::sqrt(rate_ratio);
    auto areas=[&](const Phone& p){
        auto result=[&]{
            if constexpr(O==4)return high_area_for(p);
            else return area_for(p,geometry);
        }();
        if(settings.lateral&&p.name=="L")
            for(unsigned j=7*O;j<8*O;++j)result[j]=.05;
        return result;
    };
    auto area=areas(*segments.front().phone);
    tract.set_areas(area);
    double phase=0,previous=0,voice=0,noise_level=0,velum=0,lateral=0,hz=segments.front().hz;
    uint32_t rng=0x418793ab,breath_rng=0x5f4ce327;
    std::vector<double> samples; samples.reserve(rate*9);
    unsigned elapsed_ms=0;
    for(size_t index=0;index<segments.size();++index){
        const auto& seg=segments[index];
        elapsed_ms+=seg.ms;
        // Round cumulative boundaries, not individual phones, so the
        // internal duration cannot drift with score segmentation.
        const unsigned end_sample=unsigned((uint64_t(elapsed_ms)*rate+500)/1000);
        const unsigned count=end_sample-unsigned(samples.size());
        const auto start_area=area;
        const auto goal_area=areas(*seg.phone);
        const auto release_area=seg.phone->stop?areas(index+1<segments.size()?*segments[index+1].phone:phones[1]):goal_area;
        const double start_voice=voice,start_noise=noise_level,start_hz=hz,start_velum=velum,start_lateral=lateral;
        const double goal_lateral=settings.lateral&&seg.phone->name=="L"?.8:0.;
        const unsigned transition=std::min(count/2,rate*30/1000);
        for(unsigned i=0;i<count;++i){
            if((i&255)==0&&cancelled())return false;
            const double t=std::min(1.,double(i+1)/transition);
            for(unsigned j=0;j<area.size();++j)area[j]=std::lerp(start_area[j],goal_area[j],t);
            // Stop release occupies the final <=20 ms; interpolate toward
            // the following phone so the constriction actually opens.
            double burst=1;
            if(seg.phone->stop){
                const unsigned release=std::min(count/3,rate/50);
                const double q=i<count-release?0.:double(i-(count-release))/release;
                for(unsigned j=0;j<area.size();++j)area[j]=std::lerp(area[j],release_area[j],q);
                burst=q>0?std::sin(std::numbers::pi*q):0;
            }
            tract.set_areas(area);
            velum=std::lerp(start_velum,seg.phone->velum,t);
            tract.set_velum(velum*settings.nasal_scale);
            lateral=std::lerp(start_lateral,goal_lateral,t);
            tract.set_lateral(lateral);
            voice=std::lerp(start_voice,seg.phone->voice,t);
            noise_level=std::lerp(start_noise,seg.phone->noise,t);
            // Four-field scores specify the entire phoneme pitch curve.
            // The three-field syntax retains the original boundary ramp.
            hz=seg.end_hz?std::lerp(double(seg.hz),double(seg.end_hz),double(i)/(count-1)):
                          std::lerp(start_hz,double(seg.hz),t);
            // Approximate glottal flow pulse, open for 60% of cycle.
            const double pulse=phase<settings.open_quotient?.5-.5*std::cos(2*std::numbers::pi*phase/settings.open_quotient):0;
            phase+=hz/rate;phase-=std::floor(phase);
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            const double noise=(double(rng>>8)/8388608.-1)*noise_level*burst*noise_scale;
            double excitation=.4*voice*pulse;
            if(settings.aspiration>0){
                // Independent glottal noise, gated by voiced open phase.
                breath_rng^=breath_rng<<13;breath_rng^=breath_rng>>17;breath_rng^=breath_rng<<5;
                excitation+=(double(breath_rng>>8)/8388608.-1)*settings.aspiration*voice*pulse*noise_scale;
            }
            const double oral=tract.step(excitation,seg.phone->noise_at*O,noise);
            const double wave=oral+.8*tract.nasal_output();
            // Simple lip-radiation derivative of the outgoing wave.
            samples.push_back((wave-previous)*rate_ratio);previous=wave;
        }
    }
    if(rate!=tract_rate){
        // Fixed output clock with a centered, band-limited fractional
        // resampler. Exact integer ratios retain the previous kernel.
        constexpr int radius=63;
        constexpr unsigned phases=256;
        using Kernel=std::array<double,2*radius+1>;
        const unsigned phase_count=rate%tract_rate?phases:1;
        std::vector<Kernel> kernels(phase_count);
        const double cutoff=std::min(8000.,.4*rate)/rate;
        for(unsigned phase_index=0;phase_index<phase_count;++phase_index){
            if(cancelled())return false;
            const double frac=double(phase_index)/phase_count;
            auto& kernel=kernels[phase_index];
            double sum=0;
            for(int j=-radius;j<=radius;++j){
                const double x=j-frac;
                const double sinc=x?std::sin(2*std::numbers::pi*cutoff*x)/(std::numbers::pi*x):2*cutoff;
                const double window=std::abs(x)<=radius?.42+.5*std::cos(std::numbers::pi*x/radius)+.08*std::cos(2*std::numbers::pi*x/radius):0.;
                kernel[j+radius]=sinc*window;sum+=kernel[j+radius];
            }
            for(double& v:kernel)v/=sum;
        }
        std::vector<double> down(size_t(elapsed_ms)*(tract_rate/1000));
        for(size_t i=0;i<down.size();++i){
            if((i&255)==0&&cancelled())return false;
            const auto pos=uint64_t(i)*rate;
            auto center=static_cast<int64_t>(pos/tract_rate);
            unsigned phase_index=unsigned(((pos%tract_rate)*phase_count+tract_rate/2)/tract_rate);
            if(phase_index==phase_count){++center;phase_index=0;}
            const auto& kernel=kernels[phase_index];
            for(int j=-radius;j<=radius;++j){
                const auto n=center+j;
                if(n>=0&&n<static_cast<int64_t>(samples.size()))down[i]+=samples[static_cast<size_t>(n)]*kernel[j+radius];
            }
        }
        samples=std::move(down);
    }
    double peak=0;
    const size_t fade=tract_rate/100;
    for(size_t i=0;i<samples.size();++i){
        if((i&255)==0&&cancelled())return false;
        const double envelope=std::min({1.,double(i)/fade,double(samples.size()-1-i)/fade});
        samples[i]*=envelope;
        if(!std::isfinite(samples[i]))return false;
        peak=std::max(peak,std::abs(samples[i]));
    }
    if(peak<1e-8)return false;
    const double gain=std::min(10.,.8/peak);
    std::vector<int16_t> candidate(samples.size());
    for(size_t i=0;i<samples.size();++i){
        if((i&255)==0&&cancelled())return false;
        candidate[i]=int16_t(std::lround(samples[i]*gain*32767));
    }
    if(cancelled())return false;
    out=std::move(candidate);return true;
}
} // namespace
bool render_tract_score(std::string_view score,std::vector<int16_t>& out,TractGeometry geometry,const std::function<bool()>& keep_going,const TractVoice& voice){
    if(geometry==TractGeometry::MeasuredHighResolution)return render_score<4>(score,out,geometry,keep_going,voice);
    return render_score<1>(score,out,geometry,keep_going,voice);
}
}
