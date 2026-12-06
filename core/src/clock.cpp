#include "clock.hpp"

#include "tuning.hpp"

namespace onlooker {

void ClockSync::add_pong(double ping_time, double phone_time, double arrival) {
    pongs_.push_back({arrival - ping_time, phone_time - (ping_time + arrival) * 0.5});
    while (static_cast<int>(pongs_.size()) > tuning::kPongsKept) pongs_.pop_front();
    // The quickest round trip wins; of equals, the oldest.
    const Pong* best = &pongs_.front();
    for (const Pong& p : pongs_)
        if (p.round_trip < best->round_trip) best = &p;
    offset_ = best->offset;
    round_trip_ = best->round_trip;
}

}  // namespace onlooker
