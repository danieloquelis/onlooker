// The C API over the head motion tracker and the aligner.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#include <string>

#include "aligner.hpp"
#include "head_motion.hpp"
#include "picture.hpp"
#include "onlooker/onlooker.h"

struct onlooker_head_motion {
    onlooker::HeadMotion motion;
};

struct onlooker_aligner {
    explicit onlooker_aligner(const onlooker::TrackerProfile& profile) : aligner(profile) {}
    onlooker::Aligner aligner;
    int phone_session = 0;   // of the newest message (onlooker_message.session)
};

static_assert(ONLOOKER_MAX_DELAYS == onlooker::tuning::kMaxDelays, "the header and tuning.hpp must agree");

namespace {

using onlooker::Quat;
using onlooker::Vec3;

Vec3 vec(const float v[3]) { return {v[0], v[1], v[2]}; }
Quat quat(const float q[4]) { return {q[0], q[1], q[2], q[3]}; }

// A rotation must be finite and not zero; it is normalised inside.
bool usable(const float q[4]) {
    double n = 0;
    for (int i = 0; i < 4; i++) {
        if (!std::isfinite(q[i])) return false;
        n += double(q[i]) * q[i];
    }
    return n > 1e-12;
}

bool usable3(const float v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

void put(float out[3], Vec3 v) {
    out[0] = static_cast<float>(v.x);
    out[1] = static_cast<float>(v.y);
    out[2] = static_cast<float>(v.z);
}

void put(float out[4], Quat q) {
    out[0] = static_cast<float>(q.x);
    out[1] = static_cast<float>(q.y);
    out[2] = static_cast<float>(q.z);
    out[3] = static_cast<float>(q.w);
}

template <typename F>
onlooker_status guarded(F&& f) {
    try {
        return f();
    } catch (...) {
        return ONLOOKER_ERROR_INTERNAL;
    }
}

}  // namespace

extern "C" {

/* --------------------------------------------------------- head motion */

onlooker_status onlooker_head_motion_create(onlooker_head_motion** out) {
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = new (std::nothrow) onlooker_head_motion();
    return *out ? ONLOOKER_OK : ONLOOKER_ERROR_INTERNAL;
}

void onlooker_head_motion_destroy(onlooker_head_motion* motion) { delete motion; }

onlooker_status onlooker_head_motion_update(onlooker_head_motion* m, double time, const float position[3],
                                            const float rotation[4], float* turn_speed, float* travel_speed) {
    if (!m || !position || !rotation || !usable3(position) || !usable(rotation)) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        m->motion.update(time, vec(position), quat(rotation));
        if (turn_speed) *turn_speed = static_cast<float>(m->motion.turn_speed());
        if (travel_speed) *travel_speed = static_cast<float>(m->motion.travel_speed());
        return ONLOOKER_OK;
    });
}

/* ------------------------------------------------- pairing and alignment */

onlooker_status onlooker_tracker_profile_quest3(onlooker_tracker_profile* out) {
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    const onlooker::TrackerProfile p = onlooker::quest3_profile();
    *out = onlooker_tracker_profile{};
    out->max_width_error = p.max_width_error;
    out->max_head_turn = p.max_head_turn;
    out->max_head_travel = p.max_head_travel;
    out->delay_first = p.delay_first;
    out->delay_step = p.delay_step;
    out->delay_count = p.delay_count;
    out->delay_start = p.delay_start;
    out->max_tilt = p.max_tilt;
    out->max_scatter = p.max_scatter;
    out->orientation_doubt = p.orientation_doubt;
    return ONLOOKER_OK;
}

