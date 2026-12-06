#include "pose_history.hpp"

#include "tuning.hpp"

namespace onlooker {

void PoseHistory::add(const PhonePose& pose) {
    if (pose.epoch != epoch_) {
        if (epoch_ >= 0) jumps_++;
        epoch_ = pose.epoch;
        poses_.clear();
    }
    poses_.push_back(pose);
    poses_.back().rotation = normalised(pose.rotation);   // sent rounded to six decimals
    if (static_cast<int>(poses_.size()) > tuning::kPosesKept)
        poses_.erase(poses_.begin(), poses_.begin() + tuning::kPosesDropped);
}

bool PoseHistory::at(double t, Vec3& position, Quat& rotation) const {
    // Newest first. Poses can come in bursts and, over UDP, out of order; the
    // first neighbouring pair that brackets t is the one used.
    for (size_t i = poses_.size(); i-- > 1;) {
        const PhonePose& a = poses_[i - 1];
        const PhonePose& b = poses_[i];
        if (a.time > t || b.time < t) continue;
        if (!a.tracking || !b.tracking || a.epoch != b.epoch || b.time - a.time > tuning::kMaxPoseGap)
            return false;
        double f = b.time > a.time ? (t - a.time) / (b.time - a.time) : 0.0;
        position = lerp(a.position, b.position, f);
        rotation = slerp(a.rotation, b.rotation, f);
        return true;
    }
    return false;
}

bool PoseHistory::speed(double t, double& metres_per_second) const {
    Vec3 before, after;
    Quat unused;
    if (!at(t - tuning::kSpeedHalfWindow, before, unused) || !at(t + tuning::kSpeedHalfWindow, after, unused))
        return false;
    metres_per_second = length(after - before) / (2 * tuning::kSpeedHalfWindow);
    return true;
}

bool PoseHistory::newest_key(double after, PhonePose& pose) const {
    for (size_t i = poses_.size(); i-- > 0;) {
        const PhonePose& p = poses_[i];
        if (p.time <= after) return false;
        if (!p.key || !p.tracking) continue;
        pose = p;
        return true;
    }
    return false;
}

}  // namespace onlooker
