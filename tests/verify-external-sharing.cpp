#include "interop/external_inputs.hpp"
#include "interop/timeline_tempo.hpp"
#include "sight-signal-fixture.hpp"
#include <util/platform.h>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cmath>
using namespace std::chrono_literals;
namespace hyperdsp {
struct ExternalInputsTestAccess {
    static auto slot(const ExternalInputs& x,unsigned i){return x.slots_[i];}
};
}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"failed: %s\n",#x);return 1;}}while(0)
int main(){
    using namespace hyperdsp;
    // The same producer, stream and category must use one subscription,
    // including across independently configured effects.
    ExternalInputs a,b;
    auto slot=[](const ExternalInputs& x,unsigned i){return ExternalInputsTestAccess::slot(x,i);};
    a.configure(0,11,"microphone","");
    a.configure(1,11,"microphone","irrelevant");
    b.configure(0,11,"microphone","");
    b.configure(1,11,"other microphone","");
    CHECK(slot(a,0)&&slot(a,0)==slot(a,1)&&slot(a,0)==slot(b,0));
    CHECK(slot(a,0)!=slot(b,1));
    a.configure(2,6,"source/filter","Speech");
    b.configure(2,6,"source/filter","Speech");
    b.configure(3,6,"source/filter","Music");
    CHECK(slot(a,2)==slot(b,2)&&slot(a,2)!=slot(b,3));
    a.configure(0,0,"","");CHECK(!slot(a,0)&&slot(a,1)==slot(b,0));
    a.configure(0,12,"","");
    b.configure(0,12,"ignored stale source","ignored category");
    CHECK(slot(a,0)&&slot(a,0)==slot(b,0));
    a=ExternalInputs{};b=ExternalInputs{};
    CHECK(obs_startup("en-US",nullptr,nullptr));
    obs_audio_info ai{};ai.samples_per_sec=48000;ai.speakers=SPEAKERS_STEREO;
    CHECK(obs_reset_audio(&ai));
    obs_source_info info{};info.id="hyperdsp_external_sharing_fixture";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_AUDIO;
    info.get_name=[](void*){return "Fixture";};info.create=[](obs_data_t*,obs_source_t* s)->void*{return s;};info.destroy=[](void*){};
    obs_register_source(&info);
    obs_register_source(&sight_fixture::info);
    auto *mic=obs_source_create(info.id,"Test microphone",nullptr,nullptr);CHECK(mic);
    std::string uuid=obs_source_get_uuid(mic);
    start_external_polling();
    a.configure(0,11,uuid.c_str(),"");
    b.configure(0,11,uuid.c_str(),"");b.configure(1,11,uuid.c_str(),"");
    CHECK(slot(a,0)==slot(b,0)&&slot(b,0)==slot(b,1));
    std::this_thread::sleep_for(250ms);
    auto send=[&]{
      std::array<float,480> left{},right{};left.fill(.625f);right.fill(.125f);
      obs_source_audio audio{};audio.data[0]=reinterpret_cast<uint8_t*>(left.data());audio.data[1]=reinterpret_cast<uint8_t*>(right.data());
      audio.frames=480;audio.speakers=SPEAKERS_STEREO;audio.format=AUDIO_FORMAT_FLOAT_PLANAR;audio.samples_per_sec=48000;
      for(int i=0;i<30;++i){audio.timestamp=os_gettime_ns();obs_source_output_audio(mic,&audio);std::this_thread::sleep_for(10ms);}
    };
    send();
    auto p=a.snapshot(),q=b.snapshot();
    bool live=std::abs(p[0]-.625f)<.002f&&p[0]==q[0]&&q[0]==q[1];
    a.configure(0,0,"","");send();q=b.snapshot();
    bool retained=a.snapshot()[0]==0&&std::abs(q[0]-.625f)<.002f&&q[0]==q[1];
    obs_source_set_name(mic,"Renamed microphone");send();
    bool renamed=std::abs(b.snapshot()[0]-.625f)<.002f;
    obs_source_remove(mic);std::this_thread::sleep_for(200ms);
    bool removed=b.snapshot()[0]==0&&b.snapshot()[1]==0;
    std::weak_ptr<ExternalSubscription> weak=slot(b,0);
    b=ExternalInputs{};
    for(int i=0;i<10&&!weak.expired();++i)std::this_thread::sleep_for(100ms);
    bool expired=weak.expired();
    // Three distinct routes on one hand channel share a reader and a sample.
    a.configure(0,8,"test-hand","");
    a.configure(1,9,"test-hand","");
    a.configure(2,10,"test-hand","");
    auto wait_for=[&](auto predicate){
        for(int i=0;i<100;++i){
            if(predicate())return true;
            std::this_thread::sleep_for(20ms);
        }
        return false;
    };
    auto hand_live=[&]{
        auto v=a.snapshot();
        return std::abs(v[0]-.75f)<.002f&&std::abs(v[1]-.25f)<.002f&&std::abs(v[2]-.2f)<.002f;
    };
    bool hand=wait_for([&]{return hand_live()&&sight_fixture::calls>=6;});
    sight_fixture::ambiguous=true;
    bool invalid=wait_for([&]{auto v=a.snapshot();return v[0]==0&&v[1]==0&&v[2]==0;});
    sight_fixture::ambiguous=false;
    bool recovered=wait_for(hand_live);
    a=ExternalInputs{};
    bool released=wait_for([&]{return sight_fixture::reader_destroys==1;});
    stop_external_polling();
    // Teardown isolation + stop/start symmetry: a blocked deferred release
    // must not stall polling, and the same sidechain subscription must
    // re-attach after a restart without being reconfigured.
    bool teardown_isolated=false,restart_live=false;
    {
        struct SlowRelease final:DeferredGraphRelease {
            std::atomic<bool> entered{false},done{false};
            bool reclaim_if_ready()noexcept override{
                entered.store(true,std::memory_order_release);
                std::this_thread::sleep_for(600ms);
                done.store(true,std::memory_order_release);
                return true;
            }
        };
        auto slow=std::make_shared<SlowRelease>();
        auto* mic2=obs_source_create(info.id,"Restart microphone",nullptr,nullptr);
        CHECK(mic2);
        std::string uuid2=obs_source_get_uuid(mic2);
        ExternalInputs c;
        start_external_polling();
        watch_graph_release(slow);
        CHECK(wait_for([&]{return slow->entered.load(std::memory_order_acquire);}));
        c.configure(0,11,uuid2.c_str(),"");
        auto send2=[&]{
            std::array<float,480> left{},right{};left.fill(.625f);right.fill(.125f);
            obs_source_audio audio{};audio.data[0]=reinterpret_cast<uint8_t*>(left.data());audio.data[1]=reinterpret_cast<uint8_t*>(right.data());
            audio.frames=480;audio.speakers=SPEAKERS_STEREO;audio.format=AUDIO_FORMAT_FLOAT_PLANAR;audio.samples_per_sec=48000;
            for(int i=0;i<15;++i){audio.timestamp=os_gettime_ns();obs_source_output_audio(mic2,&audio);std::this_thread::sleep_for(10ms);}
        };
        send2();
        teardown_isolated=std::abs(c.snapshot()[0]-.625f)<.002f&&!slow->done.load(std::memory_order_acquire);
        stop_external_polling(); // detaches tap; teardown join waits out the slow release
        teardown_isolated=teardown_isolated&&slow->done.load(std::memory_order_acquire);
        start_external_polling();
        send2();
        restart_live=std::abs(c.snapshot()[0]-.625f)<.002f;
        stop_external_polling();
        obs_source_release(mic2);
    }
    std::printf("TEARDOWN_ISOLATED=%d RESTART_LIVE=%d\n",teardown_isolated,restart_live);
    CHECK(teardown_isolated&&restart_live);
    // Timeline tempo stop/start symmetry: interests registered before,
    // during and after a stop must not strand the worker dead or hang.
    {
        TimelineTempoInterest interest;
        interest.configure(true);
        std::this_thread::sleep_for(60ms);
        stop_timeline_tempo();
        start_timeline_tempo(); // respawns for the still-registered interest
        std::this_thread::sleep_for(60ms);
        CHECK(timeline_tempo_bpm()==0.f); // no timeline producer in fixture
        interest.configure(false);
        stop_timeline_tempo();
        TimelineTempoInterest late;
        late.configure(true); // registered while stopped
        start_timeline_tempo();
        std::this_thread::sleep_for(60ms);
        late.configure(false);
        stop_timeline_tempo();
        std::printf("TEMPO_RESTART_PASS=1\n");
    }
    const auto creates=sight_fixture::reader_creates.load();
    const auto reads=sight_fixture::calls.load(), inventories=sight_fixture::inventory_calls.load();
    std::printf("SIGHT_SHARING hand=%d invalid=%d recovered=%d creates=%u reads=%u inventories=%u\n",
        hand,invalid,recovered,creates,reads,inventories);
    const auto valid=sight_fixture::valid_inventories.load();
    obs_source_release(mic);obs_wait_for_destroy_queue();obs_shutdown();
    CHECK(hand&&invalid&&recovered&&released&&creates==1&&inventories>valid&&reads==valid);
    std::printf("EXTERNAL_SHARING live=%d retained=%d renamed=%d removed=%d expired=%d\n",live,retained,renamed,removed,expired);
    CHECK(live&&retained&&renamed&&removed&&expired);
    return 0;
}