onlooker_status onlooker_aligner_create(const onlooker_tracker_profile* profile, onlooker_aligner** out) {
    if (!profile || !out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    onlooker::TrackerProfile p;
    p.max_width_error = profile->max_width_error;
    p.max_head_turn = profile->max_head_turn;
    p.max_head_travel = profile->max_head_travel;
    p.delay_first = profile->delay_first;
    p.delay_step = profile->delay_step;
    p.delay_count = profile->delay_count;
    p.delay_start = profile->delay_start;
    p.max_tilt = profile->max_tilt;
    p.max_scatter = profile->max_scatter;
    p.orientation_doubt = profile->orientation_doubt;
    if (!p.valid()) return ONLOOKER_ERROR_ARGUMENT;   // a NaN fails every comparison in valid()
    *out = new (std::nothrow) onlooker_aligner(p);
    return *out ? ONLOOKER_OK : ONLOOKER_ERROR_INTERNAL;
}

void onlooker_aligner_destroy(onlooker_aligner* a) { delete a; }

onlooker_status onlooker_aligner_set_qr_size(onlooker_aligner* a, float size_mm) {
    if (!a || !(size_mm > 0)) return ONLOOKER_ERROR_ARGUMENT;
    a->aligner.set_qr_size(size_mm);
    return ONLOOKER_OK;
}

onlooker_status onlooker_aligner_set_qr_in_camera(onlooker_aligner* a, const float rotation[4]) {
    if (!a || !rotation || !usable(rotation)) return ONLOOKER_ERROR_ARGUMENT;
    a->aligner.set_code_in_camera(quat(rotation));
    return ONLOOKER_OK;
}

onlooker_status onlooker_aligner_add_message(onlooker_aligner* a, const onlooker_message* m, double arrival) {
    if (!a || !m) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        // The phone's app started again: a new clock and new poses.
        if (m->session > 0 && m->session != a->phone_session) {
            if (a->phone_session > 0) a->aligner.restart_phone();
            a->phone_session = m->session;
        }
        switch (m->type) {
            case ONLOOKER_MESSAGE_POSE: {
                if (!usable(m->rotation) || !usable3(m->position) || !std::isfinite(m->pt))
                    return ONLOOKER_ERROR_ARGUMENT;
                onlooker::PhonePose p;
                p.time = m->pt;
                p.position = vec(m->position);
                p.rotation = quat(m->rotation);
                p.tracking = m->state == 2;
                p.epoch = m->epoch;
                p.key = m->key == 1;
                a->aligner.add_pose(p);
                return ONLOOKER_OK;
            }
            case ONLOOKER_MESSAGE_PONG:
                a->aligner.add_pong(m->ts, m->pt, arrival);
                return ONLOOKER_OK;
            case ONLOOKER_MESSAGE_INFO:
                // The first info with both the lever and the lens counts.
                if (m->has_lever && m->has_intr && !a->aligner.has_lever()) a->aligner.set_lever(vec(m->lever));
                a->aligner.set_world(std::string(m->world, strnlen(m->world, sizeof m->world)));
                return ONLOOKER_OK;
            default:
                return ONLOOKER_NO_RESULT;
        }
    });
}

