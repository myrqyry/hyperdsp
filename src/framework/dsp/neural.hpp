#pragma once
#include "modulation.hpp"
#include "../../../third_party/nncomp/models.hpp"
#include <array>
#include <vector>
#include <span>
#include <string>
#include <istream>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <locale>
#include <sstream>
namespace hyperdsp {
enum class NeuralKind {Rnn=1,Gru=3,Lstm=4};
struct NeuralModel {
    NeuralKind kind=NeuralKind::Rnn;
    unsigned hidden=0,layers=0,rate=48000;
    std::vector<float> weights;
    size_t count()const {
        size_t n=hidden+1;
        for(unsigned l=0;l<layers;l++)
            n+=unsigned(kind)*hidden*((l?hidden:1)+hidden+2);
        return n;
    }
    bool valid()const{
        if((kind!=NeuralKind::Rnn&&kind!=NeuralKind::Gru&&kind!=NeuralKind::Lstm)||
           hidden<1||hidden>32||layers<1||layers>4||rate!=48000||weights.size()!=count())return false;
        return std::all_of(weights.begin(),weights.end(),[](float x){return std::isfinite(x)&&std::abs(x)<=1000;});
    }
};
inline NeuralModel read_neural_model(std::istream& in){
    in.imbue(std::locale::classic());
    std::string magic,kind; NeuralModel m;
    if(!(in>>magic>>kind>>m.rate>>m.hidden>>m.layers)||magic!="HNN1")throw std::runtime_error("Invalid HNN1 header");
    if(kind=="rnn")m.kind=NeuralKind::Rnn;else if(kind=="gru")m.kind=NeuralKind::Gru;else if(kind=="lstm")m.kind=NeuralKind::Lstm;else throw std::runtime_error("Unknown recurrent architecture");
    if(!m.hidden||m.hidden>32||!m.layers||m.layers>4||m.rate!=48000)throw std::runtime_error("Unsupported model dimensions or sample rate");
    m.weights.resize(m.count());
    for(auto& w:m.weights)if(!(in>>w)||!std::isfinite(w)||std::abs(w)>1000)throw std::runtime_error("Invalid or missing model coefficient");
    in>>std::ws;if(in.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Unexpected trailing model data");
    return m;
}
inline NeuralModel load_neural_model(const std::filesystem::path& path){
    if(!path.is_absolute()||!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>1024*1024)
        throw std::runtime_error("Select an absolute HNN1 model file under 1 MiB");
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error("Could not open model file");
    // Read at most the stated bound even if the file grows concurrently.
    std::string text(1024*1024+1,'\0');in.read(text.data(),std::streamsize(text.size()));
    if(in.bad()||in.gcount()>1024*1024)throw std::runtime_error("Model read failed or exceeded size limit");
    text.resize(size_t(in.gcount()));std::istringstream data(text);
    return read_neural_model(data);
}
inline NeuralModel neural_builtin(unsigned mode){
    NeuralModel m;m.hidden=8;m.layers=1;
    std::span<const float> w;
    switch(mode){
    case 1:m.kind=NeuralKind::Rnn;w=nncomp::rnn;break;
    case 2:m.kind=NeuralKind::Gru;w=nncomp::gru;break;
    case 3:m.kind=NeuralKind::Lstm;w=nncomp::lstm;break;
    default:return {};
    }
    m.weights.assign(w.begin(),w.end());return m;
}
// State never aliases another channel. All working storage is fixed-size.
// Model tensors are immutable after control-side preparation.
class NeuralState {
    std::array<std::array<float,32>,4> h_{},c_{};
    static float sigmoid(float x) noexcept{return 1.f/(1.f+std::exp(-std::clamp(x,-80.f,80.f)));}
public:
    void clear() noexcept{h_={};c_={};}
    float run(const NeuralModel& m,float sample) noexcept{
        const unsigned h=m.hidden,gates=unsigned(m.kind);
        const float* w=m.weights.data(); const float* x=&sample;
        unsigned dim=1;
        for(unsigned l=0;l<m.layers;l++){
            std::array<std::array<float,32>,4> a{},b{};
            for(unsigned g=0;g<gates;g++){
                const float* wi=w;w+=h*dim;const float* wh=w;w+=h*h;
                const float* bi=w;w+=h;const float* bh=w;w+=h;
                for(unsigned j=0;j<h;j++){
                    float v=bi[j],u=bh[j];
                    for(unsigned k=0;k<dim;k++)v+=wi[j*dim+k]*x[k];
                    for(unsigned k=0;k<h;k++)u+=wh[j*h+k]*h_[l][k];
                    a[g][j]=v;b[g][j]=u;
                }
            }
            for(unsigned j=0;j<h;j++){
                if(m.kind==NeuralKind::Rnn)h_[l][j]=std::tanh(a[0][j]+b[0][j]);
                else if(m.kind==NeuralKind::Gru){
                    const float r=sigmoid(a[0][j]+b[0][j]),z=sigmoid(a[1][j]+b[1][j]);
                    const float n=std::tanh(a[2][j]+r*b[2][j]);
                    h_[l][j]=(1-z)*n+z*h_[l][j];
                }else{
                    const float i=sigmoid(a[0][j]+b[0][j]),f=sigmoid(a[1][j]+b[1][j]),o=sigmoid(a[3][j]+b[3][j]);
                    c_[l][j]=f*c_[l][j]+i*std::tanh(a[2][j]+b[2][j]);h_[l][j]=o*std::tanh(c_[l][j]);
                }
            }
            x=h_[l].data();dim=h;
        }
        float result=w[h];for(unsigned i=0;i<h;i++)result+=w[i]*x[i];
        return std::tanh(result);
    }
    float activity(unsigned layers,unsigned h)const noexcept{
        if(!layers||!h)return 0;
        float v=0;for(unsigned i=0;i<h;i++)v+=std::abs(h_[layers-1][i]);return v/h;
    }
};
struct NeuralSettings {unsigned mode=1;float input_db=0,wet=1,output_db=0;};
class Neural {
    struct Voice{NeuralState state;MixModulator mix;};
    std::array<Voice,8> voice_{};
    NeuralModel model_;
    unsigned rate_=0,channels_=0;
    bool ready_=false;
public:
    void reset_model(unsigned rate,unsigned channels,NeuralSettings s,NeuralModel model){
        ready_=false;rate_=rate;channels_=channels;
        model_=std::move(model);ready_=model_.valid()&&rate==model_.rate&&channels&&channels<=voice_.size();
        const auto mix=MixSettings::from(s.wet,s.input_db,s.output_db);
        for(auto& v:voice_){v.state.clear();v.mix.reset(rate,mix);}
    }
    void reset(unsigned rate,unsigned channels,NeuralSettings s){reset_model(rate,channels,s,neural_builtin(s.mode));}
    void set(NeuralSettings s)noexcept{
        const auto mix=MixSettings::from(s.wet,s.input_db,s.output_db);
        for(auto& v:voice_)v.mix.set(mix,{});
    }
    bool ready()const noexcept{return ready_;}
    float activity(unsigned channel)const noexcept{return ready_&&channel<channels_?voice_[channel].state.activity(model_.layers,model_.hidden):0;}
    void process(float*const* p,unsigned channels,unsigned frames)noexcept{
        if(!ready_||!p||channels!=channels_)return;
        for(unsigned c=0;c<channels;c++)if(p[c]){
            auto& v=voice_[c];
            for(unsigned i=0;i<frames;i++){
                const float dry=std::isfinite(p[c][i])?p[c][i]:0.f;
                const auto mix=v.mix.next();const float x=mix.input(dry);
                const float y=v.state.run(model_,std::clamp(x,-8.f,8.f));
                p[c][i]=mix.output(dry,x,y);
            }
        }
    }
};
}
