#include "platform/speech_process.hpp"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace hyperdsp::platform;
using namespace std::chrono_literals;
int main(int argc,char** argv){
    if(argc>1){
        std::string mode=argv[1];
        if(mode=="echo"){
            std::string in;std::getline(std::cin,in);
            std::cout<<in<<'|'<<argv[2]<<'|'<<std::getenv("ESPEAK_DATA_PATH")<<'|'<<std::filesystem::current_path().filename().string();
            return 0;
        }
        if(mode=="large"){for(int i=0;i<10000;++i)std::cout<<"0123456789";return 0;}
        if(mode=="slow"){std::cout<<"partial"<<std::flush;std::this_thread::sleep_for(10s);return 0;}
        if(mode=="bad"){std::cout<<"not valid";return 4;}
        if(mode=="file"){
            std::ofstream out("speech.wav",std::ios::binary);for(int i=0;i<10000;++i)out<<"0123456789";
            std::this_thread::sleep_for(10s);return 0;
        }
        return 2;
    }
    SpeechWorkspace temp;
    if(!temp.valid())return 3;
    auto program=std::filesystem::absolute(argv[0]).string();
    auto root=temp.path();
    std::string output="unchanged";
    auto alive=[](){return true;};
    auto run=[&](std::vector<std::string> args,size_t limit=4096,std::chrono::steady_clock::duration deadline=2s){
        return run_speech_process(program,std::move(args),root,"hello\n",root.string(),limit,deadline,alive,output);
    };
    if(!run(std::vector<std::string>{"echo","a b;\"$(literal)"})||
       output!="hello|a b;\"$(literal)|"+root.string()+"|"+root.filename().string())return 4;
    output="unchanged";
    if(run(std::vector<std::string>{"large"},64)||output!="unchanged")return 5;
    if(run(std::vector<std::string>{"bad"})||output!="unchanged")return 6;
    auto started=std::chrono::steady_clock::now();
    if(run_speech_process(program,{"slow"},root,"","",64,100ms,alive,output)||
       output!="unchanged"||std::chrono::steady_clock::now()-started>2s)return 7;
    started=std::chrono::steady_clock::now();
    if(run_speech_process(program,{"slow"},root,"","",64,4s,[&]{return std::chrono::steady_clock::now()-started<60ms;},output)||
       output!="unchanged"||std::chrono::steady_clock::now()-started>2s)return 8;
    started=std::chrono::steady_clock::now();
    if(run_speech_process(program,{"file"},root,"","",64,4s,alive,output,root/"speech.wav",64)||
       output!="unchanged"||std::chrono::steady_clock::now()-started>2s)return 9;
    if(run_speech_process("relative",{},root,"","",64,1s,alive,output))return 10;
    std::puts("SPEECH_PROCESS_PASS=1");return 0;
}
