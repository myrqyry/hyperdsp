#pragma once
#include "../../runtime/realtime-handoff.hpp"

namespace hyperdsp {
// Preserve the historical API and null-as-no-op behavior.
template<class T> using RealtimeHandoff = starter::runtime::RealtimeHandoff<T>;
}
