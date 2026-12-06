// The offset between the phone's clock and the headset's, from pings.
#pragma once

#include <deque>

namespace onlooker {

class ClockSync {
public:
    // A pong for a ping sent at headset time `ping_time`, carrying the phone's
    // time `phone_time`, that arrived at headset time `arrival`.
    void add_pong(double ping_time, double phone_time, double arrival);

    bool known() const { return !pongs_.empty(); }
    // Phone time minus headset time. 0 until the first pong.
    double offset() const { return offset_; }
    // Of the pong the offset comes from. 0 until the first pong.
    double round_trip() const { return round_trip_; }

private:
    struct Pong {
        double round_trip;
        double offset;
    };
    std::deque<Pong> pongs_;
    double offset_ = 0;
    double round_trip_ = 0;
};

}  // namespace onlooker
