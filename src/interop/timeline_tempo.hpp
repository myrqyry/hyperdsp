#pragma once
#include <cstdint>
namespace hyperdsp {
// Control-path interest changes; all opted-in filters share one worker.
class TimelineTempoInterest {
    bool enabled_=false;
public:
    TimelineTempoInterest()=default;
    TimelineTempoInterest(const TimelineTempoInterest&)=delete;
    TimelineTempoInterest& operator=(const TimelineTempoInterest&)=delete;
    ~TimelineTempoInterest();
    void configure(bool);
};
// Audio path: one lock-free packed snapshot, no provider calls.
float timeline_tempo_bpm() noexcept;
// Control/worker path only; returns a predicted running position and
// continuity epoch. No additional provider polling or audio-thread lock.
struct TimelineLaunchClock {
    double position_ms=0,end_ms=0,bpm=0;
    unsigned beats_per_bar=0;
    uint64_t epoch=0;
};
bool timeline_launch_clock(TimelineLaunchClock&) noexcept;
// Stop/start are symmetric: stop joins the worker and clears the
// snapshot, start clears the stopping flag and respawns the worker if
// interests are still registered, so an in-process module restart
// resumes tempo polling instead of leaving it dead.
void start_timeline_tempo();
void stop_timeline_tempo();
}
