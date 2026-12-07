#pragma once
#include <algorithm>
#include <vector>
#include <stdexcept>
#include <cmath>
#include <bit>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cstdint>
#include <samplerate.h>
#include <numeric>
namespace hyperdsp {
// Bounded RIFF/WAVE reader. Load on a preparation worker, never in rendering.
// Accept PCM16/24/32 and IEEE float32, with offline bandlimited conversion to the stream rate.
inline std::vector<std::vector<float>> load_bounded_wav(const std::filesystem::path& path,unsigned rate,unsigned channels,bool normalize,bool matrix,bool impulse){
    if(rate<8000||rate>192000||channels<1||channels>8)throw std::invalid_argument("Invalid stream format");
    constexpr size_t max_file=32*1024*1024;
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    auto length=file.tellg();
    if(!file||length<12||length>std::streamoff(max_file))throw std::runtime_error("Missing, invalid or oversized WAV file");
    std::vector<unsigned char> b(static_cast<size_t>(length));
    file.seekg(0);if(!file.read(reinterpret_cast<char*>(b.data()),b.size()))throw std::runtime_error("WAV read failed");
    auto u16=[&](size_t p){return unsigned(b[p])|(unsigned(b[p+1])<<8);};
    auto u32=[&](size_t p){return uint32_t(b[p])|(uint32_t(b[p+1])<<8)|(uint32_t(b[p+2])<<16)|(uint32_t(b[p+3])<<24);};
    auto is=[&](size_t p,const char* s){return std::memcmp(b.data()+p,s,4)==0;};
    if(!is(0,"RIFF")||!is(8,"WAVE")||u32(4)<4||uint64_t(u32(4))+8>b.size())throw std::runtime_error("Invalid RIFF/WAVE container");
    size_t end=size_t(u32(4))+8,fmt=0,fmt_size=0,data=0,data_size=0;
    for(size_t p=12;p+8<=end;){
        size_t n=u32(p+4),start=p+8;
        if(n>end-start||n+(n&1)>end-start)throw std::runtime_error("Truncated WAV chunk");
        if(is(p,"fmt ")&&!fmt){fmt=start;fmt_size=n;}
        if(is(p,"data")&&!data){data=start;data_size=n;}
        p=start+n+(n&1);
    }
    if(!fmt||fmt_size<16||!data||!data_size)throw std::runtime_error("Missing WAV format or samples");
    unsigned type=u16(fmt),count=u16(fmt+2),sr=u32(fmt+4),align=u16(fmt+12),bits=u16(fmt+14);
    if(type==0xfffe){
        // KSDATAFORMAT_SUBTYPE_PCM / IEEE_FLOAT share the same GUID tail.
        static constexpr unsigned char guid_tail[]={0,0,0,0,16,0,128,0,0,170,0,56,155,113};
        if(fmt_size<40||u16(fmt+16)<22||size_t(u16(fmt+16))+18>fmt_size||
            u16(fmt+18)!=bits||std::memcmp(b.data()+fmt+26,guid_tail,sizeof(guid_tail))!=0)
            throw std::runtime_error("Unsupported extensible WAV subformat or valid bits");
        type=u16(fmt+24);
    }
    if(!((type==1&&(bits==16||bits==24||bits==32||(!impulse&&bits==8)))||(type==3&&bits==32)))
        throw std::runtime_error(impulse?"Use PCM16/24/32 or float32 WAV":"Use PCM8/16/24/32 or float32 WAV");
    if(sr<8000||sr>192000||(matrix?(channels!=2||count!=4):(count!=1&&count!=channels))||align!=count*(bits/8)||data_size%align)
        throw std::runtime_error("WAV rate must be 8–192 kHz and layout mono/matching channels, or four-channel true stereo for a stereo stream");
    size_t frames=data_size/align;
    if(!frames||frames>size_t(sr)*(impulse?4:10))throw std::runtime_error(impulse?"IR exceeds four seconds":"Sample exceeds ten seconds");
    std::vector<std::vector<float>> result(count,std::vector<float>(frames));
    for(size_t i=0;i<frames;++i)for(unsigned c=0;c<count;++c){
        size_t p=data+i*align+c*(bits/8);
        float v=0;
        if(type==3)v=std::bit_cast<float>(u32(p));
        else if(bits==8)v=(int(b[p])-128)/128.f;
        else if(bits==16){auto x=u16(p);v=float(int(x)-(x>=32768?65536:0))/32768.f;}
        else if(bits==24){auto x=u16(p)|(unsigned(b[p+2])<<16);v=float(int(x)-(x>=8388608?16777216:0))/8388608.f;}
        else v=float(std::bit_cast<int32_t>(u32(p)))/2147483648.f;
        if(!std::isfinite(v)||std::abs(v)>16)throw std::runtime_error("Invalid WAV sample");
        result[c][i]=v;
    }
    if(sr!=rate){
        const double ratio=double(rate)/sr;
        const auto output_frames=size_t((uint64_t(frames)*rate+sr-1)/sr);
        // Zero-pad to an exact rational-rate boundary; enough trailing
        // input is provided even when the IR is shorter than one output frame.
        const size_t period=sr/std::gcd(sr,rate);
        const size_t padded=((frames+period-1)/period)*period+period;
        for(auto& channel:result){
            channel.resize(padded,0);
            std::vector<float> converted(output_frames);
            SRC_DATA data{};
            data.data_in=channel.data();data.input_frames=long(padded);
            data.data_out=converted.data();data.output_frames=long(output_frames);
            data.src_ratio=ratio;data.end_of_input=1;
            const int error=src_simple(&data,SRC_SINC_BEST_QUALITY,1);
            if(error||data.output_frames_gen!=long(output_frames))
                throw std::runtime_error("WAV resampling failed");
            // An IR is a sequence of filter coefficients, not playback
            // audio: compensate sample-density changes to preserve gain.
            if(impulse)for(float& v:converted)v=float(v/ratio);
            channel=std::move(converted);
        }
    }
    if(normalize){
        float peak=0;
        for(const auto& channel:result)for(float v:channel)peak=std::max(peak,std::abs(v));
        if(peak>0)for(auto& channel:result)for(float& v:channel)v/=peak;
    }
    for(const auto& channel:result)for(float v:channel)
        if(!std::isfinite(v)||std::abs(v)>16)throw std::runtime_error("Invalid converted WAV sample");
    return result;
}
}
