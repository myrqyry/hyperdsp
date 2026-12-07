#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QDial>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <thread>
#include <array>
#include <atomic>
#include <algorithm>
#include "interop/audience_envelope_v1.hpp"
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

OBS_DECLARE_MODULE()

namespace {
int failures = 0;
void check(const char *name, bool ok)
{
	blog(ok ? LOG_INFO : LOG_ERROR, "DSPCROWD %s=%d", name, ok);
	if (!ok)
		++failures;
}
obs_source_t *createColor(const char *name, const char *uuid)
{
	auto *entry = obs_data_create();
	obs_data_set_string(entry, "id", "color_source_v3");
	obs_data_set_string(entry, "name", name);
	obs_data_set_string(entry, "uuid", uuid);
	auto *source = obs_load_source(entry);
	obs_data_release(entry);
	return source;
}
long long setting(obs_source_t *source, const char *key)
{
	if (!source)
		return -1;
	auto *data = obs_source_get_settings(source);
	const auto result = obs_data_get_int(data, key);
	obs_data_release(data);
	return result;
}
void emitChat(const QString &id, const QString &user, const QString &origin = "live", const QString &room = "room",
	      bool emote = true)
{
	const QJsonObject actor{{"platform", "twitch"}, {"id", user}, {"username", user}};
	QJsonObject event{
		{"type", "message"},
		{"platform", "twitch"},
		{"channelName", room},
		{"id", id},
		{"origin", origin},
		{"timestamp", QDateTime::currentMSecsSinceEpoch()},
		{"user", actor},
		{"message",
		 QJsonObject{{"id", id},
			     {"platform", "twitch"},
			     {"channelName", room},
			     {"user", actor},
			     {"fragments", QJsonArray{QJsonObject{
						   {"type", emote ? "emote" : "text"},
						   {"emote", QJsonObject{{"id", "test"}, {"provider", "twitch"}}}}}}}}};
	const auto bytes = QJsonDocument(event).toJson(QJsonDocument::Compact);
	calldata_t data;
	calldata_init(&data);
	calldata_set_int(&data, "sequence", 1);
	calldata_set_string(&data, "type", "message");
	calldata_set_string(&data, "platform", "twitch");
	calldata_set_string(&data, "channel", qPrintable(room));
	calldata_set_string(&data, "json", bytes.constData());
	signal_handler_signal(obs_get_signal_handler(), "chatterino7_chat_event_v1", &data);
	calldata_free(&data);
}
bool arm(QAction *menu)
{
	if (!menu)
		return false;
	bool accepted = false;
	QTimer::singleShot(0, qApp, [&] {
		auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
		if (!dialog)
			return;
		auto *channel = dialog->findChild<QLineEdit *>("crowd-channel");
		auto *target = dialog->findChild<QComboBox *>("crowd-target");
		auto *full = dialog->findChild<QSpinBox *>("crowd-full");
		auto *low = dialog->findChild<QSpinBox *>("crowd-low");
		auto *high = dialog->findChild<QSpinBox *>("crowd-high");
		auto *buttons = dialog->findChild<QDialogButtonBox *>();
		if (channel && target && target->count() == 1 && full && low && high && buttons) {
			channel->setText("room");
			full->setValue(2);
			low->setValue(10);
			high->setValue(60);
			accepted = buttons->button(QDialogButtonBox::Ok)->isEnabled();
		}
		if (accepted)
			dialog->accept();
		else
			dialog->reject();
	});
	menu->trigger();
	return accepted && menu->text().contains("(armed)");
}
struct Capture {
    std::atomic<unsigned> count{0};
    std::atomic<double> energy{0};
    static void receive(void *p,obs_source_t*,const audio_data *data,bool muted){
        auto &c=*static_cast<Capture*>(p);
        if(muted||!data->data[0])return;
        auto *x=reinterpret_cast<const float*>(data->data[0]);
        double e=0;
        for(unsigned i=0;i<data->frames;++i)e+=x[i]*x[i];
        c.energy.fetch_add(e);c.count.fetch_add(data->frames);
    }
};
static obs_source_info tone_info{};
void stream(obs_source_t *s,int rounds,bool gui=true){
    std::array<float,480> l{},r{};
    for(int i=0;i<480;++i){l[i]=.4f*std::sin(6.283185307179586*i/48.);r[i]=l[i]*.4f;}
    for(int k=0;k<rounds;++k){
        obs_source_audio packet{};
        packet.data[0]=reinterpret_cast<uint8_t*>(l.data());
        packet.data[1]=reinterpret_cast<uint8_t*>(r.data());
        packet.frames=480;packet.speakers=SPEAKERS_STEREO;
        packet.format=AUDIO_FORMAT_FLOAT_PLANAR;packet.samples_per_sec=48000;
        packet.timestamp=os_gettime_ns();
        obs_source_output_audio(s,&packet);
        if(gui)QTest::qWait(10);else os_sleep_ms(10);
    }
}
double measure(obs_source_t *s,bool gui=true){
    stream(s,60,gui);
    Capture c;obs_source_add_audio_capture_callback(s,Capture::receive,&c);
    stream(s,35,gui);
    obs_source_remove_audio_capture_callback(s,Capture::receive,&c);
    return c.count?std::sqrt(c.energy.load()/c.count.load()):-1.;
}
void probe()
{
    auto *main=static_cast<QMainWindow*>(obs_frontend_get_main_window());
    auto *menu=main->findChild<QAction*>("timeline-crowd-conductor");
    auto *a=createColor("Crowd primary","aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa");
    auto *b=createColor("Crowd follower","bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb");
    auto *scene=obs_scene_create("Audience audio fixture");
    if(a)obs_scene_add(scene,a);if(b)obs_scene_add(scene,b);
    obs_frontend_set_current_scene(obs_scene_get_source(scene));
    tone_info.id="crowd_audio_fixture";tone_info.type=OBS_SOURCE_TYPE_INPUT; tone_info.output_flags=OBS_SOURCE_AUDIO;
    tone_info.get_name=[](void*){return "Crowd audio fixture";};
    tone_info.create=[](obs_data_t*,obs_source_t*s)->void*{return s;};tone_info.destroy=[](void*){};
    obs_register_source(&tone_info);
    auto *tone=obs_source_create(tone_info.id,"Crowd test tone",nullptr,nullptr);
    auto *settings=obs_data_create();
    obs_data_set_int(settings,"mode",1);obs_data_set_double(settings,"center",1000);
    obs_data_set_double(settings,"depth",0);obs_data_set_double(settings,"feedback",0);
    obs_data_set_int(settings,"stages",2);obs_data_set_double(settings,"mix",0);
    obs_data_set_int(settings,"route1_source",12);obs_data_set_int(settings,"route1_target",4);
    obs_data_set_double(settings,"route1_amount",.5);
    auto *filter=obs_source_create("hyperdsp_space_filter","Audience phaser",settings,nullptr);
    obs_data_release(settings);
    check("real_modules",a&&b&&tone&&filter&&menu&&obs_get_module("hyperdsp"));
    if(tone&&filter&&a&&b&&menu){
        auto *props=obs_source_properties(filter);
        auto *route=props?obs_properties_get(props,"route1_source"):nullptr;
        bool found=false;
        if(route)for(size_t i=0;i<obs_property_list_item_count(route);++i)
            if(obs_property_list_item_int(route,i)==12)found=true;
        check("native_choice",found);if(props)obs_properties_destroy(props);
        obs_source_filter_add(tone,filter);
        obs_source_inc_active(tone);obs_source_set_audio_active(tone,true);
        obs_source_set_audio_mixers(tone,1);obs_set_output_source(1,tone);
        auto idle=measure(tone);
        check("disarmed_dry",idle>.26&&idle<.30);
        check("arm",arm(menu));
        emitChat("one","a");auto single=measure(tone);
        check("one_viewer_dry",std::abs(single-idle)<.015);
        emitChat("two","b");QTest::qWait(2400);
        auto live=measure(tone);
        check("audience_notch",live>=0&&live<.025);
        // No event processing: actual provider heartbeat goes stale.
        os_sleep_ms(400); // settle past 750 ms expiry plus the configured release ramp
        auto stale=measure(tone,false);
        check("expired_restores_dry",std::abs(stale-idle)<.025);
        QTest::qWait(600);auto recover=measure(tone);
        check("heartbeat_recovers",recover>=0&&recover<.035);
        QTimer::singleShot(0,qApp,[]{if(auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget()))dialog->reject();});
        menu->trigger();auto disarm=measure(tone);
        check("disarm_restores_dry",std::abs(disarm-idle)<.015);
        blog(LOG_INFO,"DSPCROWD_RMS idle=%f one=%f live=%f stale=%f recover=%f disarm=%f",idle,single,live,stale,recover,disarm);
        obs_set_output_source(1,nullptr);obs_source_dec_active(tone);obs_source_filter_remove(tone,filter);
    }
    if(filter)obs_source_release(filter);if(tone)obs_source_release(tone);
    if(a)obs_source_release(a);if(b)obs_source_release(b);obs_scene_release(scene);
    blog(LOG_INFO,"DSPCROWD failures=%d",failures);main->close();
}
void frontend(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
		QTimer::singleShot(1500, qApp, probe);
}
} // namespace

bool obs_module_load(void)
{
	signal_handler_add(
		obs_get_signal_handler(),
		"void chatterino7_chat_event_v1(int sequence, string type, string platform, string channel, string json)");
	obs_frontend_add_event_callback(frontend, nullptr);
	return true;
}
void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(frontend, nullptr);
}
