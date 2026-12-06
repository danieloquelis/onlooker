// The C API's handles and argument checks.

#include <cmath>
#include <cstring>

#include "onlooker/onlooker.h"
#include "test.hpp"

namespace {
constexpr double kPi = 3.14159265358979323846;
}

TEST(c_api, null_arguments_are_refused) {
    CHECK(onlooker_aligner_create(nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_aligner_update(nullptr, 0) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_aligner_get_state(nullptr, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_head_motion_create(nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_pair_url_parse(nullptr, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_aligner_destroy(nullptr);      // allowed
    onlooker_head_motion_destroy(nullptr);  // allowed
}

TEST(c_api, aligner_lifecycle) {
    onlooker_aligner* a = nullptr;
    CHECK(onlooker_aligner_create(&a) == ONLOOKER_OK && a);
    onlooker_aligner_state s;
    CHECK(onlooker_aligner_get_state(a, &s) == ONLOOKER_OK);
    CHECK(!s.aligned && !s.locked && s.epoch == -1 && !s.has_lever && !s.clock_known);

    onlooker_event e;
    CHECK(onlooker_aligner_next_event(a, &e) == ONLOOKER_NO_RESULT);

    // A reading with a NaN in it (MR Utility Kit gives them at times) is refused.
    onlooker_qr_reading r{};
    r.rotation[3] = 1;
    r.width = 0.05f;
    r.centre[0] = NAN;
    CHECK(onlooker_aligner_add_qr(a, &r, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    r.centre[0] = 0;
    r.rotation[3] = 0;   // not a rotation
    CHECK(onlooker_aligner_add_qr(a, &r, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    r.rotation[3] = 1;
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
    // turn(90 degrees) takes (1, 0, 0) to (0, 0, -1); plus the offset.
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
