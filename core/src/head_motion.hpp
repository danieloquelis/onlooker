// How fast the headset has been moving lately. A QR reading is up to 0.3 s
// old, so readings taken while the head moves are dropped.
#pragma once

#include <deque>

#include "maths.hpp"

namespace onlooker {

class HeadMotion {
public:
    // Call once a frame with the head's pose and the headset's time.
    void update(double time, Vec3 position, Quat rotation);

    // The fastest turn (degrees a second) and travel (metres a second) between
    // frames over the last kHeadWindow seconds.
    double turn_speed() const { return turn_; }
    double travel_speed() const { return travel_; }

private:
    struct Sample {
        double time;
        double turn;
        double travel;
    };
    bool have_last_ = false;
    double last_time_ = 0;
    Vec3 last_position_;
    Quat last_rotation_;
    double last_turn_ = 0, last_travel_ = 0;
    std::deque<Sample> samples_;
    double turn_ = 0, travel_ = 0;
};

}  // namespace onlooker
