#pragma once
#include "../../runtime/realtime-snapshot.hpp"

namespace hyperdsp {
// Preserve the original by-value predicate API. A leased but rejected
// telemetry frame must still report unavailable; exceptions release the pin.
template<class T> class RealtimeSnapshot {
    starter::runtime::RealtimeSnapshot<T> snapshot_;
public:
    bool publish(const T& value) noexcept { return snapshot_.publish(value); }
    template<class Visitor> bool visit(Visitor visitor) {
        return snapshot_.visit_if(visitor);
    }
};
}
