// The C API over the head motion tracker and the aligner.

#include <cmath>
#include <new>

#include "aligner.hpp"
#include "head_motion.hpp"
#include "onlooker/onlooker.h"

struct onlooker_head_motion {
    onlooker::HeadMotion motion;
};

struct onlooker_aligner {
    onlooker::Aligner aligner;
};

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

onlooker_status onlooker_aligner_create(onlooker_aligner** out) {
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = new (std::nothrow) onlooker_aligner();
    return *out ? ONLOOKER_OK : ONLOOKER_ERROR_INTERNAL;
}

void onlooker_aligner_destroy(onlooker_aligner* a) { delete a; }

onlooker_status onlooker_aligner_set_qr_size(onlooker_aligner* a, float size_mm) {
    if (!a || !(size_mm > 0)) return ONLOOKER_ERROR_ARGUMENT;
    a->aligner.set_qr_size(size_mm);
    return ONLOOKER_OK;
}

onlooker_status onlooker_aligner_add_message(onlooker_aligner* a, const onlooker_message* m, double arrival) {
    if (!a || !m) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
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
        q.rotation = quat(r->rotation);
        q.width = r->width;
        q.head_turn = r->head_turn;
        q.head_travel = r->head_travel;
        // A reading with no usable numbers (MR Utility Kit gives NaN at times) is dropped.
        if (!usable3(r->centre) || !usable(r->rotation) || !std::isfinite(r->width) || !std::isfinite(r->time))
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

onlooker_status onlooker_aligner_key_pose(const onlooker_aligner* a, double after, double* time, float position[3],
                                          float rotation[4]) {
    if (!a || !time || !position || !rotation) return ONLOOKER_ERROR_ARGUMENT;
    double t;
    Vec3 p;
    Quat q;
    if (!a->aligner.key_pose(after, t, p, q)) return ONLOOKER_NO_RESULT;
    *time = t;
    put(position, p);
    put(rotation, q);
    return ONLOOKER_OK;
}

}  // extern "C"
