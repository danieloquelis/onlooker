#include "pose_history.hpp"
#include "test.hpp"

using namespace onlooker;

namespace {

PhonePose pose(double t, Vec3 p, int epoch = 1, bool tracking = true, bool key = false) {
    PhonePose x;
    x.time = t;
    x.position = p;
    x.rotation = turn(t);   // turns 1 radian a second
    x.tracking = tracking;
    x.epoch = epoch;
    x.key = key;
    return x;
}

}  // namespace

TEST(pose_history, interpolates_between_neighbours) {
    PoseHistory h;
    h.add(pose(1.00, {0, 0, 0}));
    h.add(pose(1.02, {0.02, 0, 0}));
    Vec3 p;
    Quat q;
    CHECK(h.at(1.005, p, q));
    CHECK_NEAR(p.x, 0.005, 1e-12);
    CHECK_NEAR(angle_between(q, turn(1.005)), 0, 1e-4);
    CHECK(h.at(1.00, p, q));   // the ends count
    CHECK(h.at(1.02, p, q));
    CHECK(!h.at(0.99, p, q));
    CHECK(!h.at(1.03, p, q));
}

TEST(pose_history, refuses_gaps_tracking_and_epochs) {
    PoseHistory h;
    h.add(pose(1.0, {0, 0, 0}));
    h.add(pose(1.2, {0, 0, 0}));   // more than 0.1 s apart
    Vec3 p;
    Quat q;
    CHECK(!h.at(1.1, p, q));

    PoseHistory lost;
    lost.add(pose(1.0, {0, 0, 0}));
    lost.add(pose(1.02, {0, 0, 0}, 1, false));
    CHECK(!lost.at(1.01, p, q));
}

TEST(pose_history, a_new_epoch_drops_older_poses) {
    PoseHistory h;
    CHECK(h.epoch() == -1);
    h.add(pose(1.00, {0, 0, 0}, 3));
    h.add(pose(1.02, {0, 0, 0}, 3));
    CHECK(h.jumps() == 0);
    h.add(pose(1.04, {1, 0, 0}, 4));
    CHECK(h.epoch() == 4);
    CHECK(h.jumps() == 1);
    Vec3 p;
    Quat q;
    CHECK(!h.at(1.03, p, q));   // would straddle two coordinate systems
    h.add(pose(1.06, {1, 0, 0}, 4));
    CHECK(h.at(1.05, p, q));
}

TEST(pose_history, speed_over_a_tenth_of_a_second) {
    PoseHistory h;
    for (int i = 0; i <= 30; i++) h.add(pose(i / 60.0, {0.3 * i / 60.0, 0, 0}));   // 0.3 m/s
    double v = 0;
    CHECK(h.speed(0.25, v));
    CHECK_NEAR(v, 0.3, 1e-9);
    CHECK(!h.speed(0.02, v));   // 0.05 s before is before the first pose
}

TEST(pose_history, poses_out_of_order_and_in_bursts) {
    // Over UDP poses can come in bursts and out of order. The newest pair of
    // neighbours that brackets the time is used, as in the spike.
    PoseHistory h;
    h.add(pose(1.00, {0, 0, 0}));
    h.add(pose(1.04, {0.04, 0, 0}));
    h.add(pose(1.02, {0.02, 0, 0}));   // late
    Vec3 p;
    Quat q;
    CHECK(h.at(1.03, p, q));
    CHECK_NEAR(p.x, 0.03, 1e-9);
}

TEST(pose_history, newest_key_pose) {
    PoseHistory h;
    h.add(pose(1.00, {0, 0, 0}, 1, true, true));
    h.add(pose(1.02, {0, 0, 0}, 1, true, false));
    h.add(pose(1.04, {0, 0, 0}, 1, false, true));   // not tracking
    PhonePose k;
    CHECK(h.newest_key(0.5, k));
    CHECK_NEAR(k.time, 1.00, 1e-12);
    CHECK(!h.newest_key(1.00, k));   // only later than `after`
}

TEST(pose_history, keeps_a_bounded_history) {
    PoseHistory h;
    for (int i = 0; i < 2000; i++) h.add(pose(i / 60.0, {0, 0, 0}));
    Vec3 p;
    Quat q;
    CHECK(h.at(1999 / 60.0 - 0.5, p, q));
    CHECK(!h.at(0.5, p, q));
}

TEST(pose_history, rotations_are_normalised) {
    PoseHistory h;
    PhonePose a = pose(1.0, {0, 0, 0});
    a.rotation = {0, 0, 0, 1.00001};
    h.add(a);
    Quat r = h.latest()->rotation;
    CHECK_NEAR(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w, 1, 1e-12);
}
