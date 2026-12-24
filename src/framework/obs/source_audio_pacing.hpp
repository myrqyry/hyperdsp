#pragma once
#include <chrono>
#include <cstdint>

namespace hyperdsp {
enum class SourceAudioPacing { keep, reanchor, restart };
inline bool valid_source_audio_rate(unsigned rate){return rate>=8000&&rate<=192000;}
inline unsigned source_audio_frames(unsigned rate){return valid_source_audio_rate(rate)?rate/100:0;}
inline std::chrono::nanoseconds source_audio_interval(unsigned rate){
    const auto frames=source_audio_frames(rate);
    return frames?std::chrono::nanoseconds(uint64_t(frames)*1000000000/rate):std::chrono::nanoseconds::zero();
}

// Drop the wall-clock backlog, not the musical state, for short scheduler
// stalls. After a longer outage retain the source's existing fail-closed
// recovery (panic, stop, or cut voices).
inline SourceAudioPacing source_audio_pacing(bool active, std::chrono::steady_clock::duration late,
                                             std::chrono::nanoseconds period) noexcept
{
    if (!active) return SourceAudioPacing::reanchor;
    if (late >= std::chrono::milliseconds(100)) return SourceAudioPacing::restart;
    return late > period * 2 ? SourceAudioPacing::reanchor : SourceAudioPacing::keep;
}
}
