#include "head_motion.hpp"

#include <algorithm>

#include "tuning.hpp"

namespace onlooker {

void HeadMotion::update(double time, Vec3 position, Quat rotation) {
    if (have_last_) {
        double dt = std::max(0.001, time - last_time_);
        last_turn_ = angle_between(last_rotation_, rotation) / dt;
        last_travel_ = length(position - last_position_) / dt;
    }
    have_last_ = true;
    last_time_ = time;
    last_position_ = position;
    last_rotation_ = rotation;

    samples_.push_back({time, last_turn_, last_travel_});
    while (!samples_.empty() && time - samples_.front().time > tuning::kHeadWindow) samples_.pop_front();
    turn_ = 0;
    travel_ = 0;
    for (const Sample& s : samples_) {
        turn_ = std::max(turn_, s.turn);
        travel_ = std::max(travel_, s.travel);
    }
}

}  // namespace onlooker
