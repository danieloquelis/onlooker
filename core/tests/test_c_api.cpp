// The C API's handles and argument checks.

#include <cmath>
#include <cstring>
#include <string>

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

TEST(c_api, the_version_is_a_release_number) {
    const char* v = onlooker_version();
    CHECK(v != nullptr && v[0] >= '0' && v[0] <= '9' && std::strchr(v, '.') != nullptr);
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
    onlooker_picture picture;
    // One key pose is no rhythm yet.
    CHECK(onlooker_aligner_picture(a, 5.0, 1.0 / 72, 0, 0, &picture) == ONLOOKER_NO_RESULT);
    const char* next = R"({"t":"pose","pt":5.03333,"p":[1,0,0],"q":[0,0,0,1],"s":2,"e":1,"k":1})";
    CHECK(onlooker_message_decode(next, std::strlen(next), &m) == ONLOOKER_OK);
    CHECK(onlooker_aligner_add_message(a, &m, 2.03) == ONLOOKER_OK);
    // A frame whose content stands for 5.1: the key image nearest is two on
    // from the newest key pose, and the pose is the newest.
    CHECK(onlooker_aligner_picture(a, 5.1, 1.0 / 72, 0, 0, &picture) == ONLOOKER_OK);
    CHECK_NEAR(picture.key_time, 5.03333 + 2 * 0.03333, 1e-9);
    CHECK_NEAR(picture.pose_time, 5.03333, 0);
    // A quarter turn anticlockwise seen from above takes (1, 0, 0) to
    // (0, 0, -1); plus the offset.
    CHECK_NEAR(picture.position[0], 1, 1e-6);
    CHECK_NEAR(picture.position[1], 2, 1e-6);
    CHECK_NEAR(picture.position[2], 2, 1e-6);
    CHECK_NEAR(picture.rotation[1], std::sin(kPi / 4), 1e-6);
    // The same key image is not drawn twice.
    CHECK(onlooker_aligner_picture(a, 5.1, 1.0 / 72, picture.key_time, 0, &picture) == ONLOOKER_NO_RESULT);
    CHECK(onlooker_aligner_picture(a, 5.1, 0, 0, 0, &picture) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_aligner_picture(a, 5.1, 1.0 / 72, 0, 0, nullptr) == ONLOOKER_ERROR_ARGUMENT);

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

// This file sees the C API only, so the checking maths is written out here.
// v rotated by the inverse of the unit quaternion q (x, y, z, w).
static void unrotate(const double q[4], const double v[3], double out[3]) {
    double x = -q[0], y = -q[1], z = -q[2], w = q[3];
    double tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
    out[0] = v[0] + w * tx + (y * tz - z * ty);
    out[1] = v[1] + w * ty + (z * tx - x * tz);
    out[2] = v[2] + w * tz + (x * ty - y * tx);
}

// A direction in the world, through a camera with rotation q looking along
// -z: its pixel, v counting down.
static void project(const float intr[6], const double q[4], const double world[3], double& u, double& v) {
    double d[3];
    unrotate(q, world, d);
    u = intr[2] + intr[0] * d[0] / -d[2];
    v = intr[3] - intr[1] * d[1] / -d[2];
}

static void unit(double q[4]) {
    double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++) q[i] /= n;
}

