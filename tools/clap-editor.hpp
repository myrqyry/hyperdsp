#pragma once
#include "framework/dsp/clap_state.hpp"
#include "platform/native_library.hpp"
#include <clap/clap.h>
#include <QDialog>
#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QJsonObject>
#include <QJsonArray>
#include <QThread>
#include <atomic>
#include <chrono>
#include <map>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <poll.h>
#include <array>
#include <thread>
#include <future>
#include <pthread.h>

namespace hyperdsp {
// Isolated draft editor. Main-thread calls belong to QApplication. A silent
// worker supplies process calls for plugins that commit GUI edits in DSP.
class ClapEditor final:public QDialog {
    void* library_=nullptr;
    const clap_plugin_entry_t* entry_=nullptr;
    const clap_plugin_t* plugin_=nullptr;
    const clap_plugin_gui_t* gui_=nullptr;
    bool initialized_=false,created_=false,floating_=false,active_=false;
    std::thread audio_;
    std::atomic<bool> stop_{false},audioFailed_{false},restart_{false};
    std::atomic<pthread_t> audioOwner_{};
    unsigned inChannels_=0,outChannels_=0;
    std::vector<clap_event_param_value_t> initialEvents_;
    std::atomic<bool> captureBlocked_{false};
    size_t limit_=clap_state_limit;
    QWidget* surface_=nullptr;
    QLabel* status_=nullptr;
    QTimer pump_;
    std::atomic<bool> callback_{false},flush_{false},closed_{false};
    std::atomic<uint64_t> resize_{0};
    std::atomic<int> visibility_{0};
    using Clock=std::chrono::steady_clock;
    struct Timer {uint32_t period;Clock::time_point due;};
    std::map<clap_id,Timer> timers_;
    std::map<int,clap_posix_fd_flags_t> fds_;
    clap_id next_=1;
    static ClapEditor& self(const clap_host_t* h){return *static_cast<ClapEditor*>(h->host_data);}
    bool mainThread()const{return QThread::currentThread()==thread();}
    static bool validFlags(uint32_t f){return f&&!(f&~7u);}
    static const void* extension(const clap_host_t*,const char* id){
        if(!id)return nullptr;
        static const clap_host_thread_check_t thread{
            [](const clap_host_t* h){return self(h).mainThread();},[](const clap_host_t* h){return self(h).audioOwner_.load()==pthread_self();}
        };
        static const clap_host_params_t params{
            [](const clap_host_t*,clap_param_rescan_flags){},
            [](const clap_host_t*,clap_id,clap_param_clear_flags){},
            [](const clap_host_t* h){self(h).flush_=true;}
        };
        static const clap_host_state_t state{[](const clap_host_t*){}};
        static const clap_host_timer_support_t timer{
            [](const clap_host_t* h,uint32_t period,clap_id* id){
                auto& s=self(h);if(!s.mainThread()||!id||s.timers_.size()>=64)return false;
                period=std::clamp(period,1u,60000u);*id=s.next_++;
                s.timers_[*id]={period,Clock::now()+std::chrono::milliseconds(period)};return true;
            },
            [](const clap_host_t* h,clap_id id){auto& s=self(h);return s.mainThread()&&s.timers_.erase(id)>0;}
        };
        static const clap_host_posix_fd_support_t fd{
            [](const clap_host_t* h,int fd,clap_posix_fd_flags_t flags){
                auto& s=self(h);return s.mainThread()&&fd>=0&&validFlags(flags)&&s.fds_.size()<64&&s.fds_.emplace(fd,flags).second;
            },
            [](const clap_host_t* h,int fd,clap_posix_fd_flags_t flags){
                auto& s=self(h);if(!s.mainThread()||!validFlags(flags)||!s.fds_.contains(fd))return false;
                s.fds_[fd]=flags;return true;
            },
            [](const clap_host_t* h,int fd){auto& s=self(h);return s.mainThread()&&s.fds_.erase(fd)>0;}
        };
        static const clap_host_gui_t gui{
            [](const clap_host_t*){},
            [](const clap_host_t* h,uint32_t w,uint32_t v){
                if(!w||!v||w>8192||v>8192)return false;
                self(h).resize_=uint64_t(w)<<32|v;return true;
            },
            [](const clap_host_t* h){self(h).visibility_=1;return true;},
            [](const clap_host_t* h){self(h).visibility_=-1;return true;},
            [](const clap_host_t* h,bool){self(h).closed_=true;}
        };
        if(!std::strcmp(id,CLAP_EXT_THREAD_CHECK))return &thread;
        if(!std::strcmp(id,CLAP_EXT_PARAMS))return &params;
        if(!std::strcmp(id,CLAP_EXT_STATE))return &state;
        if(!std::strcmp(id,CLAP_EXT_TIMER_SUPPORT))return &timer;
        if(!std::strcmp(id,CLAP_EXT_POSIX_FD_SUPPORT))return &fd;
        if(!std::strcmp(id,CLAP_EXT_GUI))return &gui;
        return nullptr;
    }
    clap_host_t host_{CLAP_VERSION,this,"HyperDSP Draft Editor","HyperDSP","https://github.com/myrqyry/hyperdsp","0.1",extension,
        [](const clap_host_t* h){self(h).restart_=true;}, // unsupported dynamic layout changes
        [](const clap_host_t*){}, // no audio audition in this editor
        [](const clap_host_t* h){self(h).callback_=true;}};
    const clap_plugin_params_t* params()const{return static_cast<const clap_plugin_params_t*>(plugin_->get_extension(plugin_,CLAP_EXT_PARAMS));}
    bool deliver(const std::vector<clap_event_param_value_t>& events){
        auto* p=params();if(!p||!p->flush)return events.empty();
        clap_input_events_t in{const_cast<void*>(static_cast<const void*>(&events)),
            [](const clap_input_events_t* e){return uint32_t(static_cast<const std::vector<clap_event_param_value_t>*>(e->ctx)->size());},
            [](const clap_input_events_t* e,uint32_t i)->const clap_event_header_t*{
                auto& v=*static_cast<const std::vector<clap_event_param_value_t>*>(e->ctx);return i<v.size()?&v[i].header:nullptr;}};
        clap_output_events_t out{nullptr,[](const clap_output_events_t*,const clap_event_header_t* h){return h&&h->size>=sizeof(*h);}};
        p->flush(plugin_,&in,&out);return true;
    }
    bool drain(){
        for(int i=0;i<64;++i){
            bool cb=callback_.exchange(false),fl=flush_.exchange(false);
            if(!cb&&!fl)return true;
            if(cb){if(!plugin_->on_main_thread)return false;plugin_->on_main_thread(plugin_);}
            if(fl&&!active_&&!deliver({}))return false;
        }
        return false;
    }
    void resizeSurface(uint32_t w,uint32_t h){
        const auto scale=std::max(1.,double(surface_->devicePixelRatioF()));
        surface_->setFixedSize(int(std::ceil(w/scale)),int(std::ceil(h/scale)));
    }
    bool startAudio(){
        auto* ports=static_cast<const clap_plugin_audio_ports_t*>(plugin_->get_extension(plugin_,CLAP_EXT_AUDIO_PORTS));
        if(!ports||!ports->count||!ports->get||!plugin_->activate||!plugin_->deactivate||!plugin_->start_processing||!plugin_->stop_processing||!plugin_->process)return false;
        for(bool input:{true,false}){
            unsigned count=ports->count(plugin_,input);clap_audio_port_info_t info{};
            if(count>1||(!input&&count!=1)||(count&&(!ports->get(plugin_,0,input,&info)||!info.channel_count||info.channel_count>8)))return false;
            (input?inChannels_:outChannels_)=count?info.channel_count:0;
        }
        restart_=false; // initial state/GUI is still inactive; read ports above
        active_=plugin_->activate(plugin_,48000,1,256);if(!active_)return false;
        stop_=false;audioFailed_=false;std::promise<bool> ready;auto started=ready.get_future();
        audio_=std::thread([this,ready=std::move(ready)]()mutable{
            audioOwner_.store(pthread_self());
            if(!plugin_->start_processing(plugin_)){audioOwner_.store(pthread_t{});ready.set_value(false);return;}
            ready.set_value(true);
            std::array<std::array<float,256>,8> inputs{},outputs{};
            std::array<float*,8> in{},out{};
            for(unsigned c=0;c<8;++c){in[c]=inputs[c].data();out[c]=outputs[c].data();}
            clap_audio_buffer_t ib{in.data(),nullptr,inChannels_,0,0},ob{out.data(),nullptr,outChannels_,0,0};
            clap_input_events_t events{&initialEvents_,[](const clap_input_events_t* e){return uint32_t(static_cast<const std::vector<clap_event_param_value_t>*>(e->ctx)->size());},
                [](const clap_input_events_t* e,uint32_t i)->const clap_event_header_t*{auto& v=*static_cast<const std::vector<clap_event_param_value_t>*>(e->ctx);return i<v.size()?&v[i].header:nullptr;}};
            clap_output_events_t output{nullptr,[](const clap_output_events_t*,const clap_event_header_t* h){return h&&h->size>=sizeof(*h);}};
            int64_t time=0;
            do{
                for(auto& c:inputs)c.fill(0);
                for(auto& c:outputs)c.fill(0);
                clap_process_t process{time,256,nullptr,inChannels_?&ib:nullptr,&ob,inChannels_?1u:0u,1,&events,&output};
                auto status=plugin_->process(plugin_,&process);
                initialEvents_.clear();time+=256;
                if(status<CLAP_PROCESS_CONTINUE||status>CLAP_PROCESS_SLEEP){audioFailed_=true;break;}
                if(stop_.load()||restart_.load())break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }while(true);
            plugin_->stop_processing(plugin_);audioOwner_.store(pthread_t{});
        });
        if(!started.get()){audio_.join();plugin_->deactivate(plugin_);active_=false;return false;}
        return true;
    }
    void stopAudio(){
        stop_=true;if(audio_.joinable())audio_.join();
        if(active_){plugin_->deactivate(plugin_);active_=false;}
    }
    void tick(){
        if(!plugin_)return;
        if(audioFailed_||restart_){captureBlocked_=true;status_->setText("Plugin processing stopped or requested reconfiguration; discard this editor.");}
        if(!drain()){captureBlocked_=true;status_->setText("Plugin callback flood; close and discard.");pump_.stop();return;}
        auto now=Clock::now();std::vector<clap_id> due;
        for(auto& [id,t]:timers_)if(t.due<=now){t.due=now+std::chrono::milliseconds(t.period);due.push_back(id);}
        auto* timer=static_cast<const clap_plugin_timer_support_t*>(plugin_->get_extension(plugin_,CLAP_EXT_TIMER_SUPPORT));
        if(timer&&timer->on_timer)for(auto id:due)if(timers_.contains(id))timer->on_timer(plugin_,id);
        std::vector<pollfd> fds;
        for(auto [fd,flags]:fds_)fds.push_back({fd,short((flags&CLAP_POSIX_FD_READ?POLLIN:0)|(flags&CLAP_POSIX_FD_WRITE?POLLOUT:0)),0});
        auto* io=static_cast<const clap_plugin_posix_fd_support_t*>(plugin_->get_extension(plugin_,CLAP_EXT_POSIX_FD_SUPPORT));
        if(io&&io->on_fd&&!fds.empty()&&poll(fds.data(),fds.size(),0)>0)for(auto f:fds)if(f.revents&&fds_.contains(f.fd)){
            auto flags=(f.revents&POLLIN?CLAP_POSIX_FD_READ:0)|(f.revents&POLLOUT?CLAP_POSIX_FD_WRITE:0)|(f.revents&(POLLERR|POLLHUP|POLLNVAL)?CLAP_POSIX_FD_ERROR:0);
            if(flags)io->on_fd(plugin_,f.fd,flags);
        }
        if(closed_.exchange(false)&&created_){gui_->destroy(plugin_);created_=false;surface_->hide();status_->setText("Plugin window closed. Capture its state or discard.");}
        if(!created_)return;
        auto size=resize_.exchange(0);
        if(size&&!floating_)resizeSurface(uint32_t(size>>32),uint32_t(size));
        auto v=visibility_.exchange(0);
        if(v>0&&gui_->show)gui_->show(plugin_);
        if(v<0&&gui_->hide)gui_->hide(plugin_);
    }
public:
    ClapEditor(){
        setWindowTitle("HyperDSP · Native draft editor");
        auto* l=new QVBoxLayout(this);
        status_=new QLabel("Edit the plugin, then capture its state. No live audio is connected.");status_->setWordWrap(true);l->addWidget(status_);
        surface_=new QWidget;surface_->setAttribute(Qt::WA_NativeWindow);surface_->setMinimumSize(100,40);l->addWidget(surface_);
        auto* buttons=new QHBoxLayout;auto* save=new QPushButton("Capture to draft"),*cancel=new QPushButton("Discard");
        save->setObjectName("captureNativeEditor");buttons->addWidget(save);buttons->addWidget(cancel);l->addLayout(buttons);
        connect(save,&QPushButton::clicked,this,&QDialog::accept);connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(&pump_,&QTimer::timeout,this,[this]{tick();});
    }
    ~ClapEditor()override{closePlugin();}
    void closePlugin(){
        pump_.stop();stopAudio();
        if(plugin_&&created_){if(gui_->hide)gui_->hide(plugin_);gui_->destroy(plugin_);created_=false;}
        if(plugin_){plugin_->destroy(plugin_);plugin_=nullptr;}
        timers_.clear();fds_.clear();
        if(initialized_){entry_->deinit();initialized_=false;}
        platform::close_library(library_);library_=nullptr;entry_=nullptr;
    }
    bool open(const QJsonObject& request,QString& error){
        auto fail=[&](const char* s){error=QString::fromUtf8(s);closePlugin();return false;};
        if(library_||!mainThread())return false;
        auto path=request.value("path").toString().toStdString(),id=request.value("id").toString().toStdString();
        auto limit=request.value("limit").toInt();if(limit<1||limit>int(clap_state_limit)||id.empty()||!platform::absolute_library_path(path))return fail("Invalid draft editor request");
        limit_=size_t(limit);library_=platform::open_library(path);
        entry_=platform::library_symbol<const clap_plugin_entry_t*>(library_,"clap_entry");
        if(!entry_||!clap_version_is_compatible(entry_->clap_version)||!entry_->init||!entry_->deinit||!entry_->get_factory||!entry_->init(path.c_str()))return fail("Cannot initialize CLAP library");
        initialized_=true;
        auto* f=static_cast<const clap_plugin_factory_t*>(entry_->get_factory(CLAP_PLUGIN_FACTORY_ID));
        if(!f||!f->create_plugin)return fail("Plugin factory unavailable");
        plugin_=f->create_plugin(f,&host_,id.c_str());
        if(!plugin_)return fail("Cannot create plugin");
        if(!plugin_->destroy){plugin_=nullptr;return fail("Invalid plugin lifecycle");}
        if(!plugin_->init||!plugin_->get_extension||!plugin_->init(plugin_)||!drain())return fail("Plugin initialization failed");
        auto* state=static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_,CLAP_EXT_STATE));
        if(!state||!state->save||!state->load)return fail("Plugin has no native state round trip");
        if(request.contains("state")){
            auto encoded=request.value("state");if(!encoded.isString()||request.value("params").toObject().size())return fail("Invalid initial state");
            auto bytes=decode_clap_state(encoded.toString().toStdString());if(!bytes||bytes->size()>limit_)return fail("Initial state exceeds bounds");
            struct Reader{const std::string& bytes;size_t offset=0;} reader{*bytes};
            clap_istream_t stream{&reader,[](const clap_istream_t* s,void* dst,uint64_t n)->int64_t{
                auto& r=*static_cast<Reader*>(s->ctx);if(n&&!dst)return -1;
                auto count=std::min<uint64_t>(n,r.bytes.size()-r.offset);if(count)std::memcpy(dst,r.bytes.data()+r.offset,size_t(count));r.offset+=size_t(count);return int64_t(count);}};
            if(!state->load(plugin_,&stream)||!drain())return fail("Plugin rejected initial state");
        }else{
            auto patch=request.value("params").toObject();std::vector<clap_event_param_value_t> events;
            auto* p=params();
            if(patch.size()>256||(!patch.isEmpty()&&(!p||!p->count||!p->get_info||!p->flush)))return fail("Invalid parameter patch");
            if(!patch.isEmpty()){
                auto n=p->count(plugin_);if(n>4096)return fail("Too many plugin parameters");
                for(auto it=patch.begin();it!=patch.end();++it){
                    bool ok=false;auto key=it.key();uint32_t target=key.mid(6).toUInt(&ok);
                    if(!key.startsWith("param_")||!ok||!it.value().isDouble())return fail("Invalid parameter identity");
                    clap_param_info_t info{};bool found=false;
                    for(uint32_t i=0;i<n;++i)if(p->get_info(plugin_,i,&info)&&info.id==target){found=true;break;}
                    double value=it.value().toDouble();
                    if(!found||(info.flags&(CLAP_PARAM_IS_READONLY|CLAP_PARAM_IS_HIDDEN))||!std::isfinite(value)||value<info.min_value||value>info.max_value||((info.flags&CLAP_PARAM_IS_STEPPED)&&std::trunc(value)!=value))return fail("Invalid plugin parameter value");
                    clap_event_param_value_t e{};e.header={sizeof(e),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_PARAM_VALUE,0};e.param_id=target;e.cookie=info.cookie;e.note_id=-1;e.port_index=-1;e.channel=-1;e.key=-1;e.value=value;events.push_back(e);
                }
                initialEvents_=std::move(events);
            }
        }
        gui_=static_cast<const clap_plugin_gui_t*>(plugin_->get_extension(plugin_,CLAP_EXT_GUI));
        if(!gui_||!gui_->is_api_supported||!gui_->create||!gui_->destroy||!gui_->show)return fail("Plugin has no supported native GUI");
        floating_=!gui_->is_api_supported(plugin_,CLAP_WINDOW_API_X11,false);
        if(floating_&&!gui_->is_api_supported(plugin_,CLAP_WINDOW_API_X11,true))return fail("Plugin has no X11 editor");
        if(!gui_->create(plugin_,CLAP_WINDOW_API_X11,floating_))return fail("Native GUI creation failed");
        created_=true;
        clap_window_t window{};window.api=CLAP_WINDOW_API_X11;window.x11=static_cast<unsigned long>(surface_->winId());
        if(floating_){surface_->hide();if(gui_->suggest_title)gui_->suggest_title(plugin_,"HyperDSP · Native draft");if(gui_->set_transient)gui_->set_transient(plugin_,&window);}
        else{
            uint32_t w=0,h=0;
            if(!gui_->get_size||!gui_->get_size(plugin_,&w,&h)||!w||!h||w>8192||h>8192||!gui_->set_parent)return fail("Invalid native GUI size or parent support");
            resizeSurface(w,h);
            if(!gui_->set_parent(plugin_,&window))return fail("Cannot embed plugin window");
        }
        if(!startAudio()||!drain()||!gui_->show(plugin_))return fail("Cannot start draft editor processing");
        pump_.start(10);error.clear();return true;
    }
    ClapState capture(QString& error){
        if(!plugin_||captureBlocked_||audioFailed_||restart_){error="Plugin processing failed or requested reconfiguration";return {};}
        stopAudio();
        if(audioFailed_||restart_||!drain()){error="Plugin unavailable or callback flood";return {};}
        auto* ext=static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_,CLAP_EXT_STATE));
        struct Writer{std::string bytes;size_t limit;bool failed=false;} writer{{},limit_};
        clap_ostream_t stream{&writer,[](const clap_ostream_t* s,const void* data,uint64_t n)->int64_t{
            auto& w=*static_cast<Writer*>(s->ctx);if(w.failed||(n&&!data)||n>w.limit-w.bytes.size()){w.failed=true;return -1;}
            try{if(n)w.bytes.append(static_cast<const char*>(data),size_t(n));}catch(...){w.failed=true;return -1;}return int64_t(n);
        }};
        if(!ext||!ext->save||!ext->save(plugin_,&stream)||writer.failed){error="Native state unavailable or exceeds draft limit";return {};}
        error.clear();return std::move(writer.bytes);
    }
};
}
