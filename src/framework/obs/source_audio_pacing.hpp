#pragma once
#include <chrono>

namespace hyperdsp {
enum class SourceAudioPacing { keep, reanchor, restart };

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