TEST(c_api, picture_correction) {
    const float intr[6] = {1500, 1480, 955, 725, 1920, 1440};
    const float same[4] = {0, 0, 0, 1};
    float m[9];
    CHECK(onlooker_picture_correction(intr, same, same, m) == ONLOOKER_OK);
    for (int i = 0; i < 9; i++) CHECK_NEAR(m[i] / m[8], i % 4 == 0 ? 1 : 0, 1e-6);   // nothing to undo

    // The image's camera has turned 2 degrees to its left since the picture
    // was drawn: what was straight ahead is now right of centre.
    double a = 2 * kPi / 180;
    const float left[4] = {0, float(std::sin(a / 2)), 0, float(std::cos(a / 2))};
    CHECK(onlooker_picture_correction(intr, same, left, m) == ONLOOKER_OK);
    double w = m[6] * intr[2] + m[7] * intr[3] + m[8];
    CHECK_NEAR((m[0] * intr[2] + m[1] * intr[3] + m[2]) / w, intr[2] + intr[0] * std::tan(a), 0.01);
    CHECK_NEAR((m[3] * intr[2] + m[4] * intr[3] + m[5]) / w, intr[3], 0.01);

    // Any two rotations: a far point drawn at one pixel belongs where the
    // image's camera sees it.
    double drawn[4] = {0.03, -0.72, 0.01, 0.69}, image[4] = {0.05, -0.71, -0.01, 0.70};
    unit(drawn);
    unit(image);
    float d[4], g[4];
    for (int i = 0; i < 4; i++) {
        d[i] = float(drawn[i]);
        g[i] = float(image[i]);
    }
    CHECK(onlooker_picture_correction(intr, d, g, m) == ONLOOKER_OK);
    const double worlds[3][3] = {{0.9, 0.1, 0.3}, {1.0, -0.3, -0.4}, {1.0, 0.0, 0.05}};   // in front of both
    for (const auto& world : worlds) {
        double u, v, u2, v2;
        project(intr, drawn, world, u, v);
        project(intr, image, world, u2, v2);
        double ww = m[6] * u + m[7] * v + m[8];
        CHECK_NEAR((m[0] * u + m[1] * v + m[2]) / ww, u2, 0.1);
        CHECK_NEAR((m[3] * u + m[4] * v + m[5]) / ww, v2, 0.1);
        CHECK(std::fabs(u - u2) + std::fabs(v - v2) > 5);   // and the two pixels do differ
    }

    // A camera turned right round has nothing of the picture in view.
    const float back[4] = {0, 1, 0, 0};
    CHECK(onlooker_picture_correction(intr, same, back, m) == ONLOOKER_ERROR_ARGUMENT);
    const float none[4] = {0, 0, 0, 0};
    CHECK(onlooker_picture_correction(intr, none, same, m) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_picture_correction(nullptr, same, same, m) == ONLOOKER_ERROR_ARGUMENT);
}

