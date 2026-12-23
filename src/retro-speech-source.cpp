#include <obs-module.h>
#include "framework/obs/runtime_properties.hpp"
#include "retro-lpc.hpp"
#include "retro-klatt.hpp"
#include "retro-sc01.hpp"
#include "retro-sp0256.hpp"
#include "retro-tract.hpp"
#include <util/platform.h>
#include <callback/proc.h>
#include <callback/calldata.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <charconv>
#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <memory>
#include <util/bmem.h>
#include "platform/speech_process.hpp"
#include <locale>
#include <sstream>
#include <iomanip>
#if defined(_WIN32) && defined(HYPERDSP_WITH_BUILDER)
#include <QProcess>
#include <QFileInfo>
#include <QDir>
#include <QProcessEnvironment>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#endif

namespace {
using namespace std::chrono_literals;
constexpr unsigned sam_rate=22050;
constexpr size_t sam_capacity=10*sam_rate;
constexpr const char* unavailable="SAM backend unavailable";
constexpr const char* invalid_text="Invalid text (1-80 supported ASCII characters required)";
using Render=int(*)(const char*,unsigned,unsigned,unsigned,unsigned,int,int,uint8_t*,size_t,size_t*);
using Version=unsigned(*)();
// Historical code is never shipped. Only a fixed user-managed runtime
// location is accepted, not a scene path or a general system search.
struct Backend {
    void* module=nullptr;
    Render render=nullptr;
    Backend()=default;
    bool load(){
        if(render)return true;
        using namespace hyperdsp::platform;
        const auto root=external_runtime_root();
        if(!root.is_absolute())return false;
#ifdef _WIN32
        constexpr auto filename="voice_sam_experimental.dll";
#elif defined(__APPLE__)
        constexpr auto filename="libvoice_sam_experimental.dylib";
#else
        constexpr auto filename="libvoice_sam_experimental.so";
#endif
        auto path=root/"sam"/filename;
        std::error_code ec;
        if(!std::filesystem::is_regular_file(path,ec)||ec)return false;
        module=open_library(utf8_path(path));
        if(module){
            auto version=library_symbol<Version>(module,"voice_sam_abi_version");
            if(version&&version()==1)render=library_symbol<Render>(module,"voice_sam_render");
            if(!render){close_library(module);module=nullptr;}
        }
        return render!=nullptr;
    }
    ~Backend(){if(module)hyperdsp::platform::close_library(module);}
    Backend(const Backend&)=delete;
    Backend& operator=(const Backend&)=delete;
};
std::mutex render_gate; // historical reference has global state; workers only.
struct Request {
    std::string text,sequence,lpc_frames,tract_score,klatt80_script,sc01_script,sp0256_script;
    bool sequence_mode=false;
    hyperdsp::TractGeometry tract_geometry=hyperdsp::TractGeometry::Illustrative;
    hyperdsp::TractVoice tract_voice;
    hyperdsp::KlattOptions klatt80_options;
    hyperdsp::Sc01Options sc01_options;
    hyperdsp::Sp0256Options sp0256_options;
    int engine=0; // 0 SAM, 1–5 Klatt, 6 classic eSpeak, 7 Anika Robot, 8 TMS5220 LPC, 9 TMS5220 text, 10 vocal tract, 11 vocal tract text, 12 Echo II, 13 Klatt-80, 14 SC-01-style, 15 SP0256-style, -1 unknown
    unsigned pitch=64,speed=72,mouth=128,throat=128;
    unsigned tract_expression=0,espeak_range=50,espeak_gap=0;
    bool sing=false,phonetic=false;
    unsigned repeat_count=1,repeat_gap=0,dac_bits=8,sample_hold=1;
    float volume=1;
};
bool valid(const std::string& text){
    if(text.empty()||text.size()>80)return false;
    bool meaningful=false;
    for(unsigned char c:text){
        const bool alnum=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');
        meaningful|=alnum;
        if(!alnum&&std::string_view(" .,!?'-/").find(char(c))==std::string_view::npos)return false;
    }
    return meaningful;
}
struct Cue {
    std::string text;
    std::array<unsigned,4> voice{};
    size_t pause_samples=0;
    bool silence=false;
    unsigned repeats=1;
};
std::string_view trim(std::string_view s){
    const auto first=s.find_first_not_of(" \t\r");
    if(first==std::string_view::npos)return {};
    return s.substr(first,s.find_last_not_of(" \t\r")-first+1);
}
bool number(std::string_view& rest,unsigned& value,unsigned lo,unsigned hi){
    rest=trim(rest);
    const auto end=rest.find_first_of(" \t\r");
    const auto token=rest.substr(0,end);
    if(token.empty())return false;
    const auto parsed=std::from_chars(token.data(),token.data()+token.size(),value);
    if(parsed.ec!=std::errc{}||parsed.ptr!=token.data()+token.size()||value<lo||value>hi)return false;
    rest=end==std::string_view::npos?std::string_view{}:trim(rest.substr(end));
    return true;
}
bool parse_sequence(const Request& r,std::vector<Cue>& cues){
    std::array<unsigned,4> voice{r.pitch,r.speed,r.mouth,r.throat};
    if(!r.sequence_mode){
        if(!valid(r.text))return false;
        cues.push_back({r.text,voice,0,false});return true;
    }
    if(r.sequence.empty()||r.sequence.size()>2048)return false;
    std::string_view rest=r.sequence;
    unsigned lines=0,phrases=0,tempo=120,repeats=1;
    bool pending_repeat=false;
    while(!rest.empty()){
        if(++lines>32)return false;
        const auto end=rest.find('\n');
        auto line=trim(rest.substr(0,end));
        rest=end==std::string_view::npos?std::string_view{}:rest.substr(end+1);
        if(line.empty())continue;
        if(line.starts_with("@voice ")){
            line.remove_prefix(7);
            for(auto& n:voice)if(!number(line,n,1,255))return false;
            if(!line.empty())return false;
        }else if(line.starts_with("@pause ")){
            line.remove_prefix(7);
            unsigned ms=0;
            if(!number(line,ms,0,5000)||!line.empty())return false;
            cues.push_back({{},voice,size_t(ms)*sam_rate/1000,true});
        }else if(line.starts_with("@tempo ")){
            line.remove_prefix(7);
            if(!number(line,tempo,40,300)||!line.empty())return false;
        }else if(line.starts_with("@rest ")){
            line.remove_prefix(6);
            unsigned ticks=0;
            if(!number(line,ticks,1,32)||!line.empty())return false;
            cues.push_back({{},voice,(size_t(ticks)*sam_rate*15+tempo/2)/tempo,true});
        }else if(line.starts_with("@repeat ")){
            line.remove_prefix(8);
            if(pending_repeat||!number(line,repeats,1,8)||!line.empty())return false;
            pending_repeat=true;
        }else{
            if(phrases+repeats>8||!valid(std::string(line)))return false;
            phrases+=repeats;
            cues.push_back({std::string(line),voice,0,false,repeats});repeats=1;pending_repeat=false;
        }
    }
    return phrases>0&&!pending_repeat;
}
struct State {
    explicit State(obs_source_t* s):source(s){}
    obs_source_t* source;
    Backend backend;
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    std::atomic<uint64_t> generation{0};
    std::atomic<bool> has_render{false};
    bool closing=false,pending=false,replay=false;
    Request request;
    const char* status="Ready";
    bool current(uint64_t g)const{return generation.load(std::memory_order_acquire)==g;}
    void report(uint64_t g,const char* value){
        bool changed=false;
        {
            std::lock_guard lock(mutex);
            if(!closing&&current(g)&&std::string_view(status)!=value){status=value;changed=true;}
        }
        if(changed&&!obs_source_removed(source))obs_source_update_properties(source);
    }
    bool stop(){
        std::lock_guard lock(mutex);
        if(closing)return false;
        ++generation;pending=false;status="Stopped";cv.notify_all();return true;
    }
    bool enqueue(bool repeat,Request r={}){
        std::lock_guard lock(mutex);
        if(closing)return false;
        ++generation;pending=true;replay=repeat;
        request=std::move(r);
        status="Queued";cv.notify_all();return true;
    }
};
// The separately licensed renderer is a private package asset, never
// a program discovered on PATH or selected by an OBS scene.
std::string klatt_program(){
#ifndef _WIN32
    using namespace hyperdsp::platform;
    char* raw=obs_module_file("retro-runtime/espeak-ng");
    if(!raw)return {};
    auto path=native_path(raw);bfree(raw);
    std::error_code ec;path=std::filesystem::absolute(path,ec);
    if(ec||!speech_executable(path))return {};
    const auto data=path.parent_path()/"espeak-ng-data";
    for(const char* required:{"phondata","phonindex","phontab","intonations","en_dict","lang/gmw/en-US","voices/!v/klatt","voices/!v/klatt2","voices/!v/klatt3","voices/!v/klatt4","voices/!v/klatt5","voices/!v/anikaRobot"})
        if(!std::filesystem::is_regular_file(data/required,ec)||ec)return {};
    return utf8_path(path);
#elif defined(HYPERDSP_WITH_BUILDER)
#ifdef _WIN32
    const char* asset="retro-runtime/espeak-ng.exe";
#else
    const char* asset="retro-runtime/espeak-ng";
#endif
    char* path=obs_module_file(asset);
    if(!path)return {};
    QFileInfo executable(QString::fromUtf8(path));bfree(path);
    if(!executable.isFile()||!executable.isExecutable())return {};
    const QDir data(executable.absolutePath()+"/espeak-ng-data");
    for(const char* required:{"phondata","phonindex","phontab","intonations","en_dict","lang/gmw/en-US","voices/!v/klatt","voices/!v/klatt2","voices/!v/klatt3","voices/!v/klatt4","voices/!v/klatt5","voices/!v/anikaRobot"})
        if(!QFileInfo(data.filePath(QString::fromUtf8(required))).isFile())return {};
    return executable.absoluteFilePath().toUtf8().toStdString();
#else
    return {};
#endif
}
// Only a package-owned executable and fixed local firmware asset are
// resolved. Scene settings cannot select programs, disks or arguments.
struct EchoAssets {std::string helper,disk;};
EchoAssets echo_assets(){
    EchoAssets a;
#ifndef _WIN32
    using namespace hyperdsp::platform;
    auto helper=[&](std::filesystem::path path){
        std::error_code ec;path=std::filesystem::absolute(path,ec);
        if(!ec&&speech_executable(path))a.helper=utf8_path(path);
    };
    auto disk=[&](std::filesystem::path path){
        std::error_code ec;path=std::filesystem::absolute(path,ec);
        if(ec||!std::filesystem::is_regular_file(path,ec)||ec)return;
        auto size=std::filesystem::file_size(path,ec);
        if(!ec&&size>0&&size<=4*1024*1024)a.disk=utf8_path(path);
    };
    const auto root=external_runtime_root();
    if(root.is_absolute()){
        helper(root/"echotalk"/"say");disk(root/"echotalk"/"textalker.dsk");
    }
    if(!exclusive_runtime_root()){
        if(a.helper.empty())if(char* path=obs_module_file("retro-historical/echotalk/say")){
            auto p=native_path(path);bfree(path);helper(p);
        }
        if(a.disk.empty())if(char* path=obs_module_config_path("retro-historical/echotalk/textalker.dsk")){
            auto p=native_path(path);bfree(path);disk(p);
        }
    }
#elif defined(HYPERDSP_WITH_BUILDER)
#ifdef _WIN32
    const char* asset="retro-historical/echotalk/say.exe";
#else
    const char* asset="retro-historical/echotalk/say";
#endif
    const auto root=hyperdsp::platform::external_runtime_root();
    if(root.is_absolute()){
#ifdef _WIN32
        auto helper=root/"echotalk"/"say.exe";
#else
        auto helper=root/"echotalk"/"say";
#endif
        QFileInfo h(QString::fromUtf8(hyperdsp::platform::utf8_path(helper).c_str()));
        QFileInfo d(QString::fromUtf8(hyperdsp::platform::utf8_path(root/"echotalk"/"textalker.dsk").c_str()));
        if(h.isFile()&&h.isExecutable())a.helper=h.absoluteFilePath().toUtf8().toStdString();
        if(d.isFile()&&d.size()>0&&d.size()<=4*1024*1024)a.disk=d.absoluteFilePath().toUtf8().toStdString();
    }
    if(!hyperdsp::platform::exclusive_runtime_root()){
        if(a.helper.empty())if(char* path=obs_module_file(asset)){
            QFileInfo f(QString::fromUtf8(path));bfree(path);
            if(f.isFile()&&f.isExecutable())a.helper=f.absoluteFilePath().toUtf8().toStdString();
        }
        if(a.disk.empty())if(char* path=obs_module_config_path("retro-historical/echotalk/textalker.dsk")){
            QFileInfo f(QString::fromUtf8(path));bfree(path);
            if(f.isFile()&&f.size()>0&&f.size()<=4*1024*1024)a.disk=f.absoluteFilePath().toUtf8().toStdString();
        }
    }
#endif
    return a;
}
bool render_echo(State& s,uint64_t g,const EchoAssets& a,const Cue& cue,std::vector<int16_t>& out){
#if !defined(_WIN32) || defined(HYPERDSP_WITH_BUILDER)
    std::string bytes;
#ifndef _WIN32
    using namespace hyperdsp::platform;
    SpeechWorkspace tmp;
    if(!tmp.valid()||!s.current(g))return false;
    const auto input=tmp.path()/"text.txt",output=tmp.path()/"speech.wav";
    {std::ofstream f(input,std::ios::binary);f<<cue.text;if(!f)return false;}
    const int pitch=std::clamp(int(std::lround(24+(64-int(cue.voice[0]))*.25)),0,63);
    const double speed=std::clamp(72./cue.voice[1],.25,4.);
    std::ostringstream speedText;speedText.imbue(std::locale::classic());speedText<<std::fixed<<std::setprecision(4)<<speed;
    constexpr size_t max_bytes=44+2*10*hyperdsp::lpc_rate;
    std::string ignored;
    if(!run_speech_process(a.helper,{"--disk",a.disk,"--file",utf8_path(input),"--rate","8000",
        "--pitch",std::to_string(pitch),"--speed",speedText.str(),utf8_path(output)},tmp.path(),"","",
        4096,4s,[&]{return s.current(g);},ignored,output,max_bytes))return false;
    std::error_code ec;auto size=std::filesystem::file_size(output,ec);
    if(ec||size<46||size>max_bytes)return false;
    std::ifstream wav(output,std::ios::binary);bytes.resize(size_t(size));
    if(!wav.read(bytes.data(),std::streamsize(size))||wav.peek()!=std::char_traits<char>::eof())return false;
#else
    QTemporaryDir tmp;
    if(!tmp.isValid()||!s.current(g))return false;
    const auto input=tmp.filePath("text.txt"),output=tmp.filePath("speech.wav");
    QFile f(input);
    if(!f.open(QIODevice::WriteOnly)||f.write(cue.text.data(),qint64(cue.text.size()))!=qint64(cue.text.size()))return false;
    f.close();
    QProcess process;
    process.setWorkingDirectory(tmp.path());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    // Real Textalker pitch and independent speed; native 8 kHz output.
    const int pitch=std::clamp(int(std::lround(24+(64-int(cue.voice[0]))*.25)),0,63);
    const double speed=std::clamp(72./cue.voice[1],.25,4.);
    process.start(QString::fromStdString(a.helper),{"--disk",QString::fromStdString(a.disk),
        "--file",input,"--rate","8000","--pitch",QString::number(pitch),
        "--speed",QString::number(speed,'f',4),output});
    if(!process.waitForStarted(1000))return false;
    auto abort=[&]{process.kill();process.waitForFinished(1000);return false;};
    constexpr qint64 max_bytes=44+2*10*hyperdsp::lpc_rate;
    QElapsedTimer clock;clock.start();
    while(process.state()!=QProcess::NotRunning){
        if(!s.current(g)||clock.elapsed()>4000||QFileInfo(output).size()>max_bytes)return abort();
        process.waitForFinished(25);
    }
    if(!s.current(g)||process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0)return false;
    QFile wav(output);
    if(!wav.open(QIODevice::ReadOnly)||wav.size()<46||wav.size()>max_bytes)return false;
    const auto raw=wav.read(max_bytes+1);
    if(raw.size()!=wav.size())return false;
    bytes=raw.toStdString();
#endif
    if((bytes.size()-44)%2)return false;
    const auto* b=reinterpret_cast<const unsigned char*>(bytes.data());
    auto u16=[&](size_t i){return unsigned(b[i])|(unsigned(b[i+1])<<8);};
    auto u32=[&](size_t i){return uint32_t(u16(i))|(uint32_t(u16(i+2))<<16);};
    if(bytes.substr(0,4)!="RIFF"||bytes.substr(8,8)!="WAVEfmt "||u32(4)!=bytes.size()-8||
       u32(16)!=16||u16(20)!=1||u16(22)!=1||u32(24)!=hyperdsp::lpc_rate||
       u32(28)!=2*hyperdsp::lpc_rate||u16(32)!=2||u16(34)!=16||
       bytes.substr(36,4)!="data"||u32(40)!=bytes.size()-44)return false;
    std::vector<int16_t> candidate(size_t(bytes.size()-44)/2);
    for(size_t i=0;i<candidate.size();++i){
        const int x=int(u16(44+2*i));candidate[i]=int16_t(x>=32768?x-65536:x);
    }
    if(!s.current(g))return false;
    out=std::move(candidate);return true;
#else
    (void)s;(void)g;(void)a;(void)cue;(void)out;return false;
#endif
}
bool render_espeak(State& s,uint64_t g,const std::string& program,int engine,const Cue& cue,std::vector<int16_t>& out,unsigned range,unsigned gap){
#if !defined(_WIN32) || defined(HYPERDSP_WITH_BUILDER)
    std::string bytes;
#ifndef _WIN32
    using namespace hyperdsp::platform;
    const int pitch=std::clamp(int(std::lround(50+(64-int(cue.voice[0]))*.8)),0,99);
    const int speed=std::clamp(int(175*72/cue.voice[1]),80,300);
    const std::string variant=engine==6?"en-us":engine==7?"en-us+anikaRobot":engine==1?"en-us+klatt":"en-us+klatt"+std::to_string(engine);
    const auto root=native_path(program).parent_path();const auto dataRoot=utf8_path(root);
    if(!run_speech_process(program,{"--path="+dataRoot,"--stdin","--stdout","-v",variant,
        "-p",std::to_string(pitch),"-s",std::to_string(speed),"-P",std::to_string(range),"-g",std::to_string(gap)},
        root,cue.text,dataRoot,44+sam_capacity*2,4s,[&]{return s.current(g);},bytes))return false;
#else
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    const int pitch=std::clamp(int(std::lround(50+(64-int(cue.voice[0]))*.8)),0,99);
    const int speed=std::clamp(int(175*72/cue.voice[1]),80,300);
    const QString variant=engine==6?"en-us":engine==7?"en-us+anikaRobot":engine==1?"en-us+klatt":QString("en-us+klatt%1").arg(engine);
    const QString executable=QString::fromUtf8(program.data(),qsizetype(program.size()));
    const QString dataRoot=QFileInfo(executable).absolutePath();
    auto environment=QProcessEnvironment::systemEnvironment();
    environment.insert("ESPEAK_DATA_PATH",dataRoot);
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(dataRoot);
    process.start(executable,{"--path="+dataRoot,"--stdin","--stdout","-v",variant,"-p",QString::number(pitch),"-s",QString::number(speed),"-P",QString::number(range),"-g",QString::number(gap)});
    if(!process.waitForStarted(1000))return false;
    auto abort=[&]{process.kill();process.waitForFinished(1000);return false;};
    if(process.write(cue.text.data(),qint64(cue.text.size()))!=qint64(cue.text.size()))return abort();
    process.closeWriteChannel();
    QByteArray raw;QElapsedTimer clock;clock.start();
    do{
        if(!s.current(g)||clock.elapsed()>4000)return abort();
        process.waitForReadyRead(25);
        auto chunk=process.readAllStandardOutput();
        if(chunk.size()>qint64(44+sam_capacity*2)-raw.size())return abort();
        raw.append(chunk);
    }while(process.state()!=QProcess::NotRunning);
    if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0)return false;
    bytes=raw.toStdString();
#endif
    // eSpeak stdout uses a canonical PCM WAV header with streaming length
    // sentinels. Bound the real payload, not the advertised sentinel.
    if(bytes.size()<44||(bytes.size()-44)%2)return false;
    const auto* b=reinterpret_cast<const unsigned char*>(bytes.data());
    auto u16=[&](size_t i){return unsigned(b[i])|(unsigned(b[i+1])<<8);};
    auto u32=[&](size_t i){return uint32_t(u16(i))|(uint32_t(u16(i+2))<<16);};
    if(bytes.substr(0,4)!="RIFF"||bytes.substr(8,8)!="WAVEfmt "||u32(16)!=16||
       u16(20)!=1||u16(22)!=1||u32(24)!=sam_rate||u32(28)!=sam_rate*2||
       u16(32)!=2||u16(34)!=16||bytes.substr(36,4)!="data")return false;
    const size_t count=size_t(bytes.size()-44)/2;
    if(!count||count>sam_capacity)return false;
    if(u32(40)!=0x7ffff000u&&u32(40)!=count*2)return false;
    out.resize(count);
    for(size_t i=0;i<count;++i){const int x=int(u16(44+i*2));out[i]=int16_t(x>=32768?x-65536:x);}
    return true;
#else
    (void)s;(void)g;(void)program;(void)engine;(void)cue;(void)out;(void)range;(void)gap;return false;
#endif
}
bool render_tract_text(State& s,uint64_t g,const std::string& program,const Cue& cue,std::vector<int16_t>& out,hyperdsp::TractGeometry geometry,const hyperdsp::TractVoice& voice,unsigned expression){
#if !defined(_WIN32) || defined(HYPERDSP_WITH_BUILDER)
    std::string bytes;
#ifndef _WIN32
    using namespace hyperdsp::platform;
    const auto root=native_path(program).parent_path();const auto dataRoot=utf8_path(root);
    if(!run_speech_process(program,{"--path="+dataRoot,"--stdin","-v","en-us","-q","-x","--sep=_"},
        root,cue.text,dataRoot,4096,4s,[&]{return s.current(g);},bytes))return false;
#else
    QProcess process;process.setStandardErrorFile(QProcess::nullDevice());
    const QString executable=QString::fromUtf8(program.data(),qsizetype(program.size()));
    const QString dataRoot=QFileInfo(executable).absolutePath();
    auto environment=QProcessEnvironment::systemEnvironment();
    environment.insert("ESPEAK_DATA_PATH",dataRoot);process.setProcessEnvironment(environment);
    process.setWorkingDirectory(dataRoot);
    // Only phoneme text is requested. No eSpeak PCM reaches this engine.
    process.start(executable,{"--path="+dataRoot,"--stdin","-v","en-us","-q","-x","--sep=_"});
    if(!process.waitForStarted(1000))return false;
    auto abort=[&]{process.kill();process.waitForFinished(1000);return false;};
    if(process.write(cue.text.data(),qint64(cue.text.size()))!=qint64(cue.text.size()))return abort();
    process.closeWriteChannel();
    QByteArray raw;QElapsedTimer clock;clock.start();
    do{
        if(!s.current(g)||clock.elapsed()>4000)return abort();
        process.waitForReadyRead(25);
        auto chunk=process.readAllStandardOutput();
        if(chunk.size()>4096-raw.size())return abort();
        raw.append(chunk);
    }while(process.state()!=QProcess::NotRunning);
    if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0)return false;
    bytes=raw.toStdString();
