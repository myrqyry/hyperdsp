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
void stop_timeline_tempo();
}
