#pragma once
struct obs_source;
namespace hyperdsp { bool show_sound_pad(obs_source* source); void close_sound_pads(); void unregister_sound_pads(); }
