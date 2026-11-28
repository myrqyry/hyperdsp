#pragma once
#include <cstdint>
#include <string_view>
#include <string>
#include <span>
#include <vector>
namespace hyperdsp {
constexpr unsigned lpc_rate=8000;
bool encode_tms5220_pcm(std::span<const int16_t> pcm,unsigned rate,std::string& hex);
bool render_tms5220(std::string_view hex,std::vector<int16_t>& out);
}
