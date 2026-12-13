// The phone's recent camera poses, in the phone's own tracking space.
#pragma once

#include <vector>

#include "maths.hpp"

namespace onlooker {

struct PhonePose {
    double time = 0;       // phone clock, seconds
    Vec3 position;         // the back camera's lens, metres
    Quat rotation;
    bool tracking = false; // the phone's tracking state was normal
    int epoch = 0;         // the phone's coordinate system
    bool key = false;      // the phone kept this frame's camera image
};

class PoseHistory {
public:
    // Poses are kept in the order they arrive. A new epoch drops every older
    // pose: they are in another coordinate system.
    void add(const PhonePose& pose);

    // The pose at phone time t, interpolated between the two poses either side
    // of it. False if there are none, if either is not tracking, if they are in
    // different epochs or more than kMaxPoseGap apart.
    bool at(double t, Vec3& position, Quat& rotation) const;

    // How fast the lens moves at phone time t, metres a second. False when a
    // pose either side of the window is missing.
    bool speed(double t, double& metres_per_second) const;

    // The newest pose, if the phone was tracking normally then. Poses can
    // come out of order; the newest is the one with the latest time.
    bool newest(PhonePose& pose) const;

    // The rhythm of the phone's key images: the time of the newest key pose,
    // and the time from one key image to the next. The period is taken from
    // the last kKeysWatched key poses so that a key image the phone skipped
    // does not stretch it. False until two key poses of this epoch have come.
    bool key_rhythm(double& newest_key, double& period) const;

    const PhonePose* latest() const { return poses_.empty() ? nullptr : &poses_.back(); }
    int epoch() const { return epoch_; }
    int jumps() const { return jumps_; }   // epoch changes after the first

private:
    std::vector<PhonePose> poses_;
    int epoch_ = -1;
    int jumps_ = 0;
};

}  // namespace onlooker
