// Explicit device selection; never opens a device merely to enumerate it.
#include "framework/dsp/convolution_wav.hpp"
#include <RtAudio.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>
struct Audition {
    hyperdsp::Convolution convolution;
    unsigned channels=2;
    float mix=.25f;
    std::atomic<unsigned> xruns{0};
    static int callback(void* output,void* input,unsigned frames,double,RtAudioStreamStatus status,void* user){
        auto& s=*static_cast<Audition*>(user);
        if(status)s.xruns.fetch_add(1,std::memory_order_relaxed);
        auto* out=static_cast<float*>(output);
        if(!out)return 2;
        if(input)std::memmove(out,input,sizeof(float)*frames*s.channels);
        else std::fill_n(out,frames*s.channels,0.f);
        std::array<float*,8> planes{};
        for(unsigned c=0;c<s.channels;++c)planes[c]=out+c*frames;
        s.convolution.process(planes.data(),s.channels,frames,s.mix,.25f);
        for(unsigned i=0;i<frames*s.channels;++i)out[i]=std::clamp(out[i],-0.8f,0.8f);
        return 0;
    }
};
static unsigned number(const char* s,unsigned low,unsigned high){
    std::string value=s;size_t pos=0;auto n=std::stoul(value,&pos);
    if(pos!=value.size()||n<low||n>high)throw std::invalid_argument("Numeric argument out of range");
    return unsigned(n);
}
static void usage(){
    std::cout<<"hyperdsp-audition [--api NAME] --list\n"
             <<"hyperdsp-audition [--api NAME] --play INPUT_ID OUTPUT_ID IR.wav RATE CHANNELS SECONDS\n"
             <<"Explicit live monitoring, 25% wet, -12 dB output, hard output clamp. Use headphones to avoid feedback.\n";
}
int main(int argc,char** argv){
    try{
        if(argc==1||(argc==2&&std::string(argv[1])=="--help")){usage();return 0;}
        if(argc==2&&std::string(argv[1])=="--self-test"){
            Audition state;state.channels=2;state.mix=1;
            state.convolution.prepare(48000,2,{{.5f}});
            std::array<float,8> in{.4f,.2f,0,0,-.4f,-.2f,0,0},out{};
            Audition::callback(out.data(),in.data(),4,0,0,&state);
            if(std::abs(out[0]-.05f)>1e-6||std::abs(out[4]+.05f)>1e-6)return 1;
            Audition::callback(out.data(),nullptr,4,0,RTAUDIO_INPUT_OVERFLOW,&state);
            if(state.xruns!=1||std::any_of(out.begin(),out.end(),[](float x){return std::abs(x)>1e-6;}))return 1;
            std::cout<<"Audition callback: stereo convolution, gain, null input and xrun accounting passed\n";return 0;
        }
        if(argc==2&&std::string(argv[1])=="--apis"){
            std::vector<RtAudio::Api> apis;RtAudio::getCompiledApi(apis);
            for(auto api:apis)std::cout<<RtAudio::getApiName(api)<<"\n";
            return 0;
        }
        auto api=RtAudio::UNSPECIFIED;
        if(argc>=4&&std::string(argv[1])=="--api"){
            api=RtAudio::getCompiledApiByName(argv[2]);if(api==RtAudio::UNSPECIFIED)throw std::invalid_argument("Unknown audio API; use --apis");
            argc-=2;argv+=2;
        }
        bool list=argc==2&&std::string(argv[1])=="--list";
        if(!list&&(argc!=8||std::string(argv[1])!="--play")){usage();return 2;}
        RtAudio audio(api);
        unsigned count=audio.getDeviceCount();
        if(list){
            for(unsigned i=0;i<count;++i){auto d=audio.getDeviceInfo(i);if(d.probed)std::cout<<i<<" "<<d.name<<" in="<<d.inputChannels<<" out="<<d.outputChannels<<"\n";}
            return 0;
        }
        if(!count)throw std::runtime_error("No audio devices");
        unsigned input=number(argv[2],0,count-1),output=number(argv[3],0,count-1);
        unsigned rate=number(argv[5],8000,192000),channels=number(argv[6],1,2),seconds=number(argv[7],1,300);
        auto in=audio.getDeviceInfo(input),out=audio.getDeviceInfo(output);
        if(!in.probed||!out.probed||in.inputChannels<channels||out.outputChannels<channels)throw std::runtime_error("Unsupported device layout");
        Audition state;state.channels=channels;
        state.convolution.prepare(rate,channels,hyperdsp::load_convolution_wav(argv[4],rate,channels));
        RtAudio::StreamParameters ip{},op{};ip.deviceId=input;ip.nChannels=channels;op.deviceId=output;op.nChannels=channels;
        RtAudio::StreamOptions options{};options.flags=RTAUDIO_NONINTERLEAVED;
        unsigned frames=256;
        audio.openStream(&op,&ip,RTAUDIO_FLOAT32,rate,&frames,Audition::callback,&state,&options);
        try{
            audio.startStream();
            std::this_thread::sleep_for(std::chrono::seconds(seconds));
            if(audio.isStreamRunning())audio.stopStream();
            audio.closeStream();
        }catch(...){if(audio.isStreamOpen())audio.closeStream();throw;}
        std::cout<<"xrun callbacks: "<<state.xruns.load()<<"\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
