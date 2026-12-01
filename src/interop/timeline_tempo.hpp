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
void stop_timeline_tempo();
}
