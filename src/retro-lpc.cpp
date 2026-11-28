#include "retro-lpc.hpp"
#include "tms5220_core.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
namespace hyperdsp {
namespace {
int hex_digit(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
bool validate_frames(const std::vector<uint8_t>& bytes){
    size_t bit=0;
    auto read=[&](unsigned n){
        if(bit+n>bytes.size()*8)return -1;
        int value=0;
        for(unsigned i=0;i<n;++i,++bit)value=(value<<1)|((bytes[bit/8]>>(bit%8))&1);
        return value;
    };
    bool coefficients=false;
    for(unsigned frame=0;frame<380;++frame){
        const int energy=read(4);
        if(energy<0)return false;
        if(energy==15){
            // Exactly one stop frame, with only zero padding to byte boundary.
            if(!frame||bytes.size()*8-bit>7)return false;
            while(bit<bytes.size()*8)if(read(1)!=0)return false;
            return true;
        }
        if(!energy)continue;
        const int repeat=read(1),pitch=read(6);
        if(repeat<0||pitch<0)return false;
        if(repeat){if(!coefficients)return false;continue;}
        constexpr unsigned widths[]={5,5,4,4,4,4,4,3,3,3};
        for(unsigned k=0;k<(pitch?10u:4u);++k)if(read(widths[k])<0)return false;
        coefficients=true;
    }
    return false;
}
}
namespace {
constexpr unsigned frame_samples=200,analysis_samples=300;
struct BitWriter {
    std::vector<uint8_t> bytes;
    unsigned bit=0;
    void put(unsigned value,unsigned width){
        for(unsigned j=width;j>0;--j){
            if(!bit)bytes.push_back(0);
            bytes.back()|=uint8_t(((value>>(j-1))&1u)<<bit);
            bit=(bit+1)%8;
        }
    }
    std::string hex()const{
        std::string result;result.reserve(bytes.size()*2);
        constexpr char digits[]="0123456789abcdef";
        for(uint8_t v:bytes){result+=digits[v>>4];result+=digits[v&15];}
        return result;
    }
};
template<class T> unsigned nearest(const T* table,unsigned begin,unsigned end,double target){
    unsigned best=begin;
    for(unsigned i=begin+1;i<end;++i)
        if(std::abs(double(table[i])-target)<std::abs(double(table[best])-target))best=i;
    return best;
}
double sinc(double x){return std::abs(x)<1e-9?1:std::sin(std::numbers::pi*x)/(std::numbers::pi*x);}
std::vector<double> at_chip_rate(std::span<const int16_t> pcm,unsigned rate){
    std::vector<double> out((pcm.size()*lpc_rate+rate-1)/rate);
    if(rate==lpc_rate){
        std::copy(pcm.begin(),pcm.end(),out.begin());return out;
    }
    // Windowed-sinc anti-alias resampling to the chip's native rate.
    constexpr int radius=32;
    const double cutoff=0.90*lpc_rate/rate;
    for(size_t i=0;i<out.size();++i){
        const double p=double(i)*rate/lpc_rate;
        const int center=int(p);
        double sum=0,weight=0;
        for(int j=-radius;j<=radius;++j){
            const int n=center+j;
            const double distance=p-n;
            if(std::abs(distance)>radius)continue;
            const double w=cutoff*sinc(cutoff*distance)*(.5+.5*std::cos(std::numbers::pi*distance/radius));
            if(n>=0&&size_t(n)<pcm.size())sum+=w*pcm[size_t(n)];
            weight+=w;
        }
        out[i]=sum/weight;
    }
    return out;
}
unsigned period_of(const std::array<double,analysis_samples>& x){
    std::array<double,161> corr{};
    // Normalized correlation; prefer the first strong local maximum
    // to reduce doubling of a periodic fundamental.
    for(unsigned lag=14;lag<=160;++lag){
        double cross=0,a=0,b=0;
        for(unsigned j=0;j+lag<x.size();++j){
            cross+=x[j]*x[j+lag];a+=x[j]*x[j];b+=x[j+lag]*x[j+lag];
        }
        if(a*b>1) corr[lag]=cross/std::sqrt(a*b);
    }
    double peak=.50;
    for(unsigned lag=15;lag<=159;++lag)
        if(corr[lag]>=corr[lag-1]&&corr[lag]>corr[lag+1])peak=std::max(peak,corr[lag]);
    for(unsigned lag=15;lag<=159;++lag)
        if(corr[lag]>=std::max(.50,peak*.88)&&corr[lag]>=corr[lag-1]&&corr[lag]>corr[lag+1])return lag;
    return 0;
}
}
bool encode_tms5220_pcm(std::span<const int16_t> pcm,unsigned rate,std::string& hex){
    if((rate!=8000&&rate!=22050)||pcm.empty()||pcm.size()>size_t(rate)*9)return false;
    const auto input=at_chip_rate(pcm,rate);
    // Low-pass only the pitch estimate; use the full bandwidth for LPC.
    std::vector<double> pitch_signal(input.size());
    double low=0;
    for(size_t i=0;i<input.size();++i){low+=.55*(input[i]-low);pitch_signal[i]=low;}
    BitWriter writer;
    const auto& chip=tms5220_coeff;
    for(size_t base=0;base<input.size();base+=frame_samples){
        double power=0;
        for(size_t i=base;i<std::min(input.size(),base+frame_samples);++i)power+=input[i]*input[i];
        const double rms=std::sqrt(power/frame_samples);
        if(rms<32){writer.put(0,4);continue;}
        std::array<double,analysis_samples> window{},pitch{};
        double window_power=0,mean=0;
        for(unsigned j=0;j<analysis_samples;++j){
            const int64_t n=int64_t(base)+j-50;
            if(n>=0&&size_t(n)<input.size()){window[j]=input[size_t(n)];pitch[j]=pitch_signal[size_t(n)];}
            mean+=window[j]/analysis_samples;
        }
        const unsigned period=period_of(pitch);
        const unsigned order=period?10:4;
        for(unsigned j=0;j<analysis_samples;++j){
            const double w=.54-.46*std::cos(2*std::numbers::pi*j/(analysis_samples-1));
            window[j]=(window[j]-mean)*w;window_power+=w*w;
        }
        std::array<double,11> autocorr{},coeff{},next{};
        for(unsigned k=0;k<=order;++k)
            for(unsigned j=k;j<analysis_samples;++j)autocorr[k]+=window[j]*window[j-k];
        // Levinson-Durbin recursion, with a tiny diagonal load for
        // stability on nearly periodic/degenerate windows. The decoder
        // uses the negative-predictor reflection coefficient convention.
        double error=std::max(1.,autocorr[0]*1.0001);
        std::array<unsigned,10> k_codes{};
        for(unsigned k=1;k<=order;++k){
            double residual=autocorr[k];
            for(unsigned j=1;j<k;++j)residual+=coeff[j]*autocorr[k-j];
            const double reflection=std::clamp(-residual/error,-.98,.98);
            next=coeff;next[k]=reflection;
            for(unsigned j=1;j<k;++j)next[j]=coeff[j]+reflection*coeff[k-j];
            coeff=next;error=std::max(1.,error*(1-reflection*reflection));
            k_codes[k-1]=nearest(chip.ktable[k-1],0,1u<<chip.kbits[k-1],512*reflection);
        }
        const unsigned pitch_code=period?nearest(chip.pitchtable,1,64,period):0;
        // Derive excitation energy from the prediction residual and the
        // chip's actual chirp / noise levels; this is an encoder gain
        // estimate, not an original TI recording studio calibration.
        double excitation=64;
        if(period){
            const unsigned samples=chip.pitchtable[pitch_code];
            double sum=0;
            for(unsigned j=0;j<samples;++j){
                const double v=chip.chirptable[std::min(j,51u)];sum+=v*v;
            }
            excitation=std::max(1.,std::sqrt(sum/samples));
        }
        const double residual_rms=std::max(rms*.035,std::sqrt(error/window_power));
        const unsigned energy=nearest(chip.energytable,1,15,residual_rms/(2*excitation));
        writer.put(energy,4);writer.put(0,1);writer.put(pitch_code,6);
        for(unsigned k=0;k<order;++k)writer.put(k_codes[k],chip.kbits[k]);
    }
    writer.put(15,4);
    if(!validate_frames(writer.bytes))return false;
    hex=writer.hex();return true;
}
bool render_tms5220(std::string_view hex,std::vector<int16_t>& out){
    if(hex.empty()||hex.size()>8192)return false;
    std::vector<uint8_t> bytes;
    int high=-1;
    for(char c:hex){
        if(c==' '||c=='\t'||c=='\r'||c=='\n')continue;
        int n=hex_digit(c);
        if(n<0)return false;
        if(high<0)high=n;else{bytes.push_back(uint8_t(high*16+n));high=-1;}
    }
    if(high>=0||bytes.empty()||!validate_frames(bytes))return false;
    // The 16-byte FIFO starts speech at nine bytes. One trailing zero
    // byte prevents FIFO-empty from masking a byte-aligned stop frame.
    bytes.resize(std::max<size_t>(9,bytes.size()+1),0);
    tms5220_state chip{};
    tms5220_reset(&chip,TMS5220_IS_5220);
    tms5220_data_w(&chip,0x60);
    std::vector<int16_t> candidate;
    candidate.reserve(lpc_rate*10);
    size_t pos=0;
    do {
        while(pos<bytes.size()&&chip.m_DDIS&&chip.m_fifo_count<FIFO_SIZE)
            tms5220_data_w(&chip,bytes[pos++]);
        int16_t sample=0;tms5220_process(&chip,&sample,1);
        candidate.push_back(sample);
        if(candidate.size()>=lpc_rate*10)return false;
    }while(chip.m_SPEN||chip.m_TALKD||chip.m_TALK);
    if(pos!=bytes.size())return false;
    out=std::move(candidate);
    return true;
}
}