onlooker_status onlooker_aligner_add_qr(onlooker_aligner* a, const onlooker_qr_reading* r, int* outcome) {
    if (!a || !r) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::QrReading q;
        q.time = r->time;
        q.centre = vec(r->centre);
        q.width = r->width;
        q.head_turn = r->head_turn;
        q.head_travel = r->head_travel;
        q.has_rotation = r->has_rotation != 0;
        if (q.has_rotation) q.rotation = quat(r->rotation);
        q.has_capture_time = r->has_capture_time != 0;
        if (q.has_capture_time) q.capture_time = r->capture_time;
        // A reading with no usable numbers is refused (trackers give NaN at times).
        if (!usable3(r->centre) || !std::isfinite(r->width) || !std::isfinite(r->time) ||
            (q.has_rotation && !usable(r->rotation)) || (q.has_capture_time && !std::isfinite(r->capture_time)))
            return ONLOOKER_ERROR_ARGUMENT;
        auto result = a->aligner.add_qr(q);
        if (outcome) *outcome = static_cast<int>(result);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_update(onlooker_aligner* a, double now) {
    if (!a) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        a->aligner.update(now);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_match(onlooker_aligner* a, double now) {
    if (!a) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        a->aligner.match(now);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_solve(onlooker_aligner* a, double now) {
    if (!a) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        a->aligner.solve(now);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_force(onlooker_aligner* a, float heading_degrees, float scale, const float offset[3],
                                       double now) {
    if (!a || !offset || !(scale > 0)) return ONLOOKER_ERROR_ARGUMENT;
    onlooker::Alignment al;
    al.heading = heading_degrees * onlooker::kRadians;
    al.scale = scale;
    al.offset = vec(offset);
    a->aligner.force(al, now);
    return ONLOOKER_OK;
}

onlooker_status onlooker_aligner_get_record(const onlooker_aligner* a, const onlooker_pair_info* pair,
                                            onlooker_pairing_record* out) {
    if (!a || !pair || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        const onlooker::AlignerState& s = a->aligner.state();
        const std::string& world = a->aligner.aligned_world();
        if (!s.locked || world.empty()) return ONLOOKER_NO_RESULT;
        *out = onlooker_pairing_record{};
        out->pair = *pair;
        std::memcpy(out->world, world.c_str(), std::min(world.size(), sizeof out->world - 1));
        out->heading_degrees = static_cast<float>(s.alignment.heading * onlooker::kDegrees);
        out->scale = static_cast<float>(s.alignment.scale);
        put(out->offset, s.alignment.offset);
        put(out->centre, s.pairing_centre);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_get_world(const onlooker_aligner* a, char* out, size_t capacity) {
    if (!a || !out || capacity == 0) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        const std::string& world = a->aligner.aligned_world();
        out[0] = 0;
        if (world.size() + 1 > capacity) return ONLOOKER_ERROR_BUFFER;
        std::memcpy(out, world.c_str(), world.size() + 1);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_restore(onlooker_aligner* a, const onlooker_pairing_record* r, double now) {
    if (!a || !r || !(r->scale > 0) || !std::isfinite(now) || !memchr(r->world, 0, sizeof r->world) || !r->world[0])
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::Alignment al;
        al.heading = r->heading_degrees * onlooker::kRadians;
        al.scale = r->scale;
        al.offset = vec(r->offset);
        a->aligner.restore(al, vec(r->centre), r->world, now);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_next_event(onlooker_aligner* a, onlooker_event* out) {
    if (!a || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::AlignerEvent e;
        if (!a->aligner.next_event(e)) return ONLOOKER_NO_RESULT;
        *out = onlooker_event{};
        out->kind = static_cast<int>(e.kind);
        out->time = e.time;
        out->points = e.points;
        out->used = e.used;
        out->heading_degrees = static_cast<float>(e.alignment.heading * onlooker::kDegrees);
        out->scale = static_cast<float>(e.alignment.scale);
        put(out->offset, e.alignment.offset);
        out->error = static_cast<float>(e.error);
        out->span = static_cast<float>(e.span);
        out->doubt = static_cast<float>(e.doubt);
        out->from = static_cast<int>(e.from);
        out->delay = static_cast<float>(e.delay);
        out->epoch = e.epoch;
        out->offset_only = e.offset_only ? 1 : 0;
        put(out->centre, e.centre);
        out->check_error = static_cast<float>(e.check_error);
        out->distance = static_cast<float>(e.distance);
        out->arrival = e.arrival ? 1 : 0;
        put(out->seen, e.seen);
        put(out->predicted, e.predicted);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_aligner_get_state(const onlooker_aligner* a, onlooker_aligner_state* out) {
    if (!a || !out) return ONLOOKER_ERROR_ARGUMENT;
    const onlooker::AlignerState& s = a->aligner.state();
    *out = onlooker_aligner_state{};
    out->aligned = s.aligned;
    out->locked = s.locked;
    out->provisional = s.provisional;
    out->pairings = s.pairings;
    out->heading_degrees = static_cast<float>(s.alignment.heading * onlooker::kDegrees);
    out->scale = static_cast<float>(s.alignment.scale);
    put(out->offset, s.alignment.offset);
    out->error = static_cast<float>(s.error);
    out->span = static_cast<float>(s.span);
    out->doubt = static_cast<float>(s.doubt);
    out->used = s.used;
    out->from = static_cast<int>(s.from);
    out->delay = static_cast<float>(s.delay);
    out->has_lever = a->aligner.has_lever();
    out->epoch = a->aligner.poses().epoch();
    out->jumps = a->aligner.poses().jumps();
    out->clock_known = a->aligner.clock().known();
    out->clock_offset = a->aligner.clock().offset();
    out->round_trip = a->aligner.clock().round_trip();
    out->points = s.points;
    out->points_seconds = static_cast<float>(s.points_seconds);
    out->recent_speed = static_cast<float>(s.recent_speed);
    out->last_head_reject = s.last_head_reject;
    out->last_speed_reject = s.last_speed_reject;
    out->last_qr = s.last_qr;
    out->check_count = s.check_count;
    out->last_check_error = static_cast<float>(s.last_check_error);
    out->arrival_error = static_cast<float>(s.arrival_error);
    out->check_distance = static_cast<float>(s.check_distance);
    put(out->pairing_centre, s.pairing_centre);
    return ONLOOKER_OK;
}

onlooker_status onlooker_aligner_picture(const onlooker_aligner* a, double content_time, double frame_period,
                                         double after, double least_gap, onlooker_picture* out) {
    if (!a || !out || !std::isfinite(content_time) || !std::isfinite(frame_period) || frame_period <= 0 ||
        !std::isfinite(after) || !std::isfinite(least_gap) || least_gap < 0)
        return ONLOOKER_ERROR_ARGUMENT;
    onlooker::Aligner::Picture p;
    if (!a->aligner.picture(content_time, frame_period, after, least_gap, p)) return ONLOOKER_NO_RESULT;
    out->key_time = p.key_time;
    out->pose_time = p.pose_time;
    put(out->position, p.position);
    put(out->rotation, p.rotation);
    return ONLOOKER_OK;
}

onlooker_status onlooker_picture_correction(const float intr[6], const float drawn[4], const float image[4],
                                            float out[9]) {
    if (!intr || !drawn || !image || !out || !usable(drawn) || !usable(image)) return ONLOOKER_ERROR_ARGUMENT;
    for (int i = 0; i < 6; i++)
        if (!std::isfinite(intr[i])) return ONLOOKER_ERROR_ARGUMENT;
    if (intr[0] <= 0 || intr[1] <= 0) return ONLOOKER_ERROR_ARGUMENT;
    double m[9];
    if (!onlooker::picture_correction(intr[0], intr[1], intr[2], intr[3], onlooker::normalised(quat(drawn)),
                                      onlooker::normalised(quat(image)), m))
        return ONLOOKER_ERROR_ARGUMENT;
    for (int i = 0; i < 9; i++) out[i] = static_cast<float>(m[i]);
    return ONLOOKER_OK;
}

}  // extern "C"
