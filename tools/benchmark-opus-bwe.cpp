// Decode exactly the same encoded packets with BWE disabled/enabled.
// Decoder complexity 4 permits BWE but not LACE, NoLACE or deep PLC.
#include <opus.h>
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>
using namespace std;
void check(int code){if(code!=OPUS_OK)throw runtime_error(opus_strerror(code));}
int main(int argc,char** argv)try{
    if(argc!=4)throw runtime_error("usage: opus-bwe input.f32 conventional.f32 bwe.f32 (48kHz mono native float32)");
    ifstream in(argv[1],ios::binary);
    ofstream old(argv[2],ios::binary),enhanced(argv[3],ios::binary);
    if(!in||!old||!enhanced)throw runtime_error("Unable to open files");
    int err=0;
    unique_ptr<OpusEncoder,decltype(&opus_encoder_destroy)> enc(opus_encoder_create(48000,1,OPUS_APPLICATION_VOIP,&err),opus_encoder_destroy);check(err);
    check(opus_encoder_ctl(enc.get(),OPUS_SET_BITRATE(24000)));
    check(opus_encoder_ctl(enc.get(),OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE)));
    check(opus_encoder_ctl(enc.get(),OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_WIDEBAND)));
    check(opus_encoder_ctl(enc.get(),OPUS_SET_BANDWIDTH(OPUS_BANDWIDTH_WIDEBAND)));
    unique_ptr<OpusDecoder,decltype(&opus_decoder_destroy)> dec[2]={{nullptr,opus_decoder_destroy},{nullptr,opus_decoder_destroy}};
    for(unsigned i=0;i<2;++i){
        dec[i].reset(opus_decoder_create(48000,1,&err));check(err);
        check(opus_decoder_ctl(dec[i].get(),OPUS_SET_COMPLEXITY(4)));
        check(opus_decoder_ctl(dec[i].get(),OPUS_SET_OSCE_BWE(int(i))));
    }
    array<float,960> pcm{},out{};
    array<unsigned char,4000> packet{};
    unsigned frames=0,eligible=0;uint64_t ns[2]={};
    while(in.read(reinterpret_cast<char*>(pcm.data()),sizeof(pcm))){
        if(!all_of(pcm.begin(),pcm.end(),[](float x){return isfinite(x)&&abs(x)<=1.f;}))throw runtime_error("Invalid input PCM");
        int n=opus_encode_float(enc.get(),pcm.data(),960,packet.data(),packet.size());
        if(n<=0)throw runtime_error("Encode failed");
        ++frames;
        // TOC configurations 8..11 are SILK-only WB. BWE requires these.
        if((packet[0]>>3)>=8&&(packet[0]>>3)<=11)++eligible;
        // Alternate decoder timing order to reduce warm-cache bias.
        for(unsigned j=0;j<2;++j){
            unsigned i=(j+frames)%2;
            auto begin=chrono::steady_clock::now();
            int got=opus_decode_float(dec[i].get(),packet.data(),n,out.data(),960,0);
            ns[i]+=chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now()-begin).count();
            if(got!=960||!all_of(out.begin(),out.end(),[](float x){return isfinite(x);}))throw runtime_error("Decode failed");
            (i?enhanced:old).write(reinterpret_cast<const char*>(out.data()),sizeof(out));
        }
    }
    if(frames<50||eligible<frames*9/10||!old||!enhanced)throw runtime_error("Need >=1 second and >=90% eligible SILK WB packets");
    printf("{\"frames\":%u,\"silk_wb_frames\":%u,\"baseline_decode_mean_us\":%.3f,\"bwe_decode_mean_us\":%.3f}\n",frames,eligible,ns[0]/1000./frames,ns[1]/1000./frames);
    return 0;
}catch(const exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
