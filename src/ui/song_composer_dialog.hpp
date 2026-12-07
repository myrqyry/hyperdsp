#pragma once
struct obs_source;
namespace hyperdsp {
void show_song_composer(obs_source*);
void register_song_properties();
void close_song_composers();
}
