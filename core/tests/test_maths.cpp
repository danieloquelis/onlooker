#include "maths.hpp"
#include "test.hpp"

using namespace onlooker;

TEST(maths, turn_matches_the_design) {
    // DESIGN.md: turn(h) takes (x, y, z) to (x cos h + z sin h, y, -x sin h + z cos h).
    double h = 0.7;
    Vec3 v{0.3, -1.2, 2.5};
    Vec3 r = turn(h) * v;
    CHECK_NEAR(r.x, v.x * std::cos(h) + v.z * std::sin(h), 1e-12);
    CHECK_NEAR(r.y, v.y, 1e-12);
    CHECK_NEAR(r.z, -v.x * std::sin(h) + v.z * std::cos(h), 1e-12);
}

TEST(maths, product_applies_the_right_factor_first) {
    Quat a = turn(0.4);
    Quat b = normalised({0.3, 0.1, -0.2, 0.9});
    Vec3 v{1, 2, 3};
    Vec3 both = (a * b) * v;
    Vec3 step = a * (b * v);
    CHECK_NEAR(both.x, step.x, 1e-12);
    CHECK_NEAR(both.y, step.y, 1e-12);
    CHECK_NEAR(both.z, step.z, 1e-12);
}

TEST(maths, inverse_undoes_a_rotation) {
    Quat q = normalised({0.2, -0.5, 0.1, 0.8});
    Vec3 v{0.4, 0.5, -0.6};
    Vec3 back = inverse(q) * (q * v);
    CHECK_NEAR(back.x, v.x, 1e-12);
    CHECK_NEAR(back.y, v.y, 1e-12);
    CHECK_NEAR(back.z, v.z, 1e-12);
}

TEST(maths, slerp_ends_and_middle) {
    Quat a = turn(0.0), b = turn(1.0);
    CHECK_NEAR(angle_between(slerp(a, b, 0), a), 0, 1e-6);
    CHECK_NEAR(angle_between(slerp(a, b, 1), b), 0, 1e-6);
    CHECK_NEAR(angle_between(slerp(a, b, 0.5), turn(0.5)), 0, 1e-6);
    // The short way round, even when the signs differ.
    Quat nb{-b.x, -b.y, -b.z, -b.w};
    CHECK_NEAR(angle_between(slerp(a, nb, 0.5), turn(0.5)), 0, 1e-6);
}

TEST(maths, delta_angle_wraps) {
    CHECK_NEAR(delta_angle(10, 30), 20, 1e-12);
    CHECK_NEAR(delta_angle(170, -170), 20, 1e-12);
    CHECK_NEAR(delta_angle(-170, 170), -20, 1e-12);
    CHECK_NEAR(delta_angle(0, 180), 180, 1e-12);   // (-180, 180], as Unity
    CHECK_NEAR(delta_angle(0, 540), 180, 1e-12);
}

TEST(maths, angles_between) {
    CHECK_NEAR(angle_between(Vec3{1, 0, 0}, Vec3{0, 1, 0}), 90, 1e-9);
    CHECK_NEAR(angle_between(Vec3{0, 0, 0}, Vec3{0, 1, 0}), 0, 1e-9);
    CHECK_NEAR(angle_between(turn(0), turn(30 * kRadians)), 30, 1e-6);
}
