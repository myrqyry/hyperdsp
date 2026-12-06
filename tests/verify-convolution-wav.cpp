#include "framework/dsp/convolution_wav.hpp"
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <vector>
#include <cmath>
#include <chrono>
int main(){
    using namespace hyperdsp;
    std::vector<unsigned char> wav={
        'R','I','F','F',44,0,0,0,'W','A','V','E',
        'f','m','t',' ',16,0,0,0,1,0,2,0,128,187,0,0,0,238,2,0,4,0,16,0,
        'd','a','t','a',8,0,0,0,0,64,0,192,0,32,0,224};
    auto path=std::filesystem::temp_directory_path()/("hyperdsp-verify-ir-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    auto write=[&]{std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(wav.data()),wav.size());};
    write();
    auto ir=load_convolution_wav(path,48000,2);
    if(ir.size()!=2||ir[0].size()!=2||ir[0][0]!=.5f||ir[1][0]!=-.5f||ir[0][1]!=.25f||ir[1][1]!=-.25f)return 1;
    auto reject=[&](unsigned rate,unsigned channels){try{load_convolution_wav(path,rate,channels);return false;}catch(const std::exception&){return true;}};
    if(!reject(44100,2)||!reject(48000,6))return 2;
    wav.pop_back();write();if(!reject(48000,2))return 3;
    std::filesystem::remove(path);std::puts("CONVOLUTION_WAV passed");
}
