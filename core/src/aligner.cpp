#include "aligner.hpp"

#include <algorithm>
#include <cmath>

namespace onlooker {

using namespace tuning;

Aligner::Aligner(const TrackerProfile& profile) : profile_(profile), delay_index_(profile.delay_start) {
    state_.delay = profile_.delay(delay_index_);
}

bool Aligner::everywhere(const Reading& reading) const {
    for (int i = 0; i < profile_.delay_count; i++)
        if (!reading.ok[i]) return false;
    return true;
}

void Aligner::set_lever(Vec3 lever) {
    lever_ = lever;
    have_lever_ = true;
}

QrOutcome Aligner::add_qr(const QrReading& r) {
    state_.last_qr = r.time;
    if (std::fabs(r.width * 1000 - qr_mm_) / qr_mm_ > profile_.max_width_error) return QrOutcome::WrongSize;
    if (r.head_turn > profile_.max_head_turn || r.head_travel > profile_.max_head_travel) {
        state_.last_head_reject = r.time;
        return QrOutcome::HeadMoving;
    }
    if (!have_lever_) return QrOutcome::NoLever;
    QrReading q = r;
    // A logged or transmitted rotation is rounded and not quite of unit length;
    // rotating by it would skew the result slightly.
    q.rotation = normalised(q.rotation);
    pending_.push_back(q);
    return QrOutcome::Queued;
}

void Aligner::update(double now) {
    bool fresh = match(now);
    if (fresh || now - last_solve_ >= kSolveInterval) {
        last_solve_ = now;
        solve(now);
    }
}

bool Aligner::match(double now) {
    bool fresh = false;
    while (!pending_.empty() && now - pending_.front().time >= kMatchWait) {
        QrReading q = pending_.front();
        pending_.pop_front();

        Reading reading;
        reading.time = q.time;
        reading.headset = q.centre;
        reading.has_qr = q.has_rotation;
        reading.qr = q.rotation;
        for (int i = 0; i < profile_.delay_count; i++) {
            // The clock offset known now, not a later, better one.
            double headset_time = q.has_capture_time ? q.capture_time : q.time - profile_.delay(i);
            double seen = headset_time + clock_.offset();
            Vec3 position;
            Quat rotation;
            if (!poses_.at(seen, position, rotation)) continue;
            reading.ok[i] = true;
            reading.phone[i] = position + rotation * lever_;
            reading.rotation[i] = rotation;
            double speed;
            reading.speed[i] = poses_.speed(seen, speed) ? speed : HUGE_VAL;
        }
        int d = delay_index_;
        bool usable = reading.ok[d] && reading.speed[d] <= kMaxPhoneSpeed;
        if (reading.ok[d] && !usable) state_.last_speed_reject = now;
        reading.epoch = poses_.epoch();

        if (state_.locked) {
            if (usable) check(reading.phone[d], reading.headset, reading.time);
            continue;
        }
        if (static_cast<int>(readings_.size()) >= kReadingsKept) readings_.erase(readings_.begin());
        readings_.push_back(reading);
        fresh = true;
        if (usable) check_point({reading.phone[d], reading.headset}, reading.time, now);
    }
    return fresh;
}

// A reading after pairing: how far is it from where the alignment says the
// phone's screen is? The first after a while without the QR is the honest
// measure of the alignment.
void Aligner::check(Vec3 phone, Vec3 headset, double time) {
    Vec3 predicted = state_.alignment.apply(phone);
    double error = length(predicted - headset);
    state_.check_distance = length(headset - state_.pairing_centre);
    state_.check_count++;
    state_.last_check_error = error;
    bool arrival = time - last_check_ > kArrivalGap;
    last_check_ = time;
    if (arrival) {
        state_.arrival_error = error;
        checks_.clear();
    }
    checks_.push_back(error);
    while (static_cast<int>(checks_.size()) > kChecksKept) checks_.pop_front();

    // Right after pairing the QR is still on the phone for a moment. Later,
    // several readings in a row mean it is being shown on purpose.
    if (time - lock_time_ > kRepairQuiet) {
        if (time - last_repair_reading_ > kArrivalGap) repair_count_ = 0;
        last_repair_reading_ = time;
        if (++repair_count_ >= kRepairReadings) pair_again_ = true;
    }

    AlignerEvent e;
    e.kind = AlignerEvent::Kind::Check;
    e.time = time;
    e.check_error = error;
    e.distance = state_.check_distance;
    e.arrival = arrival;
    e.seen = headset;
    e.predicted = predicted;
    events_.push_back(e);
}

// While pairing (again): several readings in a row that disagree with the
// alignment mean the phone's coordinates moved. Start again from those
// readings and refit the offset alone, keeping the heading.
void Aligner::check_point(const Point& point, double time, double now) {
    if (!state_.aligned) return;
    double miss = length(state_.alignment.apply(point.phone) - point.headset);
    if (miss <= kMissLimit) {
        miss_streak_ = 0;
        return;
    }
    if (miss_streak_++ == 0) miss_since_ = time;
    if (miss_streak_ < kMissStreak) return;

    double since = miss_since_;
    readings_.erase(std::remove_if(readings_.begin(), readings_.end(),
                                   [since](const Reading& r) { return r.time < since; }),
                    readings_.end());
    build_points(now);
    miss_streak_ = 0;
    state_.provisional = true;
    offset_only(now);
}

void Aligner::offset_only(double now) {
    if (points_.empty()) return;
    state_.alignment.offset = mean_offset(points_, state_.alignment.heading, state_.alignment.scale);
    state_.used = static_cast<int>(points_.size());
    AlignerEvent e;
    e.kind = AlignerEvent::Kind::Fit;
    e.time = now;
    e.points = e.used = state_.used;
    e.alignment = state_.alignment;
    e.offset_only = true;
    e.delay = profile_.delay(delay_index_);
    e.epoch = poses_.epoch();
    events_.push_back(e);
}

void Aligner::unlock(double now) {
    pair_again_ = false;
    state_.locked = false;
    repair_count_ = 0;
    readings_.clear();
    points_.clear();
    turns_.clear();
    state_.doubt = 99;
    state_.used = 0;
    state_.span = 0;
    miss_streak_ = 0;
    AlignerEvent e;
    e.kind = AlignerEvent::Kind::Repair;
    e.time = now;
    events_.push_back(e);
}

void Aligner::lock(double now) {
    state_.locked = true;
    aligned_world_ = world_;
    forced_ = false;
    lock_time_ = now;
    state_.pairings++;
    Vec3 centre;
    for (const Point& p : points_) centre += p.headset;
    state_.pairing_centre = centre / static_cast<double>(std::max<size_t>(1, points_.size()));

    AlignerEvent e;
    e.kind = AlignerEvent::Kind::Lock;
    e.time = now;
    e.points = static_cast<int>(points_.size());
    e.used = state_.used;
    e.alignment = state_.alignment;
    e.error = state_.error;
    e.span = state_.span;
    e.doubt = state_.doubt;
    e.from = state_.from;
    e.delay = profile_.delay(delay_index_);
    e.epoch = poses_.epoch();
    e.centre = state_.pairing_centre;
    events_.push_back(e);
}

void Aligner::restart_phone() {
    poses_ = PoseHistory();
    clock_ = ClockSync();
    // Their phone poses are on the old clock.
    pending_.clear();
    readings_.clear();
    points_.clear();
    turns_.clear();
}

void Aligner::set_world(const std::string& world) {
    world_ = world;
    // A made-up alignment (force) is for whatever world the phone is in:
    // it was fitted to none, so a new world cannot make it wrong.
    if (forced_) {
        aligned_world_ = world;
        return;
    }
    if (world.empty() || aligned_world_.empty() || world == aligned_world_ || !state_.aligned) return;
    // Another world: the alignment does not fit it. Wait for a scan, as at
    // the first pairing; the count of pairings stays.
    int pairings = state_.pairings;
    state_ = AlignerState();
    state_.pairings = pairings;
    aligned_world_.clear();
    pair_again_ = false;
    repair_count_ = 0;
    pending_.clear();
    readings_.clear();
    points_.clear();
    turns_.clear();
    checks_.clear();
    miss_streak_ = 0;
}

void Aligner::restore(const Alignment& alignment, Vec3 centre, const std::string& world, double now) {
    force(alignment, now);
    state_.pairing_centre = centre;
    aligned_world_ = world;
    forced_ = false;   // fitted in that world, and in no other
}

void Aligner::force(const Alignment& alignment, double now) {
    state_.alignment = alignment;
    state_.aligned = true;
    state_.locked = true;
    aligned_world_ = world_;
    forced_ = true;
    state_.provisional = false;
    state_.pairings = std::max(state_.pairings, 1);
    lock_time_ = now;
}

// Only readings taken while the phone moved can tell delays apart, so nothing
// changes until they do. Readings with a capture time are the same at every
// delay and change nothing either.
void Aligner::choose_delay(double now) {
    double best = HUGE_VAL, worst = 0;
    int best_index = delay_index_;
    std::vector<Point> all;
    for (int i = 0; i < profile_.delay_count; i++) {
        all.clear();
        for (const Reading& r : readings_)
            if (everywhere(r) && r.epoch == poses_.epoch() && now - r.time <= kPairWindow)
                all.push_back({r.phone[i], r.headset});
        PositionFit fit;
        if (static_cast<int>(all.size()) < kDelayMinReadings || !fit_once(all, state_.alignment.scale, fit)) return;
        if (fit.error < best) {
            best = fit.error;
            best_index = i;
        }
        worst = std::max(worst, fit.error);
    }
    if (worst - best > kDelayMinGain) {
        delay_index_ = best_index;
        state_.delay = profile_.delay(delay_index_);
    }
}

void Aligner::build_points(double now) {
    points_.clear();
    turns_.clear();
    first_point_ = HUGE_VAL;
    last_point_ = 0;
    double recent_speed = 0;
    int d = delay_index_;
    for (const Reading& r : readings_) {
        if (r.epoch != poses_.epoch() || now - r.time > kPairWindow || !r.ok[d] || r.speed[d] > kMaxPhoneSpeed)
            continue;
        points_.push_back({r.phone[d], r.headset});
        first_point_ = std::min(first_point_, r.time);
        last_point_ = std::max(last_point_, r.time);
        if (now - r.time <= kStillTime) recent_speed = std::max(recent_speed, r.speed[d]);
        double h;
        if (r.has_qr && reading_heading(r.qr, r.rotation[d], code_in_camera_, profile_.max_tilt, h))
            turns_.push_back(h);
    }
    state_.points = static_cast<int>(points_.size());
    state_.points_seconds = points_.empty() ? 0 : last_point_ - first_point_;
    state_.recent_speed = recent_speed;
}

void Aligner::solve(double now) {
    if (pair_again_) unlock(now);
    if (state_.locked) return;
    choose_delay(now);
    build_points(now);
    if (static_cast<int>(points_.size()) < kQuickPoints) {
        state_.span = 0;
        state_.doubt = 99;
        return;
    }

    AlignerEvent e;   // the details of this fit
    e.points = static_cast<int>(points_.size());

    PositionFit fit;
    int used = 0;
    e.have_positions = fit_positions(points_, state_.alignment.scale, fit, used);
    e.position_heading = fit.alignment.heading * kDegrees;
    e.position_doubt = e.have_positions ? std::max(fit.error, kErrorFloor) / fit.span * kDegrees : 99;

    e.orientation_count = static_cast<int>(turns_.size());
    bool have_turns = e.orientation_count >= kQuickPoints;
    if (have_turns) {
        middle_angle(turns_, e.orientation_heading, e.orientation_scatter);
        have_turns = e.orientation_scatter <= profile_.max_scatter;
    }

    Alignment a = fit.alignment;
    double error = fit.error, doubt;
    HeadingFrom from;
    if (e.have_positions && (e.position_doubt <= profile_.orientation_doubt || !have_turns)) {
        from = HeadingFrom::Positions;
        doubt = e.position_doubt;
    } else if (have_turns) {
        from = HeadingFrom::Orientation;
        a.heading = e.orientation_heading * kRadians;
        a.scale = state_.alignment.scale;
        doubt = profile_.orientation_doubt;
        offset_for(points_, a.heading, a.scale, a.offset, error, used);
    } else {
        state_.span = fit.span;
        state_.doubt = 99;
        if (state_.provisional) offset_only(now);
        return;
    }

    state_.alignment = a;
    state_.error = error;
    state_.span = fit.span;
    state_.used = used;
    state_.doubt = doubt;
    state_.from = from;
    state_.aligned = true;
    state_.provisional = false;

    e.kind = AlignerEvent::Kind::Fit;
    e.time = now;
    e.used = used;
    e.alignment = a;
    e.error = error;
    e.span = fit.span;
    e.doubt = doubt;
    e.from = from;
    e.delay = profile_.delay(delay_index_);
    e.epoch = poses_.epoch();
    events_.push_back(e);

    // A sure heading ends pairing at once. Otherwise it ends when the phone
    // is held still.
    bool enough = used >= kQuickPoints && last_point_ - first_point_ >= kQuickSeconds;
    bool still = state_.recent_speed <= kStillSpeed && now - state_.last_speed_reject > kStillTime &&
                 now - last_point_ < kStillTime;
    if (enough && (doubt <= kLockDoubt || still)) lock(now);
}

bool Aligner::next_event(AlignerEvent& event) {
    if (events_.empty()) return false;
    event = events_.front();
    events_.pop_front();
    return true;
}

bool Aligner::picture(double content_time, double frame_period, double after, double least_gap,
                      Picture& out) const {
    if (!state_.aligned || !(frame_period > 0)) return false;
    double newest_key, period;
    if (!poses_.key_rhythm(newest_key, period)) return false;
    PhonePose pose;
    if (!poses_.newest(pose) || content_time - pose.time > kMaxPoseAge) return false;

    // The key image nearest this frame's moment, counted on from the newest
    // key pose: the image itself is mostly still to come.
    double key = newest_key + std::round((content_time - newest_key) / period) * period;
    // Not yet: the next frame will be nearer to it.
    if (content_time < key - frame_period / 2) return false;
    // Drawn already, or too soon after the last.
    if (after > 0 && key - after < std::max(period, least_gap) - period / 2) return false;

    out.key_time = key;
    out.pose_time = pose.time;
    out.position = state_.alignment.apply(pose.position);
    out.rotation = state_.alignment.apply(pose.rotation);
    return true;
}

}  // namespace onlooker
