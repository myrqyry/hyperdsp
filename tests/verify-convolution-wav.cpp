#include "framework/dsp/convolution_wav.hpp"
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <vector>
#include <cmath>
#include <chrono>
#include <string_view>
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
    if(!reject(48000,6)||!reject(7999,2))return 2;
    auto normalized=load_convolution_wav(path,48000,2,true);
    if(normalized[0][0]!=1||normalized[1][0]!=-1||normalized[0][1]!=.5f)return 4;
    // A delayed impulse in 48 kHz IR should arrive at the equivalent time
    // in a 96 kHz engine, with gain preserved (sum of impulse coefficients).
    std::vector<unsigned char> longwav(wav.begin(),wav.begin()+44);
    auto put32=[&](size_t offset,uint32_t value){for(unsigned j=0;j<4;++j)longwav[offset+j]=static_cast<unsigned char>(value>>(8*j));};
    constexpr unsigned frames=512;
    longwav.resize(44+frames*4,0);put32(4,longwav.size()-8);put32(40,frames*4);
    longwav[44+128*4+1]=64;longwav[44+128*4+3]=192;
    std::swap(wav,longwav);write();
    for(unsigned rate:{24000u,44100u,96000u}){
        auto resampled=load_convolution_wav(path,rate,2);
        if(resampled.size()!=2||resampled[0].size()!=size_t(std::ceil(frames*double(rate)/48000)))return 5;
        auto peak=std::max_element(resampled[0].begin(),resampled[0].end());
        if(std::abs(double(peak-resampled[0].begin())-128.*rate/48000)>1)return 6;
        double sum=0;for(size_t i=0;i<resampled[0].size();++i){sum+=resampled[0][i];if(std::abs(resampled[0][i]+resampled[1][i])>1e-6)return 7;}
        if(std::abs(sum-.5)>.005)return 8;
    }
    std::swap(wav,longwav);
    wav.pop_back();write();if(!reject(48000,2))return 3;
    // WAVE_FORMAT_EXTENSIBLE PCM, explicit four-channel matrix order.
    wav={'R','I','F','F',68,0,0,0,'W','A','V','E',
         'f','m','t',' ',40,0,0,0,254,255,4,0,128,187,0,0,0,220,5,0,8,0,16,0,
         22,0,16,0,0,0,0,0,1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113,
         'd','a','t','a',8,0,0,0,0,64,0,32,0,240,0,96};
    write();
    auto matrix=load_convolution_wav(path,48000,2,false,true);
    if(matrix.size()!=4||matrix[0][0]!=.5f||matrix[1][0]!=.25f||matrix[2][0]!=-.125f||matrix[3][0]!=.75f)return 9;
    if(!reject(48000,2))return 10;
    // Wrong subformat GUID must not be interpreted as PCM.
    wav[59]=0;write();
    try{load_convolution_wav(path,48000,2,false,true);return 11;}catch(const std::exception&){}
    // PCM8 mono samples are allowed outside impulse mode. Zero byte rate
    // is intentionally accepted here, and the odd data chunk needs padding.
    wav={'R','I','F','F',40,0,0,0,'W','A','V','E',
         'f','m','t',' ',16,0,0,0,1,0,1,0,128,187,0,0,0,0,0,0,1,0,8,0,
         'd','a','t','a',3,0,0,0,0,128,192,0};
    write();
    auto sample=load_bounded_wav(path,48000,1,false,false,false);
    if(sample!=std::vector<std::vector<float>>{{-1.f,0.f,.5f}}||!reject(48000,1))return 12;
    wav[4]=39; // Pad exists in the file, but not within the declared RIFF.
    write();
    try{load_bounded_wav(path,48000,1,false,false,false);return 13;}
    catch(const std::runtime_error& e){if(std::string_view(e.what())!="Truncated WAV chunk")return 14;}
    std::filesystem::remove(path);std::puts("CONVOLUTION_WAV passed");
}
