#pragma once
#include <obs.h>
namespace hyperdsp {
// Control paths only. Never call on the audio/render callback. A refresh
// signal is delivered off the calling thread, after releasing model locks.
void request_properties_refresh(obs_source_t* source) noexcept;
void start_properties_refresh();
void stop_properties_refresh() noexcept;
}
