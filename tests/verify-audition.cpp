#include "framework/dsp/graph_audition.hpp"
#include "ui/ui_future.hpp"
#include <cstdio>
#include <chrono>
#include <future>
#include <thread>
using namespace hyperdsp;
int main(){
    const std::string gain=R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":-6},"inputs":[{"source":-1,"weight":1}]}],"output":0})";
    bool ok=true;
    for(auto type:{AuditionSignal::Sine,AuditionSignal::Pink,AuditionSignal::Sweep}){
        auto a=audition_graph(gain,48000,2,type,1000,-12,{});
        ok=ok&&a.ok&&a.dry.size()==48000*2*3&&a.wet.size()==a.dry.size();
        double d=0,w=0;for(size_t i=0;i<a.dry.size();++i){d+=a.dry[i]*a.dry[i];w+=a.wet[i]*a.wet[i];}
        ok=ok&&d>0&&std::abs(10*std::log10(w/d)+6)<.001;
        auto dry=audition_pcm(a,false,-18),wet=audition_pcm(a,true,-18);
        ok=ok&&dry.size()==a.dry.size()*2&&wet.size()==dry.size();
        auto repeat=audition_graph(gain,48000,2,type,1000,-12,{});
        ok=ok&&repeat.dry==a.dry&&repeat.wet==a.wet;
    }
    auto tempo=audition_graph(R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_time_filter:1","params":{"delay_ms":10,"tempo_division":2},"inputs":[{"source":-1,"weight":1}]}],"output":0})",48000,1,AuditionSignal::Sine,1000,-12,{});
    auto manual=audition_graph(R"({"schema":1,"nodes":[{"effect":"native:hyperdsp_time_filter:1","params":{"delay_ms":10},"inputs":[{"source":-1,"weight":1}]}],"output":0})",48000,1,AuditionSignal::Sine,1000,-12,{});
    ok=ok&&tempo.ok&&tempo.timeline_tempo&&manual.ok&&!manual.timeline_tempo&&tempo.wet==manual.wet;
    auto loud=audition_graph(R"({"schema":1,"nodes":[{"effect":"gain","params":{"gain_db":24},"inputs":[{"source":-1,"weight":1}]}],"output":0})",48000,1,AuditionSignal::Sine,1000,0,{});
    auto pcm=audition_pcm(loud,true,0);
    int peak=0;for(size_t i=0;i+1<pcm.size();i+=2){int16_t v=int16_t(uint16_t(pcm[i])|(uint16_t(pcm[i+1])<<8));peak=std::max(peak,std::abs(int(v)));}
    ok=ok&&loud.ok&&peak>8000&&peak<=8232;
    std::vector<uint8_t> wav;
    auto four=[&](const char* s){for(int i=0;i<4;++i)wav.push_back(s[i]);};
    auto u16=[&](unsigned x){wav.push_back(x&255);wav.push_back((x>>8)&255);};
    auto u32=[&](unsigned x){u16(x&65535);u16(x>>16);};
    four("RIFF");u32(36+800*4);four("WAVE");four("fmt ");u32(16);u16(1);u16(2);u32(8000);u32(32000);u16(4);u16(16);four("data");u32(800*4);
    for(int i=0;i<800;++i){u16(8192);u16(57344);}
    auto file=audition_graph(gain,48000,1,AuditionSignal::File,1000,-12,wav);
    ok=ok&&file.ok&&file.rate==8000&&file.channels==2&&file.dry.size()==1600&&std::abs(file.dry[1]+.25)<1e-6;
    wav.pop_back();ok=ok&&!audition_graph(gain,48000,1,AuditionSignal::File,1000,-12,wav).ok;
    wav.push_back(224); // Restore the final PCM byte.
    auto put32=[&](size_t offset,uint32_t value){
        for(unsigned j=0;j<4;++j)wav[offset+j]=static_cast<uint8_t>(value>>(8*j));
    };
    // Odd metadata needs a pad byte. First fmt/data win even if duplicated.
    wav.insert(wav.begin()+12,{'J','U','N','K',1,0,0,0,77,0});
    wav.insert(wav.end(),{'f','m','t',' ',0,0,0,0,'d','a','t','a',0,0,0,0});
    // Preserve acceptance of a final partial header and bytes beyond RIFF.
    wav.insert(wav.end(),{'J','U','N'});
    put32(4,static_cast<uint32_t>(wav.size()-8));
    wav.push_back(0xff);
    GraphAudition padded;
    ok=ok&&decode_audition_wav(wav,padded)&&padded.dry==file.dry;
    // Include a final odd chunk in RIFF, but omit its pad.
    wav.resize(wav.size()-4);
    wav.insert(wav.end(),{'J','U','N','K',1,0,0,0,77});
    put32(4,static_cast<uint32_t>(wav.size()-8));
    GraphAudition missing_pad;
    ok=ok&&!decode_audition_wav(wav,missing_pad)&&missing_pad.error=="Truncated WAV chunk";
    // Unlike the sample/IR reader, audition checks the declared byte rate.
    wav.resize(wav.size()-9);
    put32(4,static_cast<uint32_t>(wav.size()-8));
    put32(38,0);
    GraphAudition wrong_byte_rate;
    ok=ok&&!decode_audition_wav(wav,wrong_byte_rate)&&
       wrong_byte_rate.error=="WAV must be mono/stereo, 8–192 kHz, complete PCM16 frames";
    ok=ok&&!audition_graph("{}",48000,2,AuditionSignal::Sine,1000,-12,{}).ok;
    ok=ok&&!audition_graph(R"({"schema":1,"nodes":[{"effect":"ladspa:/no.so\tbad","inputs":[{"source":-1,"weight":1}]}],"output":0})",48000,2,AuditionSignal::Sine,1000,-12,{}).ok;
    std::promise<void> gate;
    auto gateFuture=gate.get_future();
    std::shared_future<void> pending=std::async(std::launch::async,[&]{gateFuture.wait();});
    std::thread release([&]{std::this_thread::sleep_for(std::chrono::milliseconds(500));gate.set_value();});
    ui::retain_ui_future(pending);
    auto started=std::chrono::steady_clock::now();
    pending = {};
    const auto elapsed=std::chrono::steady_clock::now()-started;
    ui::drain_ui_futures();
    const auto drained=std::chrono::steady_clock::now()-started;
    release.join();
    ok=ok&&elapsed<std::chrono::milliseconds(250)&&drained>=std::chrono::milliseconds(400)&&!ui::ui_futures_accepting();
    // Stop/start symmetry: a restarted module accepts retained futures again.
    ui::start_ui_futures();
    std::shared_future<void> ready=std::async(std::launch::async,[]{});
    ui::retain_ui_future(ready);
    ui::drain_ui_futures();
    ui::start_ui_futures();
    ok=ok&&ui::ui_futures_accepting();
    std::printf("AUDITION_CORE_PASS=%d ceiling_peak=%d file=%u/%u\n",ok,peak,file.rate,file.channels);
    return ok?0:1;
}
