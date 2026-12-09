#pragma once
#ifndef _WIN32
#include "native_library.hpp"
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <poll.h>
#include <array>
#include <algorithm>
#include <cerrno>
#include <string>
#include <string_view>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <vector>
#ifdef __APPLE__
#include <crt_externs.h>
#else
extern char** environ;
#endif

namespace hyperdsp::platform {
class SpeechWorkspace {
    std::filesystem::path root_;
public:
    SpeechWorkspace(){
        std::error_code ec;
        auto dir=std::filesystem::temp_directory_path(ec);
        if(ec)return;
        auto name=(dir/"hyperdsp-speech-XXXXXX").string();
        if(mkdtemp(name.data()))root_=name;
    }
    ~SpeechWorkspace(){if(!root_.empty()){std::error_code ec;std::filesystem::remove_all(root_,ec);}}
    SpeechWorkspace(const SpeechWorkspace&)=delete;
    SpeechWorkspace& operator=(const SpeechWorkspace&)=delete;
    bool valid()const{return !root_.empty();}
    const std::filesystem::path& path()const{return root_;}
};
inline bool speech_executable(const std::filesystem::path& p){
    std::error_code ec;
    return p.is_absolute()&&std::filesystem::is_regular_file(p,ec)&&!ec&&access(p.c_str(),X_OK)==0;
}
// Worker-only, absolute executable, no shell. Private input file avoids
// SIGPIPE and stdin backpressure; stdout is drained in bounded chunks.
// Never publish output until exit status, cancellation and bounds agree.
template<class Current>
bool run_speech_process(const std::string& program,std::vector<std::string> args,
    const std::filesystem::path& cwd,std::string_view input,const std::string& voice_root,
    size_t limit,std::chrono::steady_clock::duration timeout,Current current,std::string& result,
    const std::filesystem::path& watched={},size_t file_limit=0){
    if(!current()||!speech_executable(native_path(program))||!cwd.is_absolute()||input.size()>4096||
       limit>1024*1024||timeout<=std::chrono::steady_clock::duration::zero())return false;
    SpeechWorkspace temp;if(!temp.valid())return false;
    auto in=temp.path()/"stdin";
    {std::ofstream f(in,std::ios::binary);f.write(input.data(),std::streamsize(input.size()));if(!f)return false;}
    int fds[2];
#ifdef __linux__
    if(pipe2(fds,O_CLOEXEC)!=0)return false;
#else
    if(pipe(fds)!=0)return false;
    if(fcntl(fds[0],F_SETFD,FD_CLOEXEC)<0||fcntl(fds[1],F_SETFD,FD_CLOEXEC)<0){close(fds[0]);close(fds[1]);return false;}
#endif
    struct Pipe {int* f;~Pipe(){for(int i=0;i<2;++i)if(f[i]>=0)close(f[i]);}} pipe_guard{fds};
    if(fds[0]<3||fds[1]<3||fcntl(fds[0],F_SETFL,O_NONBLOCK)<0)return false;
    args.insert(args.begin(),program);std::vector<char*> argv;
    for(auto& a:args){if(a.find('\0')!=a.npos)return false;argv.push_back(a.data());}
    argv.push_back(nullptr);
#ifdef __APPLE__
    char** inherited=*_NSGetEnviron();
#else
    char** inherited=environ;
#endif
    std::vector<std::string> env;
    for(auto p=inherited;*p;++p)if(!std::string_view(*p).starts_with("ESPEAK_DATA_PATH=")||voice_root.empty())env.emplace_back(*p);
    if(!voice_root.empty())env.push_back("ESPEAK_DATA_PATH="+voice_root);
    std::vector<char*> envp;for(auto& s:env)envp.push_back(s.data());envp.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    if(posix_spawn_file_actions_init(&actions))return false;
    struct Actions {posix_spawn_file_actions_t* a;~Actions(){posix_spawn_file_actions_destroy(a);}} action_guard{&actions};
    if(posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,in.c_str(),O_RDONLY,0)||
       posix_spawn_file_actions_adddup2(&actions,fds[1],STDOUT_FILENO)||
       posix_spawn_file_actions_addopen(&actions,STDERR_FILENO,"/dev/null",O_WRONLY,0)||
       posix_spawn_file_actions_addclose(&actions,fds[0])||
       posix_spawn_file_actions_addclose(&actions,fds[1])||
       posix_spawn_file_actions_addchdir_np(&actions,cwd.c_str()))return false;
    posix_spawnattr_t attr;if(posix_spawnattr_init(&attr))return false;
    struct Attr {posix_spawnattr_t* a;~Attr(){posix_spawnattr_destroy(a);}} attr_guard{&attr};
    if(posix_spawnattr_setpgroup(&attr,0)||posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP))return false;
    pid_t child=-1;
    if(posix_spawn(&child,program.c_str(),&actions,&attr,argv.data(),envp.data()))return false;
    close(fds[1]);fds[1]=-1;
    struct Child {
        pid_t pid;
        ~Child(){if(pid>0){kill(-pid,SIGKILL);int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}}}
    } process{child};
    const auto deadline=std::chrono::steady_clock::now()+timeout;
    std::string bytes;bytes.reserve(std::min(limit,size_t(8192)));
    std::array<char,8192> chunk{};
    auto bounded=[&]{
        if(watched.empty())return true;
        std::error_code ec;auto size=std::filesystem::file_size(watched,ec);
        return ec==std::errc::no_such_file_or_directory||(!ec&&size<=file_limit);
    };
    bool eof=false;
    for(;;){
        if(!current()||std::chrono::steady_clock::now()>=deadline||!bounded())return false;
        // One bounded read per iteration, so continuous writers cannot starve
        // the cancellation/deadline/file-size checks.
        if(!eof){
            auto n=read(fds[0],chunk.data(),chunk.size());
            if(n>0){if(size_t(n)>limit-bytes.size())return false;bytes.append(chunk.data(),size_t(n));continue;}
            if(n==0)eof=true;
            else if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)return false;
        }
        // Reap only after stdout closes; if descendants retain the pipe, the
        // deadline still kills the group while its leader's PID is reserved.
        if(eof){
            int status=0;auto waited=waitpid(child,&status,WNOHANG);
            if(waited==child){
                process.pid=-1;
                if(!WIFEXITED(status)||WEXITSTATUS(status)!=0||!current()||!bounded())return false;
                result=std::move(bytes);return true;
            }
            if(waited<0&&errno!=EINTR){process.pid=-1;return false;}
        }
        pollfd fd{fds[0],POLLIN,0};
        if(eof)poll(nullptr,0,15);else poll(&fd,1,15);
    }
}
}
#endif
