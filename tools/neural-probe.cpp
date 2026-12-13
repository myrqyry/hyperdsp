// Offline numerical and timing probe. The same native engine runs in OBS.
#include "framework/dsp/neural.hpp"
#include <iostream>
#include <iomanip>
#include <chrono>
using namespace hyperdsp;
int main(int argc,char**argv){
    if(argc!=3)return 2;
    try{
        auto model=load_neural_model(std::filesystem::absolute(argv[1]));
        Neural engine;NeuralSettings s;engine.reset_model(48000,2,s,std::move(model));
        if(!engine.ready())return 3;
        if(std::string_view(argv[2])=="samples"){
            std::cout<<std::setprecision(9);
            float l,r;while(std::cin>>l>>r){float* p[]={&l,&r};engine.process(p,2,1);std::cout<<l<<" "<<r<<"\n";}
        }else if(std::string_view(argv[2])=="benchmark"){
            std::array<float,256> l{},r{};float* p[]={l.data(),r.data()};
            for(unsigned i=0;i<l.size();++i){l[i]=.4f*std::sin(i*.07f);r[i]=-.2f*std::cos(i*.03f);}
            engine.process(p,2,256);
            std::array<double,16> ms{};
            for(auto& value:ms){
                const auto t=std::chrono::steady_clock::now();
                engine.process(p,2,256);
                value=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
            }
            std::sort(ms.begin(),ms.end());
            std::cout<<ms[ms.size()/2]<<" "<<ms.back()<<"\n";
        }else return 2;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
