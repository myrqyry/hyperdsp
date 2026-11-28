#pragma once
#include <cstdint>
#include <string_view>
#include <vector>
namespace hyperdsp {
constexpr unsigned lpc_rate=8000;
bool render_tms5220(std::string_view hex,std::vector<int16_t>& out);
}
