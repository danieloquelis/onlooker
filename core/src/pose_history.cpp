#include "pose_history.hpp"

#include <algorithm>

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

bool PoseHistory::newest(PhonePose& pose) const {
    // Out of order means a few places at most: the last few are enough.
    const PhonePose* best = nullptr;
    size_t seen = 0;
    for (size_t i = poses_.size(); i-- > 0 && seen < static_cast<size_t>(tuning::kNewestWindow); seen++)
        if (!best || poses_[i].time > best->time) best = &poses_[i];
    if (!best || !best->tracking) return false;
    pose = *best;
    return true;
}

bool PoseHistory::key_rhythm(double& newest_key, double& period) const {
    double times[tuning::kKeysWatched];
    int n = 0;
    for (size_t i = poses_.size(); i-- > 0 && n < tuning::kKeysWatched;)
        if (poses_[i].key) times[n++] = poses_[i].time;
    if (n < 2) return false;
    std::sort(times, times + n);
    // The usual step is the middle one: a skipped key image makes one step
    // twice as long and leaves the middle alone. The period is then the
    // whole span shared out over the steps it holds, which evens out times
    // that are not quite regular.
    double steps[tuning::kKeysWatched];
    for (int i = 1; i < n; i++) steps[i - 1] = times[i] - times[i - 1];
    std::sort(steps, steps + n - 1);
    double usual = steps[(n - 1) / 2];
    if (usual < tuning::kMinKeyPeriod || usual > tuning::kMaxKeyPeriod) return false;
    double span = times[n - 1] - times[0];
    newest_key = times[n - 1];
    period = span / std::round(span / usual);
    return true;
}

}  // namespace onlooker
