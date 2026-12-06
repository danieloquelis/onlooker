// The C API's handles and argument checks.

#include <cmath>
#include <cstring>

#include "onlooker/onlooker.h"
#include "test.hpp"

namespace {
constexpr double kPi = 3.14159265358979323846;
}

TEST(c_api, null_arguments_are_refused) {
    onlooker_tracker_profile profile;
    CHECK(onlooker_tracker_profile_quest3(nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_tracker_profile_quest3(&profile) == ONLOOKER_OK);
    onlooker_aligner* none = nullptr;
    CHECK(onlooker_aligner_create(&profile, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_aligner_create(nullptr, &none) == ONLOOKER_ERROR_ARGUMENT);   // no default device
    CHECK(onlooker_aligner_update(nullptr, 0) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_aligner_get_state(nullptr, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_head_motion_create(nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_pair_url_parse(nullptr, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_aligner_destroy(nullptr);      // allowed
    onlooker_head_motion_destroy(nullptr);  // allowed
}

TEST(c_api, a_profile_out_of_range_is_refused) {
    onlooker_tracker_profile good;
    onlooker_tracker_profile_quest3(&good);
    CHECK(good.delay_count == 11 && good.delay_start == 4);
    CHECK_NEAR(good.delay_first + good.delay_start * good.delay_step, 0.16, 1e-12);

    onlooker_aligner* a = nullptr;
    onlooker_tracker_profile p = good;
    p.delay_count = ONLOOKER_MAX_DELAYS + 1;
    CHECK(onlooker_aligner_create(&p, &a) == ONLOOKER_ERROR_ARGUMENT && !a);
    p = good;
    p.delay_start = p.delay_count;
    CHECK(onlooker_aligner_create(&p, &a) == ONLOOKER_ERROR_ARGUMENT && !a);
    p = good;
    p.max_tilt = NAN;
    CHECK(onlooker_aligner_create(&p, &a) == ONLOOKER_ERROR_ARGUMENT && !a);
    p = good;
    p.max_width_error = 0;
    CHECK(onlooker_aligner_create(&p, &a) == ONLOOKER_ERROR_ARGUMENT && !a);

    // A tracker that stamps its readings needs no delays to try.
    p = good;
    p.delay_count = 1;
    p.delay_start = 0;
    p.delay_step = 0;
    CHECK(onlooker_aligner_create(&p, &a) == ONLOOKER_OK && a);
    onlooker_aligner_destroy(a);
}

TEST(c_api, aligner_lifecycle) {
    onlooker_aligner* a = nullptr;
    onlooker_tracker_profile profile;
    onlooker_tracker_profile_quest3(&profile);
    CHECK(onlooker_aligner_create(&profile, &a) == ONLOOKER_OK && a);
    onlooker_aligner_state s;
    CHECK(onlooker_aligner_get_state(a, &s) == ONLOOKER_OK);
    CHECK(!s.aligned && !s.locked && s.epoch == -1 && !s.has_lever && !s.clock_known);

    onlooker_event e;
    CHECK(onlooker_aligner_next_event(a, &e) == ONLOOKER_NO_RESULT);

    // A reading with a NaN in it (trackers give them at times) is refused.
    onlooker_qr_reading r{};
    r.has_rotation = 1;
    r.rotation[3] = 1;
    r.width = 0.05f;
    r.centre[0] = NAN;
    CHECK(onlooker_aligner_add_qr(a, &r, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    r.centre[0] = 0;
    r.rotation[3] = 0;   // not a rotation
    CHECK(onlooker_aligner_add_qr(a, &r, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    r.has_rotation = 0;  // ...and not claimed to be one
    CHECK(onlooker_aligner_add_qr(a, &r, nullptr) == ONLOOKER_OK);
    r.has_capture_time = 1;
    r.capture_time = NAN;
    CHECK(onlooker_aligner_add_qr(a, &r, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    r.has_capture_time = 0;
    r.has_rotation = 1;
    r.rotation[3] = 1;

    float not_a_rotation[4] = {0, 0, 0, 0}, sideways[4] = {0, 0, 0, 1};
    CHECK(onlooker_aligner_set_qr_in_camera(a, not_a_rotation) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_aligner_set_qr_in_camera(a, sideways) == ONLOOKER_OK);
    int outcome = -1;
    CHECK(onlooker_aligner_add_qr(a, &r, &outcome) == ONLOOKER_OK);
    CHECK(outcome == ONLOOKER_QR_NO_LEVER);

    // Messages go in decoded.
    const char* info = R"({"t":"info","model":"iPhone16,1","qrMM":50,"lever":[47,-21,8],"intr":[1,1,1,1,4,3],"pt":5})";
    onlooker_message m;
    CHECK(onlooker_message_decode(info, std::strlen(info), &m) == ONLOOKER_OK);
    CHECK(onlooker_aligner_add_message(a, &m, 1.0) == ONLOOKER_OK);
    CHECK(onlooker_aligner_get_state(a, &s) == ONLOOKER_OK && s.has_lever);

    float offset[3] = {1, 2, 3};
    CHECK(onlooker_aligner_force(a, 90, 1, offset, 2.0) == ONLOOKER_OK);
    const char* pose = R"({"t":"pose","pt":5.0,"p":[1,0,0],"q":[0,0,0,1],"s":2,"e":1,"k":1})";
    CHECK(onlooker_message_decode(pose, std::strlen(pose), &m) == ONLOOKER_OK);
    CHECK(onlooker_aligner_add_message(a, &m, 2.0) == ONLOOKER_OK);
    double t = 0;
    float p[3], q[4];
    CHECK(onlooker_aligner_key_pose(a, 0, &t, p, q) == ONLOOKER_OK);
    // A quarter turn anticlockwise seen from above takes (1, 0, 0) to
    // (0, 0, -1); plus the offset.
    CHECK_NEAR(t, 5.0, 0);
    CHECK_NEAR(p[0], 1, 1e-6);
    CHECK_NEAR(p[1], 2, 1e-6);
    CHECK_NEAR(p[2], 2, 1e-6);
    CHECK_NEAR(q[1], std::sin(kPi / 4), 1e-6);
    CHECK(onlooker_aligner_key_pose(a, 5.0, &t, p, q) == ONLOOKER_NO_RESULT);

    onlooker_aligner_destroy(a);
}

TEST(c_api, head_motion) {
    onlooker_head_motion* h = nullptr;
    CHECK(onlooker_head_motion_create(&h) == ONLOOKER_OK);
    float pos[3] = {0, 1.6f, 0}, rot[4] = {0, 0, 0, 1};
    float turn = -1, travel = -1;
    CHECK(onlooker_head_motion_update(h, 0.0, pos, rot, &turn, &travel) == ONLOOKER_OK);
    CHECK(turn == 0 && travel == 0);
    // 1 cm and 1 degree in one 72 Hz frame.
    pos[0] = 0.01f;
    rot[1] = static_cast<float>(std::sin(0.5 * kPi / 180));
    rot[3] = static_cast<float>(std::cos(0.5 * kPi / 180));
    CHECK(onlooker_head_motion_update(h, 1.0 / 72, pos, rot, &turn, &travel) == ONLOOKER_OK);
    CHECK_NEAR(travel, 0.72, 1e-3);
    CHECK_NEAR(turn, 72, 0.1);
    // Still for longer than half a second: forgotten.
    for (int i = 2; i < 72; i++) onlooker_head_motion_update(h, i / 72.0, pos, rot, &turn, &travel);
    CHECK(turn == 0 && travel == 0);
    onlooker_head_motion_destroy(h);
}
