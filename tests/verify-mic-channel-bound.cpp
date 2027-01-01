// Sentinel regression: filter_audio must process only the configured
// channel count. A non-null planar pointer beyond state->channels (here
// stereo, so index 2) must be left byte-identical, while the configured
// channels are processed normally. Calls the production filter callback
// directly because OBS routing never exposes the extra pointer.
#include <obs.h>
#include <obs-module.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" struct obs_source_info mic_filter;

int main() {
    if (!obs_startup("en-US", nullptr, nullptr)) return 2;
    obs_audio_info ai{};
    ai.samples_per_sec = 48000;
    ai.speakers = SPEAKERS_STEREO;
    if (!obs_reset_audio(&ai)) return 3;

    auto* settings = obs_data_create();
    obs_data_set_int(settings, "mic_type", 3); // Ribbon high-end rolloff
    void* filter = mic_filter.create(settings, nullptr);
    if (!filter) return 4;

    constexpr uint32_t frames = 480;
    std::array<float, frames> left{}, right{}, sentinel{};
    for (uint32_t i = 0; i < frames; ++i) {
        const float phase = float(i * 6.283185307179586 * 9000.0 / 48000.0);
        left[i] = 0.4f * std::sin(phase);
        right[i] = 0.16f * std::sin(phase);
        sentinel[i] = 0.4f * std::sin(phase);
    }
    const auto sentinel_before = sentinel;
    const auto left_before = left;

    obs_audio_data frame{};
    frame.data[0] = reinterpret_cast<uint8_t*>(left.data());
    frame.data[1] = reinterpret_cast<uint8_t*>(right.data());
    frame.data[2] = reinterpret_cast<uint8_t*>(sentinel.data());
    frame.frames = frames;
    frame.timestamp = 0;
    // Warm the DSP state, then measure a second block.
    mic_filter.filter_audio(filter, &frame);
    const auto sentinel_after_warm = sentinel;
    mic_filter.filter_audio(filter, &frame);

    const bool sentinel_untouched =
        std::memcmp(sentinel.data(), sentinel_before.data(), sizeof(sentinel)) == 0 &&
        std::memcmp(sentinel_after_warm.data(), sentinel_before.data(), sizeof(sentinel)) == 0;
    const bool configured_processed =
        std::memcmp(left.data(), left_before.data(), sizeof(left)) != 0;
    std::printf("MIC_CHANNEL_BOUND sentinel_untouched=%d configured_processed=%d pass=%d\n",
                sentinel_untouched, configured_processed,
                sentinel_untouched && configured_processed);

    mic_filter.destroy(filter);
    obs_data_release(settings);
    obs_shutdown();
    return sentinel_untouched && configured_processed ? 0 : 1;
}