// PROTOCOL.md, "Keeping a pairing".
TEST(c_api, a_kept_pairing_comes_back_for_its_world_only) {
    onlooker_aligner* a = nullptr;
    onlooker_tracker_profile profile;
    onlooker_tracker_profile_quest3(&profile);
    CHECK(onlooker_aligner_create(&profile, &a) == ONLOOKER_OK);
    onlooker_pair_info pair{};
    std::strcpy(pair.host, "192.0.2.7");
    pair.port = 47800;
    std::strcpy(pair.key, "abc123def456ghi7");
    pair.size_mm = 50;
    onlooker_pairing_record r{};
    // A made-up alignment knows no world: it cannot be kept.
    float offset[3] = {1, 2, 3};
    char world[ONLOOKER_ID_LENGTH + 1] = "x";
    CHECK(onlooker_aligner_get_world(a, world, sizeof world) == ONLOOKER_OK && !world[0]);   // no alignment yet
    onlooker_aligner_force(a, 90, 1, offset, 1.0);
    CHECK(onlooker_aligner_get_record(a, &pair, &r) == ONLOOKER_NO_RESULT);
    CHECK(onlooker_aligner_get_world(a, world, sizeof world) == ONLOOKER_OK && !world[0]);

    r.pair = pair;
    std::strcpy(r.world, "00000000000000aa");
    r.heading_degrees = -35.83f;
    r.scale = 1;
    r.offset[1] = -1.5f;
    r.centre[2] = 0.75f;
    CHECK(onlooker_aligner_restore(a, &r, 2.0) == ONLOOKER_OK);
    onlooker_aligner_state s;
    onlooker_aligner_get_state(a, &s);
    CHECK(s.aligned && s.locked);
    CHECK_NEAR(s.heading_degrees, -35.83, 1e-4);
    CHECK_NEAR(s.offset[1], -1.5, 1e-6);
    CHECK_NEAR(s.pairing_centre[2], 0.75, 1e-6);
    onlooker_pairing_record back{};
    CHECK(onlooker_aligner_get_record(a, &pair, &back) == ONLOOKER_OK);
    CHECK(std::string(back.world) == "00000000000000aa" && std::string(back.pair.key) == "abc123def456ghi7");
    CHECK_NEAR(back.heading_degrees, -35.83, 1e-4);
    // What the pings carry as `pw`.
    CHECK(onlooker_aligner_get_world(a, world, sizeof world) == ONLOOKER_OK && std::string(world) == "00000000000000aa");
    char small[4];
    CHECK(onlooker_aligner_get_world(a, small, sizeof small) == ONLOOKER_ERROR_BUFFER);
    CHECK(onlooker_aligner_get_world(nullptr, world, sizeof world) == ONLOOKER_ERROR_ARGUMENT);

    auto add = [&](const char* text, int session, double arrival) {
        onlooker_message m;
        CHECK(onlooker_message_decode(text, std::strlen(text), &m) == ONLOOKER_OK);
        m.session = session;
        CHECK(onlooker_aligner_add_message(a, &m, arrival) == ONLOOKER_OK);
    };
    // The same world: the alignment stays. A pong teaches the clock.
    add(R"({"t":"info","v":1,"model":"x","qrMM":50,"lever":[47,-21,8],"intr":[1,1,1,1,4,3],"w":"00000000000000aa","pt":5})", 1, 3.0);
    add(R"({"t":"pong","id":1,"ts":3.0,"pt":100.0})", 1, 3.01);
    add(R"({"t":"pose","pt":100.0,"p":[1,0,0],"q":[0,0,0,1],"s":2,"e":3,"k":1})", 1, 3.02);
    onlooker_aligner_get_state(a, &s);
    CHECK(s.aligned && s.locked && s.clock_known && s.epoch == 3);

    // The phone's app starts again: a new clock, no poses, the alignment kept.
    add(R"({"t":"pose","pt":0.5,"p":[1,0,0],"q":[0,0,0,1],"s":1,"e":0,"k":0})", 2, 10.0);
    onlooker_aligner_get_state(a, &s);
    CHECK(s.aligned && s.locked && !s.clock_known && s.epoch == 0);

    // ...and it found its saved map: the same world. Still kept.
    add(R"({"t":"info","v":1,"model":"x","qrMM":50,"lever":[47,-21,8],"intr":[1,1,1,1,4,3],"w":"00000000000000aa","pt":1})", 2, 10.1);
    onlooker_aligner_get_state(a, &s);
    CHECK(s.aligned && s.locked);

    // Another world: the phone started a fresh map. Wait for a scan.
    add(R"({"t":"info","v":1,"model":"x","qrMM":50,"lever":[47,-21,8],"intr":[1,1,1,1,4,3],"w":"00000000000000bb","pt":2})", 2, 11.0);
    onlooker_aligner_get_state(a, &s);
    CHECK(!s.aligned && !s.locked && s.pairings >= 1);
    CHECK(onlooker_aligner_get_record(a, &pair, &back) == ONLOOKER_NO_RESULT);
    CHECK(onlooker_aligner_get_world(a, world, sizeof world) == ONLOOKER_OK && !world[0]);

    // A made-up alignment (the stand-ins, the package's test run) is for
    // whatever world the phone is in, so that the phone hears it is lined
    // up; a new world does not drop it.
    onlooker_aligner_force(a, 90, 1, offset, 11.5);
    CHECK(onlooker_aligner_get_world(a, world, sizeof world) == ONLOOKER_OK && std::string(world) == "00000000000000bb");
    add(R"({"t":"info","v":1,"model":"x","qrMM":50,"lever":[47,-21,8],"intr":[1,1,1,1,4,3],"w":"00000000000000cc","pt":3})", 2, 12.0);
    onlooker_aligner_get_state(a, &s);
    CHECK(s.aligned && s.locked);
    CHECK(onlooker_aligner_get_world(a, world, sizeof world) == ONLOOKER_OK && std::string(world) == "00000000000000cc");

    r.world[0] = 0;
    CHECK(onlooker_aligner_restore(a, &r, 12.0) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_aligner_destroy(a);
}
