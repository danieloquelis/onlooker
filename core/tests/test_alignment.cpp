#include <cstdint>

#include "alignment.hpp"
#include "test.hpp"
#include "tuning.hpp"

using namespace onlooker;

namespace {

// Deterministic noise, so a failure can be repeated.
struct Noise {
    uint64_t state = 12345;
    double next(double amplitude) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return amplitude * ((static_cast<double>(state >> 11) / 9007199254740992.0) * 2 - 1);
    }
};

Alignment truth() {
    Alignment a;
    a.heading = 37.5 * kRadians;
    a.scale = 1;
    a.offset = {0.8, -0.2, 1.6};
    return a;
}

std::vector<Point> points_on(const std::vector<Vec3>& phone, const Alignment& a, double noise = 0) {
    Noise n;
    std::vector<Point> out;
    for (Vec3 p : phone) out.push_back({p, a.apply(p) + Vec3{n.next(noise), n.next(noise), n.next(noise)}});
    return out;
}

}  // namespace

TEST(alignment, positions_recover_a_known_alignment) {
    std::vector<Vec3> phone;
    for (int i = 0; i < 12; i++) phone.push_back({0.03 * i, 1.0 + 0.01 * (i % 3), -0.4 + 0.02 * i});
    PositionFit fit;
    CHECK(fit_once(points_on(phone, truth()), 1, fit));
    CHECK_NEAR(fit.alignment.heading * kDegrees, 37.5, 1e-9);
    CHECK_NEAR(fit.alignment.offset.x, 0.8, 1e-9);
    CHECK_NEAR(fit.alignment.offset.y, -0.2, 1e-9);
    CHECK_NEAR(fit.alignment.offset.z, 1.6, 1e-9);
    CHECK_NEAR(fit.error, 0, 1e-9);
    CHECK_NEAR(fit.alignment.scale, 1, 0);   // under 1 m: the scale is not solved
}

TEST(alignment, positions_need_sideways_spread) {
    // 10 cm sideways is not enough; height says nothing about the heading.
    std::vector<Vec3> phone;
    for (int i = 0; i < 12; i++) phone.push_back({0.1 * i / 11, 0.5 * i, 0});
    PositionFit fit;
    CHECK(!fit_once(points_on(phone, truth()), 1, fit));
    CHECK_NEAR(fit.span, 0.1, 1e-9);
}

TEST(alignment, scale_is_solved_only_over_a_metre) {
    Alignment a = truth();
    a.scale = 1.012;   // spike 3, run 7
    std::vector<Vec3> phone;
    for (int i = 0; i < 12; i++) phone.push_back({0.15 * i, 0.05 * (i % 2), 0.05 * i});
    PositionFit fit;
    CHECK(fit_once(points_on(phone, a), 1, fit));
    CHECK_NEAR(fit.alignment.scale, 1.012, 1e-9);
    CHECK_NEAR(fit.alignment.heading * kDegrees, 37.5, 1e-9);

    a.scale = 1.05;   // outside 0.97..1.03: not a scale error, kept at 1
    CHECK(fit_once(points_on(phone, a), 1, fit));
    CHECK_NEAR(fit.alignment.scale, 1, 0);
}

TEST(alignment, positions_drop_outliers) {
    std::vector<Vec3> phone;
    for (int i = 0; i < 12; i++) phone.push_back({0.04 * i, 1.0, 0.01 * i});
    auto pts = points_on(phone, truth(), 0.001);
    pts[5].headset.x += 0.05;   // one reading 5 cm off
    PositionFit fit;
    int used = 0;
    CHECK(fit_positions(pts, 1, fit, used));
    CHECK(used == 11);
    CHECK_NEAR(fit.alignment.heading * kDegrees, 37.5, 0.5);
    CHECK(fit.error < 0.002);
}

TEST(alignment, reading_heading_from_the_qr_orientation) {
    double h = -35.8;
    Quat phone = normalised({0.11, -0.07, 0.70, 0.70});
    Quat qr = turn(h * kRadians) * phone * inverse(kQrToCamera);
    double got = 0;
    CHECK(reading_heading(qr, phone, got));
    CHECK_NEAR(got, h, 1e-6);

    // Leaning 3 degrees off the vertical: a bad reading.
    Quat lean{std::sin(1.5 * kRadians), 0, 0, std::cos(1.5 * kRadians)};
    CHECK(!reading_heading(lean * qr, phone, got));
    Quat slight{std::sin(0.5 * kRadians), 0, 0, std::cos(0.5 * kRadians)};
    CHECK(reading_heading(slight * qr, phone, got));
}

TEST(alignment, middle_angle_takes_the_upper_middle) {
    // DESIGN.md: element n / 2 of the sorted differences, never the mean of
    // two middle values. With six readings a textbook median differs.
    double middle = 0, scatter = 0;
    middle_angle({10, 11, 12, 13, 14, 15}, middle, scatter);
    CHECK_NEAR(middle, 13, 1e-12);
    CHECK_NEAR(scatter, 15 - 10, 1e-12);   // elements 9n/10 = 5 and n/10 = 0

    middle_angle({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, middle, scatter);
    CHECK_NEAR(middle, 7, 1e-12);
    CHECK_NEAR(scatter, 11 - 2, 1e-12);    // elements 10 and 1
}

TEST(alignment, middle_angle_across_the_wrap) {
    double middle = 0, scatter = 0;
    middle_angle({179, -179, 178, -178, 180, 177}, middle, scatter);
    // Differences from 179: 0, 2, -1, 3, 1, -2 -> sorted -2 -1 0 1 2 3 -> element 3 is 1.
    CHECK_NEAR(delta_angle(180, middle), 0, 1e-9);
    CHECK_NEAR(scatter, 5, 1e-9);
}

TEST(alignment, offset_for_a_known_heading_drops_outliers) {
    std::vector<Vec3> phone;
    for (int i = 0; i < 8; i++) phone.push_back({0.001 * i, 1.0, 0});   // held still
    auto pts = points_on(phone, truth(), 0.0005);
    pts[2].headset.y += 0.03;
    Vec3 o;
    double error = 0;
    int kept = 0;
    offset_for(pts, truth().heading, 1, o, error, kept);
    CHECK(kept == 7);
    CHECK_NEAR(o.x, 0.8, 0.001);
    CHECK_NEAR(o.y, -0.2, 0.001);
    CHECK_NEAR(o.z, 1.6, 0.001);
    CHECK(error < 0.001);

    Vec3 m = mean_offset(pts, truth().heading, 1);   // keeps the outlier
    CHECK_NEAR(m.y, -0.2 + 0.03 / 8, 0.001);
}