#endif
    std::string score;
    return hyperdsp::tract_score_from_espeak(std::string_view(bytes.data(),size_t(bytes.size())),cue.voice[0],cue.voice[1],score,cue.text,expression)&&
        hyperdsp::render_tract_score(score,out,geometry,[&]{return s.current(g);},voice);
#else
    (void)s;(void)g;(void)program;(void)cue;(void)out;(void)geometry;(void)voice;(void)expression;return false;
#endif
}
bool play(State& s,const std::vector<float>& samples,uint64_t g,unsigned rate){
    const size_t block=rate/50; // 20 ms at native rate
    const auto start=std::chrono::steady_clock::now();
    const auto stamp=os_gettime_ns();
    for(size_t pos=0;pos<samples.size();pos+=block){
        const auto elapsed=std::chrono::nanoseconds(uint64_t(pos)*1000000000ULL/rate);
        {
            std::unique_lock lock(s.mutex);
            s.cv.wait_until(lock,start+elapsed,[&]{return !s.current(g);});
            if(!s.current(g))return false;
        }
        if(!obs_source_enabled(s.source)||!obs_source_active(s.source))return false;
        if(std::chrono::steady_clock::now()>start+elapsed+250ms)return false;
        obs_source_audio audio{};
        audio.data[0]=reinterpret_cast<const uint8_t*>(samples.data()+pos);
        audio.frames=uint32_t(std::min(block,samples.size()-pos));
        audio.speakers=SPEAKERS_MONO;
        audio.format=AUDIO_FORMAT_FLOAT_PLANAR;
        audio.samples_per_sec=rate;
        audio.timestamp=stamp+uint64_t(elapsed.count());
        obs_source_output_audio(s.source,&audio);
    }
    std::unique_lock lock(s.mutex);
    s.cv.wait_until(lock,start+std::chrono::nanoseconds(uint64_t(samples.size())*1000000000ULL/rate),
                    [&]{return !s.current(g);});
    return s.current(g);
}
void run(State* s){
    std::vector<int16_t> last;
    unsigned last_rate=sam_rate;
    for(;;){
        Request r;uint64_t g;bool replay;
        {
            std::unique_lock lock(s->mutex);
            s->cv.wait(lock,[&]{return s->closing||s->pending;});
            if(s->closing)return;
            g=s->generation.load();r=std::move(s->request);replay=s->replay;s->pending=false;
        }
        try{

            if(!obs_source_enabled(s->source)||!obs_source_active(s->source)){
                s->report(g,"Activate and enable this source first");continue;
            }
            if(!replay){
                if(r.engine<0){s->report(g,"Unknown speech engine");continue;}
                if(r.engine==0&&!s->backend.load()){s->report(g,unavailable);continue;}
                if(r.engine==15){
                    if(r.sequence_mode||r.sing||r.phonetic){
                        s->report(g,"SP0256-style uses its own allophone script");continue;
                    }
                    s->report(g,"Rendering");
                    std::vector<int16_t> candidate;
                    if(!hyperdsp::render_sp0256(r.sp0256_script,r.sp0256_options,candidate,[&]{return s->current(g);})){
                        s->report(g,"Invalid SP0256-style allophone script");continue;
                    }
                    if(!s->current(g))continue;
                    last=std::move(candidate);last_rate=hyperdsp::sp0256_rate;
                }else if(r.engine==14){
                    if(r.sequence_mode||r.sing||r.phonetic){
                        s->report(g,"SC-01-style uses its own phoneme script");continue;
                    }
                    s->report(g,"Rendering");
                    std::vector<int16_t> candidate;
                    if(!hyperdsp::render_sc01(r.sc01_script,r.sc01_options,candidate,[&]{return s->current(g);})){
                        s->report(g,"Invalid SC-01-style phoneme script");continue;
                    }
                    if(!s->current(g))continue;
                    last=std::move(candidate);last_rate=hyperdsp::sc01_rate;
                }else if(r.engine==13){
                    if(r.sequence_mode||r.sing||r.phonetic){
                        s->report(g,"Klatt-80 uses its own frame script");continue;
                    }
                    s->report(g,"Rendering");
                    std::vector<int16_t> candidate;
                    if(!hyperdsp::render_klatt80(r.klatt80_script,r.klatt80_options,candidate,[&]{return s->current(g);})){
                        s->report(g,"Invalid Klatt-80 frame script");continue;
                    }
                    if(!s->current(g))continue;
                    last=std::move(candidate);last_rate=hyperdsp::klatt_rate;
                }else if(r.engine==10){
                    if(r.sequence_mode||r.sing||r.phonetic){
                        s->report(g,"Vocal tract uses its own phoneme score");continue;
                    }
                    s->report(g,"Rendering");
                    std::vector<int16_t> candidate;
                    if(!hyperdsp::render_tract_score(r.tract_score,candidate,r.tract_geometry,[&]{return s->current(g);},r.tract_voice)){
                        s->report(g,"Invalid vocal tract score");continue;
                    }
                    if(!s->current(g))continue;
                    last=std::move(candidate);last_rate=hyperdsp::tract_rate;
                }else if(r.engine==8){
                    if(r.sequence_mode||r.sing||r.phonetic){
                        s->report(g,"TMS5220 accepts LPC frames only");continue;
                    }
                    s->report(g,"Rendering");
                    std::vector<int16_t> candidate;
                    if(!hyperdsp::render_tms5220(r.lpc_frames,candidate)){
                        s->report(g,"Invalid TMS5220 LPC frame stream");continue;
                    }
                    if(!s->current(g))continue;
                    last=std::move(candidate);last_rate=hyperdsp::lpc_rate;
                }else{
                    const auto echo=r.engine==12?echo_assets():EchoAssets{};
                    if(r.engine==12&&echo.helper.empty()){s->report(g,"Echo II helper unavailable");continue;}
                    if(r.engine==12&&echo.disk.empty()){s->report(g,"Echo II Textalker disk required");continue;}
                    const auto program=r.engine&&r.engine!=12?klatt_program():std::string{};
                    if(r.engine&&r.engine!=12&&program.empty()){s->report(g,"eSpeak NG backend unavailable");continue;}
                    if(r.engine&&(r.sing||r.phonetic)){
                        s->report(g,r.engine==12?"Echo II uses text, not SAM singing or phonetic input":"eSpeak voices do not support SAM singing or phonetic input");continue;
                    }
                    std::vector<Cue> cues;
                    if(!parse_sequence(r,cues)){
                        s->report(g,r.sequence_mode?"Invalid speech sequence":invalid_text);continue;
                    }
                    s->report(g,"Rendering");
                    std::vector<int16_t> candidate,phrase;
                    std::vector<uint8_t> raw(r.engine==0?sam_capacity:0);
                    bool failed=false;
                    const unsigned rate=r.engine==11?hyperdsp::tract_rate:(r.engine==9||r.engine==12)?hyperdsp::lpc_rate:sam_rate;
                    const size_t capacity=rate*(r.sequence_mode?20:10);
                    for(const auto& cue:cues){
                        if(!s->current(g)){failed=true;break;}
                        if(cue.silence){
                            const size_t n=(cue.pause_samples*rate+sam_rate/2)/sam_rate;
                            if(n>capacity-candidate.size()){failed=true;break;}
                            candidate.insert(candidate.end(),n,int16_t(0));continue;
                        }
                        if(r.engine==11){
                            if(!render_tract_text(*s,g,program,cue,phrase,r.tract_geometry,r.tract_voice,r.tract_expression)){failed=true;break;}
                        }else if(r.engine==12){
                            if(!render_echo(*s,g,echo,cue,phrase)){failed=true;break;}
                        }else if(r.engine){
                            if(!render_espeak(*s,g,program,r.engine==9?6:r.engine,cue,phrase,r.espeak_range,r.espeak_gap)){failed=true;break;}
                            if(r.engine==9){
                                std::string frames;
                                if(!hyperdsp::encode_tms5220_pcm(phrase,sam_rate,frames)||
                                   !hyperdsp::render_tms5220(frames,phrase)){failed=true;break;}
                            }
                        }else{
                            size_t n=0;int rc;
                            {
                                std::lock_guard gate(render_gate);
                                if(!s->current(g)){failed=true;break;}
                                rc=s->backend.render(cue.text.c_str(),cue.voice[0],cue.voice[1],cue.voice[2],cue.voice[3],
                                    r.sing,r.phonetic,raw.data(),raw.size(),&n);
                            }
                            if(rc||!n||n>raw.size()){failed=true;break;}
                            phrase.resize(n);
                            for(size_t i=0;i<n;++i)phrase[i]=int16_t((int(raw[i])-128)*256);
                        }
                        if(phrase.empty()||phrase.size()>(capacity-candidate.size())/cue.repeats){failed=true;break;}
                        for(unsigned repeat=0;repeat<cue.repeats;++repeat)candidate.insert(candidate.end(),phrase.begin(),phrase.end());
                    }
                    if(!s->current(g))continue;
                    if(failed||candidate.empty()){
                        s->report(g,r.sequence_mode?"Speech sequence render rejected or too long":r.engine==11?"Vocal tract text or phoneme mapping rejected":r.engine==9?"TMS5220 text render rejected or failed":r.engine==12?"Echo II render rejected or failed":r.engine?"eSpeak render rejected or failed":"SAM render rejected or failed");continue;
                    }
                    last=std::move(candidate);last_rate=rate;
                }
            }
            if(last.empty()){s->report(g,"Nothing to replay");continue;}
            s->has_render.store(true,std::memory_order_release);
            if(!s->current(g))continue;
            // Keep the successful native PCM (SAM exactly widened) unchanged. Playback
            // coloration can be adjusted even when replaying cached speech.
            std::vector<float> pcm(last.size());
            const unsigned mask=0xffffu<<(16-r.dac_bits);
            for(size_t i=0;i<last.size();++i){
                const unsigned value=unsigned(int(last[i-i%r.sample_hold])+32768)&mask;
                pcm[i]=(int(value)-32768)*(0.70710678f/32768.f)*r.volume;
            }
            bool completed=true;
            for(unsigned i=0;i<r.repeat_count;++i){
                if(!s->current(g)){completed=false;break;}
                s->report(g,"Speaking");
                if(!play(*s,pcm,g,last_rate)){completed=false;break;}
                if(i+1<r.repeat_count&&r.repeat_gap){
                    s->report(g,"Repeat gap");
                    std::unique_lock lock(s->mutex);
                    if(s->cv.wait_for(lock,std::chrono::milliseconds(r.repeat_gap),[&]{return !s->current(g);})){
                        completed=false;break;
                    }
                }
            }
            s->report(g,completed?"Finished":"Stopped");
        }catch(...){s->report(g,"Speech render failed");}
    }
}
void defaults(obs_data_t* d){
#ifdef HYPERDSP_WITH_RETRO_RUNTIME
    obs_data_set_default_string(d,"engine","klatt1");
#else
    obs_data_set_default_string(d,"engine","sam");
#endif
    obs_data_set_default_string(d,"text","Hello from HyperDSP.");
    obs_data_set_default_string(d,"lpc_frames","");
    obs_data_set_default_string(d,"klatt80_script",std::string(hyperdsp::klatt_default_script()).c_str());
    obs_data_set_default_int(d,"klatt80_mode",-1);
    obs_data_set_default_double(d,"klatt80_pitch_scale",1.0);
    obs_data_set_default_double(d,"klatt80_rate",1.0);
    obs_data_set_default_double(d,"klatt80_breathiness",0.0);
    obs_data_set_default_int(d,"klatt80_preset",0);
    obs_data_set_default_string(d,"sc01_script",std::string(hyperdsp::sc01_default_script()).c_str());
    obs_data_set_default_double(d,"sc01_pitch",110.0);
    obs_data_set_default_double(d,"sc01_rate",1.0);
    obs_data_set_default_double(d,"sc01_formant_shift",1.0);
    obs_data_set_default_double(d,"sc01_smooth",1.0);
    obs_data_set_default_double(d,"sc01_inflection_depth",1.0);
    obs_data_set_default_string(d,"sp0256_script",std::string(hyperdsp::sp0256_default_script()).c_str());
    obs_data_set_default_double(d,"sp0256_pitch",115.0);
    obs_data_set_default_double(d,"sp0256_rate",1.0);
    obs_data_set_default_double(d,"sp0256_formant_shift",1.0);
    obs_data_set_default_double(d,"sp0256_bandwidth_scale",1.0);
    obs_data_set_default_double(d,"sp0256_noise_level",1.0);
    obs_data_set_default_string(d,"tract_geometry","illustrative");
    obs_data_set_default_bool(d,"tract_radiation",false);
    obs_data_set_default_bool(d,"tract_lateral",false);
    obs_data_set_default_int(d,"tract_open_quotient",60);
    obs_data_set_default_int(d,"tract_expression",0);
    obs_data_set_default_int(d,"espeak_range",50);
    obs_data_set_default_int(d,"espeak_gap",0);
    obs_data_set_default_int(d,"tract_aspiration",0);
    obs_data_set_default_int(d,"tract_nasal_scale",100);
    obs_data_set_default_double(d,"tract_length",17.15);
    obs_data_set_default_string(d,"tract_score","HH:100:125 EH:180:125 L:80:125 OW:250:125");
    obs_data_set_default_bool(d,"sequence_mode",false);obs_data_set_default_string(d,"sequence","");
    obs_data_set_default_int(d,"pitch",64);obs_data_set_default_int(d,"speed",72);
    obs_data_set_default_int(d,"mouth",128);obs_data_set_default_int(d,"throat",128);
    obs_data_set_default_bool(d,"sing",false);obs_data_set_default_bool(d,"phonetic",false);
    obs_data_set_default_int(d,"repeat_count",1);obs_data_set_default_int(d,"repeat_gap",0);
    obs_data_set_default_int(d,"dac_bits",8);obs_data_set_default_int(d,"sample_hold",1);
    obs_data_set_default_double(d,"volume",1);
}
Request read_request(obs_data_t* d){
    Request r;r.text=obs_data_get_string(d,"text");r.lpc_frames=obs_data_get_string(d,"lpc_frames");r.tract_score=obs_data_get_string(d,"tract_score");r.klatt80_script=obs_data_get_string(d,"klatt80_script");r.sc01_script=obs_data_get_string(d,"sc01_script");r.sp0256_script=obs_data_get_string(d,"sp0256_script");
    const int64_t klatt80_mode=obs_data_get_int(d,"klatt80_mode");
    r.klatt80_options.mode=(klatt80_mode==0||klatt80_mode==1)?int(klatt80_mode):-1;
    const double klatt80_pitch_scale=obs_data_get_double(d,"klatt80_pitch_scale");
    const double klatt80_rate=obs_data_get_double(d,"klatt80_rate");
    const double klatt80_breathiness=obs_data_get_double(d,"klatt80_breathiness");
    r.klatt80_options.pitch_scale=std::isfinite(klatt80_pitch_scale)?std::clamp(klatt80_pitch_scale,0.5,2.0):1.0;
    r.klatt80_options.rate=std::isfinite(klatt80_rate)?std::clamp(klatt80_rate,0.5,2.0):1.0;
    r.klatt80_options.breathiness_db=std::isfinite(klatt80_breathiness)?std::clamp(klatt80_breathiness,-20.0,20.0):0.0;
    const double sc01_pitch=obs_data_get_double(d,"sc01_pitch");
    const double sc01_rate=obs_data_get_double(d,"sc01_rate");
    const double sc01_formant_shift=obs_data_get_double(d,"sc01_formant_shift");
    const double sc01_smooth=obs_data_get_double(d,"sc01_smooth");
    const double sc01_infl_depth=obs_data_get_double(d,"sc01_inflection_depth");
    r.sc01_options.base_pitch_hz=std::isfinite(sc01_pitch)?std::clamp(sc01_pitch,50.,320.):110.;
    r.sc01_options.rate=std::isfinite(sc01_rate)?std::clamp(sc01_rate,0.5,2.0):1.0;
    r.sc01_options.formant_shift=std::isfinite(sc01_formant_shift)?std::clamp(sc01_formant_shift,0.75,1.35):1.0;
    r.sc01_options.smooth=std::isfinite(sc01_smooth)?std::clamp(sc01_smooth,0.25,2.5):1.0;
    r.sc01_options.inflection_depth=std::isfinite(sc01_infl_depth)?std::clamp(sc01_infl_depth,0.0,2.0):1.0;
    const double sp0256_pitch=obs_data_get_double(d,"sp0256_pitch");
    const double sp0256_rate=obs_data_get_double(d,"sp0256_rate");
    const double sp0256_formant_shift=obs_data_get_double(d,"sp0256_formant_shift");
    const double sp0256_bw_scale=obs_data_get_double(d,"sp0256_bandwidth_scale");
    const double sp0256_noise_level=obs_data_get_double(d,"sp0256_noise_level");
    r.sp0256_options.base_pitch_hz=std::isfinite(sp0256_pitch)?std::clamp(sp0256_pitch,50.,320.):115.;
    r.sp0256_options.rate=std::isfinite(sp0256_rate)?std::clamp(sp0256_rate,0.5,2.0):1.0;
    r.sp0256_options.formant_shift=std::isfinite(sp0256_formant_shift)?std::clamp(sp0256_formant_shift,0.75,1.35):1.0;
    r.sp0256_options.bandwidth_scale=std::isfinite(sp0256_bw_scale)?std::clamp(sp0256_bw_scale,0.5,2.0):1.0;
    r.sp0256_options.noise_level=std::isfinite(sp0256_noise_level)?std::clamp(sp0256_noise_level,0.25,2.0):1.0;
    const std::string_view geometry=obs_data_get_string(d,"tract_geometry");
    if(geometry=="measured_anchors")r.tract_geometry=hyperdsp::TractGeometry::MeasuredAnchors;
    else if(geometry=="measured_high_resolution")r.tract_geometry=hyperdsp::TractGeometry::MeasuredHighResolution;
    r.tract_expression=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"tract_expression"),0,100));
    r.espeak_range=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"espeak_range"),0,99));
    r.espeak_gap=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"espeak_gap"),0,30));
    r.tract_voice.radiation=obs_data_get_bool(d,"tract_radiation");
    r.tract_voice.lateral=obs_data_get_bool(d,"tract_lateral");
    r.tract_voice.open_quotient=double(std::clamp<int64_t>(obs_data_get_int(d,"tract_open_quotient"),30,85))/100;
    r.tract_voice.aspiration=double(std::clamp<int64_t>(obs_data_get_int(d,"tract_aspiration"),0,100))/1000;
    r.tract_voice.nasal_scale=double(std::clamp<int64_t>(obs_data_get_int(d,"tract_nasal_scale"),0,200))/100;
    const double length=obs_data_get_double(d,"tract_length");
    r.tract_voice.length_cm=std::isfinite(length)?std::clamp(length,14.,22.):17.15;
    r.sequence_mode=obs_data_get_bool(d,"sequence_mode");r.sequence=obs_data_get_string(d,"sequence");
    const std::string_view engine=obs_data_get_string(d,"engine");
    r.engine=engine=="sam"?0:engine.size()==6&&engine.starts_with("klatt")&&engine[5]>='1'&&engine[5]<='5'?engine[5]-'0':engine=="espeak"?6:engine=="espeak_robot"?7:engine=="tms5220_lpc"?8:engine=="tms5220_text"?9:engine=="kelly_lochbaum"?10:engine=="kelly_lochbaum_text"?11:engine=="echo_ii"?12:engine=="klatt80"?13:engine=="sc01_style"?14:engine=="sp0256_style"?15:-1;
    auto value=[&](const char* key){return unsigned(std::clamp<int64_t>(obs_data_get_int(d,key),1,255));};
    r.pitch=value("pitch");r.speed=value("speed");r.mouth=value("mouth");r.throat=value("throat");
    r.sing=obs_data_get_bool(d,"sing");r.phonetic=obs_data_get_bool(d,"phonetic");
    r.repeat_count=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"repeat_count"),1,16));
    r.repeat_gap=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"repeat_gap"),0,5000));
    r.dac_bits=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"dac_bits"),2,16));
    r.sample_hold=unsigned(std::clamp<int64_t>(obs_data_get_int(d,"sample_hold"),1,16));
    const double volume=obs_data_get_double(d,"volume");
    r.volume=std::isfinite(volume)?float(std::clamp(volume,0.,1.)):1.f;
    return r;
}
bool refresh(obs_properties_t* props,obs_property_t*,void* p){
    if(!p||!props)return false;
    auto* s=static_cast<State*>(p);std::lock_guard lock(s->mutex);
    auto* status=obs_properties_get(props,"status");if(!status)return false;
    obs_property_set_description(status,s->status);return true;
}
bool speak(obs_properties_t* props,obs_property_t* prop,void* p){
    auto* s=static_cast<State*>(p);if(!s)return false;
    auto* d=obs_source_get_settings(s->source);if(!d)return false;
    Request r=read_request(d);obs_data_release(d);
    s->enqueue(false,std::move(r));return refresh(props,prop,p);
}
bool replay(obs_properties_t* props,obs_property_t* prop,void* p){
    auto* s=static_cast<State*>(p);if(!s)return false;
    auto* d=obs_source_get_settings(s->source);if(!d)return false;
    Request r=read_request(d);obs_data_release(d);
    s->enqueue(true,std::move(r));return refresh(props,prop,p);
}
bool apply_klatt80_preset(obs_properties_t*,obs_property_t*,void* p){
    auto* s=static_cast<State*>(p);if(!s)return false;
    auto* d=obs_source_get_settings(s->source);if(!d)return false;
    const int64_t raw=obs_data_get_int(d,"klatt80_preset");
    const size_t idx=raw>=0&&size_t(raw)<hyperdsp::klatt_preset_count?size_t(raw):0;
    obs_data_set_string(d,"klatt80_script",std::string(hyperdsp::klatt_preset_script(idx)).c_str());
    obs_source_update(s->source,d);
    obs_data_release(d);
    return true;
}
bool insert_sc01_sample(obs_properties_t*,obs_property_t*,void* p){
    auto* s=static_cast<State*>(p);if(!s)return false;
    auto* d=obs_source_get_settings(s->source);if(!d)return false;
    obs_data_set_string(d,"sc01_script",std::string(hyperdsp::sc01_default_script()).c_str());
    obs_source_update(s->source,d);
    obs_data_release(d);
    return true;
}
bool insert_sp0256_sample(obs_properties_t*,obs_property_t*,void* p){
    auto* s=static_cast<State*>(p);if(!s)return false;
    auto* d=obs_source_get_settings(s->source);if(!d)return false;
    obs_data_set_string(d,"sp0256_script",std::string(hyperdsp::sp0256_default_script()).c_str());
    obs_source_update(s->source,d);
    obs_data_release(d);
    return true;
}
bool stop(obs_properties_t* props,obs_property_t* prop,void* p){
    if(!p)return false;
    static_cast<State*>(p)->stop();return refresh(props,prop,p);
}
bool speech_visibility(obs_properties_t* props,obs_property_t*,obs_data_t* d){
    const auto r=read_request(d);
    const bool sam=r.engine==0,echo=r.engine==12,manual=r.engine==8||r.engine==10||r.engine==13||r.engine==14||r.engine==15;
    const bool tract=r.engine==10||r.engine==11,espeak=(r.engine>=1&&r.engine<=7)||r.engine==9;
    auto show=[&](const char* key,bool visible){if(auto* p=obs_properties_get(props,key))obs_property_set_visible(p,visible);};
    for(auto suffix:{"runtime_location","runtime_import","runtime_download","runtime_folder"}){
        show((std::string("sam_")+suffix).c_str(),sam);show((std::string("echo_")+suffix).c_str(),echo);
    }
    show("lpc_frames",r.engine==8);show("tract_score",r.engine==10);
    for(auto key:{"klatt80_script","klatt80_mode","klatt80_pitch_scale","klatt80_rate","klatt80_breathiness","klatt80_preset","klatt80_apply_preset"})
        show(key,r.engine==13);
    for(auto key:{"sc01_script","sc01_pitch","sc01_rate","sc01_formant_shift","sc01_smooth","sc01_inflection_depth","sc01_insert_sample"})
        show(key,r.engine==14);
    for(auto key:{"sp0256_script","sp0256_pitch","sp0256_rate","sp0256_formant_shift","sp0256_bandwidth_scale","sp0256_noise_level","sp0256_insert_sample"})
        show(key,r.engine==15);
    show("tract_geometry",tract);show("tract_voice",tract);show("tract_expression",r.engine==11);
    show("espeak_range",espeak);show("espeak_gap",espeak);
    show("sequence_mode",!manual||r.sequence_mode);
    show("sequence",!manual&&r.sequence_mode);show("text",!manual&&!r.sequence_mode);
    show("pitch",!manual);show("speed",!manual);
    show("mouth",sam);show("throat",sam);
    // Expose incompatible saved flags until cleared; worker retains strict validation.
    show("sing",sam||r.sing);show("phonetic",sam||r.phonetic);
    show("speech_mode_conflict",(!sam&&(r.sing||r.phonetic))||(manual&&r.sequence_mode));
    return true;
}
obs_properties_t* properties(void* p){
    auto* props=obs_properties_create();
    auto* engine=obs_properties_add_list(props,"engine","Voice engine",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(engine,"SAM — external experimental C64 reference","sam");
    const char* labels[]={"Klatt 1 — eSpeak NG","Klatt 2 — eSpeak NG","Klatt 3 — eSpeak NG","Klatt 4 — eSpeak NG","Klatt 5 — eSpeak NG","Classic — eSpeak NG","Anika Robot — eSpeak NG"};
    const char* ids[]={"klatt1","klatt2","klatt3","klatt4","klatt5","espeak","espeak_robot"};
    for(unsigned i=0;i<7;++i)obs_property_list_add_string(engine,labels[i],ids[i]);
    obs_property_list_add_string(engine,"Echo II — original Textalker emulation (local assets)","echo_ii");
    obs_property_list_add_string(engine,"TI TMS5220 — native LPC frames","tms5220_lpc");
    obs_property_list_add_string(engine,"TI TMS5220 — text (new LPC encoder)","tms5220_text");
    obs_property_list_add_string(engine,"Kelly–Lochbaum — manual phoneme score","kelly_lochbaum");
    obs_property_list_add_string(engine,"Kelly–Lochbaum — text (experimental)","kelly_lochbaum_text");
    obs_property_list_add_string(engine,"Klatt-80 — clean-room cascade/parallel frames","klatt80");
    obs_property_list_add_string(engine,"SC-01-style — clean-room analog formants","sc01_style");
    obs_property_list_add_string(engine,"SP0256-style — clean-room 12-pole LPC allophones","sp0256_style");
    obs_property_set_long_description(engine,"eSpeak voices use the renderer and voice data included in the HyperDSP package (Qt-enabled builds). They use pitch and speed; mouth, throat, singing and SAM phonetic input are SAM-specific. TMS5220 text uses eSpeak as an analysis input, then renders quantized LPC through the native chip core. It does not reproduce original Textalker voice tables. Echo II uses a separate historical helper and a locally supplied original disk; no substitute voice.");
    hyperdsp::obs_runtime::add(props,hyperdsp::obs_runtime::sam,"sam_");
    hyperdsp::obs_runtime::add(props,hyperdsp::obs_runtime::echo,"echo_");
    obs_properties_add_text(props,"text","Text / phonemes",OBS_TEXT_MULTILINE);
    auto* lpc=obs_properties_add_text(props,"lpc_frames","TMS5220 LPC bytes (hex)",OBS_TEXT_MULTILINE);
    obs_property_set_long_description(lpc,"Native 8 kHz chip synthesis from LSB-first SPEAK EXTERNAL frames, including a stop frame; not text-to-speech. Use 16-bit DAC to retain the native output.");
    auto* klatt80=obs_properties_add_text(props,"klatt80_script","Klatt-80 frame script",OBS_TEXT_MULTILINE);
    obs_property_set_long_description(klatt80,"One frame per line of key=value pairs (unspecified keys inherit; # comments allowed). Example: dur=160 f0=125 av=62 ah=18 f1=720 f2=1180 f3=2520 sw=0. Keys: dur/ms (5–2000), f0 (0 or 40–500 Hz), av/avs/ah/af/ab/a1–a6 (0–80 dB), f1–f6/fnz/fnp (50–4950 Hz), b1–b6/bnz/bnp (10–2000 Hz), sw (0 cascade, 1 parallel). Max 256 frames / 9 s at 10 kHz.");
    auto* k80mode=obs_properties_add_list(props,"klatt80_mode","Klatt-80 vocal tract mode",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(k80mode,"Follow script (sw)",-1);
    obs_property_list_add_int(k80mode,"Force cascade (sw=0)",0);
    obs_property_list_add_int(k80mode,"Force all-parallel (sw=1)",1);
    obs_property_set_long_description(k80mode,"Overrides each frame's sw switch without editing the script. Follow script preserves the original frame behavior.");
    auto* k80pitch=obs_properties_add_float_slider(props,"klatt80_pitch_scale","Klatt-80 pitch scale",0.5,2.0,0.05);
    obs_property_set_long_description(k80pitch,"Multiplies non-zero voiced f0 values (clamped to 40–500 Hz). Default 1.0 leaves script pitch unchanged.");
    auto* k80rate=obs_properties_add_float_slider(props,"klatt80_rate","Klatt-80 rate scale",0.5,2.0,0.05);
    obs_property_set_long_description(k80rate,"Scales frame playback speed (>1 faster, <1 slower; max 9 s total). Default 1.0 leaves script timing unchanged.");
    auto* k80breath=obs_properties_add_float_slider(props,"klatt80_breathiness","Klatt-80 breathiness (ah offset)",-20.0,20.0,1.0);
    obs_property_float_set_suffix(k80breath," dB");
    obs_property_set_long_description(k80breath,"Adds an aspiration (ah) dB offset to every frame, clamped safely to 0–80 dB. Default 0 dB leaves aspiration unchanged.");
    auto* k80preset=obs_properties_add_list(props,"klatt80_preset","Klatt-80 example preset",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    for(size_t i=0;i<hyperdsp::klatt_preset_count;++i)
        obs_property_list_add_int(k80preset,hyperdsp::klatt_preset_label(i),int64_t(i));
    obs_property_set_long_description(k80preset,"Select an example frame script, then click Load selected preset to replace the script box. Selecting alone never overwrites your script.");
    obs_properties_add_button2(props,"klatt80_apply_preset","Load selected Klatt-80 preset",apply_klatt80_preset,p);
    auto* sc01=obs_properties_add_text(props,"sc01_script","SC-01-style phoneme script",OBS_TEXT_MULTILINE);
    obs_property_set_long_description(sc01,"Whitespace-separated TOKEN[:infl(0–3)[:dur_mult(0.25–4.0)]]. Example: HH:1 EH:2 L:1 OW:2 PA1 R:1 OW:2 B:1 AA:2 T:0. Classes: vowels AA–UW, nasals M/N/NG, fricatives F–HH, stops P–G, affricates CH/JH, liquids L/R/W/Y, pauses PA0–PA2/SIL. Directives: pitch=50..320, rate/clock=0.5..2.0, infl=0..3. Max 128 tokens / 9 s at 10 kHz.");
    obs_properties_add_float_slider(props,"sc01_pitch","SC-01 base pitch (Hz)",50.0,320.0,1.0);
    obs_properties_add_float_slider(props,"sc01_rate","SC-01 clock / rate scale",0.5,2.0,0.05);
    auto* sc01fs=obs_properties_add_float_slider(props,"sc01_formant_shift","SC-01 formant shift",0.75,1.35,0.01);
    obs_property_set_long_description(sc01fs,"Multiplies vocal-tract formant frequencies (clamped safely below Nyquist). Default 1.0 preserves baseline analog clock scaling.");
    auto* sc01sm=obs_properties_add_float_slider(props,"sc01_smooth","SC-01 RC smoothing",0.25,2.5,0.05);
    obs_property_set_long_description(sc01sm,"Scales RC transition smoothing time constants (<1 snappier, >1 smoother glides). Default 1.0.");
    auto* sc01id=obs_properties_add_float_slider(props,"sc01_inflection_depth","SC-01 inflection depth",0.0,2.0,0.05);
    obs_property_set_long_description(sc01id,"Scales 2-bit pitch inflection step spread (0 monotone, 1.0 standard, 2.0 exaggerated).");
    obs_properties_add_button2(props,"sc01_insert_sample","Insert SC-01 sample script",insert_sc01_sample,p);
    auto* sp0256=obs_properties_add_text(props,"sp0256_script","SP0256-style allophone script",OBS_TEXT_MULTILINE);
    obs_property_set_long_description(sp0256,"Whitespace-separated TOKEN[:pitch_mult(0.5–2.0)[:dur_mult(0.25–4.0)]]. Example: RR EH DD YY PA3 PP LL EY PA2. Classes: pauses PA1–PA5/SIL, vowels AA–UW, nasals MM/NN/NG, fricatives FF–HH, stops PP–GG, affricates CH/JH, liquids LL/RR/WW/YY. Directives: pitch=50..320, rate/clock=0.5..2.0. Max 128 tokens / 9 s at 10 kHz.");
    obs_properties_add_float_slider(props,"sp0256_pitch","SP0256 base pitch (Hz)",50.0,320.0,1.0);
    obs_properties_add_float_slider(props,"sp0256_rate","SP0256 clock / rate scale",0.5,2.0,0.05);
    auto* spfs=obs_properties_add_float_slider(props,"sp0256_formant_shift","SP0256 formant shift",0.75,1.35,0.01);
    obs_property_set_long_description(spfs,"Multiplies allophone formant frequencies prior to pole conversion and Schur clamping. Default 1.0.");
    auto* spbw=obs_properties_add_float_slider(props,"sp0256_bandwidth_scale","SP0256 bandwidth scale",0.5,2.0,0.05);
    obs_property_set_long_description(spbw,"Scales pole bandwidths (<1 sharper ringing, >1 softer damped poles; pole radius always <= 0.990). Default 1.0.");
    auto* spnl=obs_properties_add_float_slider(props,"sp0256_noise_level","SP0256 noise level",0.25,2.0,0.05);
    obs_property_set_long_description(spnl,"Scales deterministic LFSR frication and unvoiced excitation amplitude. Default 1.0.");
    obs_properties_add_button2(props,"sp0256_insert_sample","Insert SP0256 sample script",insert_sp0256_sample,p);
    auto* tract=obs_properties_add_text(props,"tract_score","Vocal tract phoneme score",OBS_TEXT_MULTILINE);
    obs_property_set_long_description(tract,"PHONE:milliseconds:pitchHz or PHONE:milliseconds:startHz:endHz for a linear pitch glide, separated by spaces. AA AH AE EH IY IH OW UW UH L W Y HH S SH F M N NG Z ZH V TH DH P B T D K G R ER AO SIL. 20–2000 ms, 50–500 Hz; up to 64 cues / 9 seconds. Experimental original area shapes, not the recovered IBM 704/Dandy voice.");
    auto* geometry=obs_properties_add_list(props,"tract_geometry","Vocal tract geometry",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(geometry,"Original illustrative","illustrative");
    obs_property_list_add_string(geometry,"MRI-derived anchor vowels (experimental)","measured_anchors");
    obs_property_list_add_string(geometry,"MRI-derived 40-section waveguide (experimental)","measured_high_resolution");
    obs_property_set_long_description(geometry,"Kelly–Lochbaum only. Ten-section legacy or 40-section oral / 28-section nasal geometry at 80 kHz internally. MRI-derived IY, AA and UW; other phones retain original shapes. Output remains 20 kHz. Not historical IBM or Dandy voice data.");
    auto* expression=obs_properties_add_int_slider(props,"tract_expression","Text expression (Kelly–Lochbaum)",0,100,1);
    obs_property_int_set_suffix(expression," %");
    obs_property_set_long_description(expression,"Adds continuous sentence contours and stress accents, including rising questions and falling statements. Zero retains the original text voice. Manual phoneme scores are unchanged.");
    auto* range=obs_properties_add_int_slider(props,"espeak_range","Pitch range (eSpeak / Klatt / LPC text)",0,99,1);
    obs_property_set_long_description(range,"Actual eSpeak pitch-range control. Zero gives more monotone delivery; 50 is the original default.");
    auto* wordgap=obs_properties_add_int_slider(props,"espeak_gap","Extra word gap (eSpeak / Klatt / LPC text)",0,30,1);
    obs_property_set_long_description(wordgap,"Additional word separation in units of 10 ms at normal speech speed. Zero preserves default pacing.");
    auto* tractVoice=obs_properties_create();
    auto* radiation=obs_properties_add_bool(tractVoice,"tract_radiation","Frequency-dependent lip and nose reflection");
    obs_property_set_long_description(radiation,"Experimental aperture-dependent open-end damping. Off preserves the original constant reflection.");
    auto* open=obs_properties_add_int_slider(tractVoice,"tract_open_quotient","Glottal open quotient",30,85,1);
    obs_property_int_set_suffix(open," %");
    obs_property_set_long_description(open,"Fraction of each voiced cycle during which the glottal pulse is open. Default 60%.");
    auto* aspiration=obs_properties_add_int_slider(tractVoice,"tract_aspiration","Glottal breath noise",0,100,1);
    obs_property_int_set_suffix(aspiration," %");
    auto* nasal=obs_properties_add_int_slider(tractVoice,"tract_nasal_scale","Nasal coupling strength",0,200,1);
    obs_property_int_set_suffix(nasal," %");
    obs_property_set_long_description(nasal,"Scales the phoneme's existing velum opening. Does not force oral vowels to become nasal.");
    auto* length=obs_properties_add_float_slider(tractVoice,"tract_length","Oral tract length",14,22,.05);
    obs_property_float_set_suffix(length," cm");
    obs_property_set_long_description(length,"Changes physical wave propagation time and resonance locations, not note pitch or score duration. Also scales nasal path length proportionally. Default 17.15 cm.");
    auto* lateral=obs_properties_add_bool(tractVoice,"tract_lateral","Lateral /L/ articulation (experimental)");
    obs_property_set_long_description(lateral,"Adds a parallel acoustic passage around the tongue constriction for L. Illustrative geometry, not measured anatomy.");
    obs_properties_add_group(props,"tract_voice","Physical voice controls (Kelly–Lochbaum)",OBS_GROUP_NORMAL,tractVoice);
    obs_properties_add_bool(props,"sequence_mode","Use speech sequence");
    auto* sequence=obs_properties_add_text(props,"sequence","Speech sequence",OBS_TEXT_MULTILINE);
    obs_property_set_long_description(sequence,"One phrase per line (up to 8). @voice PITCH SPEED MOUTH THROAT changes voice settings for following phrases. @pause MILLISECONDS inserts silence. @tempo BPM sets 40–300 BPM; @rest TICKS inserts sixteenth-note rests; @repeat N retriggers the next phrase (1–8). The whole sequence must render within 20 seconds.");

    obs_properties_add_int_slider(props,"pitch","Pitch",1,255,1);
    obs_properties_add_int_slider(props,"speed","Speech duration / slowness",1,255,1);
    obs_properties_add_int_slider(props,"mouth","Mouth",1,255,1);
    obs_properties_add_int_slider(props,"throat","Throat",1,255,1);
    obs_properties_add_bool(props,"sing","Singing mode");
    obs_properties_add_bool(props,"phonetic","Phonetic input");
    auto* conflict=obs_properties_add_text(props,"speech_mode_conflict","Turn off incompatible singing, phonetic input or sequence mode shown above before speaking with this engine.",OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(conflict,true);
    obs_property_text_set_info_type(conflict,OBS_TEXT_INFO_WARNING);
    obs_properties_add_int_slider(props,"dac_bits","DAC resolution",2,16,1);
    obs_properties_add_int_slider(props,"sample_hold","Sample hold",1,16,1);
    obs_properties_add_float_slider(props,"volume","Playback volume",0,1,.01);
    obs_properties_add_int_slider(props,"repeat_count","Play count",1,16,1);
    auto* gap=obs_properties_add_int_slider(props,"repeat_gap","Pause between repeats",0,5000,10);
    obs_property_int_set_suffix(gap," ms");
    auto* s=static_cast<State*>(p);
    const char* current="Ready";
    if(s){std::lock_guard lock(s->mutex);current=s->status;}
    auto* note=obs_properties_add_text(props,"status",current,OBS_TEXT_INFO);
    obs_property_text_set_info_word_wrap(note,true);
    obs_properties_add_button2(props,"speak","Speak",speak,p);
    obs_properties_add_button2(props,"stop","Stop",stop,p);
    obs_properties_add_button2(props,"replay","Replay last successful render",replay,p);
    obs_properties_add_button2(props,"refresh_status","Refresh status",refresh,p);
    for(auto key:{"engine","sequence_mode","sing","phonetic"})
        obs_property_set_modified_callback(obs_properties_get(props,key),speech_visibility);
    return props;
}
void status(void* p,calldata_t* d){
    auto* s=static_cast<State*>(p);std::lock_guard lock(s->mutex);
    calldata_set_string(d,"status",s->status);
}
// Stable, parameter-free actions use the existing worker and cancellation
// generation. No speech rendering or audio output on the caller thread.
void discover_actions(void*,calldata_t* d){
    calldata_set_string(d,"json",
        R"([{"id":"speak","label":"Speak configured phrase"},{"id":"replay","label":"Replay last successful render"},{"id":"stop","label":"Stop speech"}])");
}
void invoke_action(void* p,calldata_t* d){
    auto* s=static_cast<State*>(p);
    const char* raw=calldata_string(d,"id");
    calldata_set_bool(d,"accepted",false);
    if(!raw)return;
    const std::string_view id(raw);
    if(id=="stop"){calldata_set_bool(d,"accepted",s->stop());return;}
    if(id!="speak"&&id!="replay")return;
    if(!obs_source_active(s->source)||!obs_source_enabled(s->source)||obs_source_removed(s->source))return;
    if(id=="replay"&&!s->has_render.load(std::memory_order_acquire))return;
    try{
        auto* settings=obs_source_get_settings(s->source);
        if(!settings)return;
        std::unique_ptr<obs_data_t,decltype(&obs_data_release)> owned(settings,obs_data_release);
        auto request=read_request(settings);
        calldata_set_bool(d,"accepted",s->enqueue(id=="replay",std::move(request)));
    }catch(...){return;}
}
void* create(obs_data_t*,obs_source_t* source){
    try{
        auto s=std::make_unique<State>(source);
        // Native LPC is available even without either optional text backend.
        proc_handler_add(obs_source_get_proc_handler(source),"void hyperdsp_retro_speech_status_v1(out string status)",status,s.get());
        auto* proc=obs_source_get_proc_handler(source);
        proc_handler_add(proc,"void mqr_source_actions_v1(out string json)",discover_actions,s.get());
        proc_handler_add(proc,"void mqr_source_action_v1(string id, out bool accepted)",invoke_action,s.get());
        s->worker=std::thread(run,s.get());
        return s.release();
    }catch(...){return nullptr;}
}
void destroy(void* p){
    auto* s=static_cast<State*>(p);
    {std::lock_guard lock(s->mutex);s->closing=true;++s->generation;s->cv.notify_all();}
    if(s->worker.joinable())s->worker.join();
    delete s;
}
void deactivate(void* p){static_cast<State*>(p)->stop();}
const char* name(void*){return "HyperDSP Retro Speech";}
}
extern "C" {
obs_source_info retro_speech_source={
    .id="hyperdsp_retro_speech",.type=OBS_SOURCE_TYPE_INPUT,.output_flags=OBS_SOURCE_AUDIO,
    .get_name=name,.create=create,.destroy=destroy,.get_defaults=defaults,
    .get_properties=properties,.deactivate=deactivate
};
}
