// The alignment maths: pure functions, no state.
//
// A phone position p becomes a headset position
//     turn(heading) * (scale * p) + offset
// DESIGN.md, "Alignment", states every rule used here.
#pragma once

#include <vector>

#include "maths.hpp"

namespace onlooker {

// One matched sighting: where the phone's screen centre was in the phone's
// coordinates, and where the headset saw the QR in its own.
struct Point {
    Vec3 phone;
    Vec3 headset;
};

struct Alignment {
    double heading = 0;   // radians about the vertical
    double scale = 1;
    Vec3 offset;

    Vec3 apply(Vec3 p) const { return turn(heading) * (scale * p) + offset; }
    Quat apply(Quat q) const { return turn(heading) * q; }
};

struct PositionFit {
    Alignment alignment;
    double error = 0;   // root mean square miss of the points, metres
    double span = 0;    // sideways spread of the headset points, metres
};

// Closed-form fit of heading, scale and offset to the points. Fails when the
// points are spread less than kMinSpread sideways; `span` is set either way.
// The scale is solved only when the points reach kScaleSpan, and is kept
// at `scale` otherwise.
bool fit_once(const std::vector<Point>& points, double scale, PositionFit& fit);

// fit_once, then drop the points that fit badly and fit again, up to
// kOutlierPasses times. `used` is how many points the answer kept. On failure
// `fit.span` is that of the failed pass.
bool fit_positions(const std::vector<Point>& points, double scale, PositionFit& fit, int& used);

// The heading one QR reading gives, in degrees: the turn that carries the
// phone's rotation onto the QR's. False when that turn leans more than
// kMaxTilt off the vertical, which marks a bad reading.
bool reading_heading(Quat qr, Quat phone, double& degrees);

// The middle of a set of angles in degrees, and the spread between the 10th
// and 90th percentile. Exactly as DESIGN.md states: differences from the
// first angle, sorted, element n / 2 (the upper of two middle values).
void middle_angle(const std::vector<double>& degrees, double& middle, double& scatter);

// The offset for a known heading and scale, leaving out points that do not
// fit. `error` is the root mean square miss of the points kept.
void offset_for(const std::vector<Point>& points, double heading, double scale,
                Vec3& offset, double& error, int& kept);

// The mean offset of all points for a known heading and scale, no outliers
// dropped. Used to refit quickly when the phone's coordinates jumped.
Vec3 mean_offset(const std::vector<Point>& points, double heading, double scale);

// The fixed rotation between the axes MR Utility Kit gives a QR code and the
// phone camera's axes: the code is upright on a portrait screen, the camera's
// image is landscape. Measured within 0.3 degrees in spike 4, run 2. Another
// source of QR readings needs its own.
constexpr Quat kQrToCamera = {-0.70710678, 0.70710678, 0, 0};

}  // namespace onlooker
