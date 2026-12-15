// The alignment maths: pure functions, no state.
//
// A phone position p becomes a headset position
//     turn(heading) * (scale * p) + offset
// Both sides are right-handed with y up (maths.hpp), so a positive heading
// turns anticlockwise seen from above. DESIGN.md, "Alignment", states every
// rule used here.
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

// The heading one QR reading gives, in degrees.
//   qr              the code's rotation as the headset saw it, in the core's
//                   axes for a code (below)
//   phone           the phone camera's rotation in the phone's coordinates
//   code_in_camera  the code's rotation in the phone camera's frame
// turn(heading) * phone * code_in_camera should equal qr. False when the turn
// that makes them equal leans more than max_tilt degrees off the vertical,
// which marks a bad reading.
bool reading_heading(Quat qr, Quat phone, Quat code_in_camera, double max_tilt, double& degrees);

// The middle of a set of angles in degrees, and the spread between the 10th
// and 90th percentile. Exactly as DESIGN.md states: differences from the
// first angle, sorted largest first, element n / 2 (the lower of two middle
// values).
void middle_angle(const std::vector<double>& degrees, double& middle, double& scatter);

// The offset for a known heading and scale, leaving out points that do not
// fit. `error` is the root mean square miss of the points kept.
void offset_for(const std::vector<Point>& points, double heading, double scale,
                Vec3& offset, double& error, int& kept);

// The mean offset of all points for a known heading and scale, no outliers
// dropped. Used to refit quickly when the phone's coordinates jumped.
Vec3 mean_offset(const std::vector<Point>& points, double heading, double scale);

// The axes of a QR code, for a rotation given to the core: x to the code's
// right, y to its top, z out of its face towards whoever reads it. Each
// headset adapter turns its tracker's axes into these.
//
// Where the code sits on the phone is the phone's to state: `lever` is its
// position in the camera's frame, and this is its rotation. Protocol version
// 0 does not carry the rotation, so this value stands in: a code drawn
// upright on a screen held upright, with the camera's frame as the protocol
// states it (x along the long side of the phone, towards its bottom edge; z
// out of the screen). The code's right is the camera's y, its top the
// camera's -x: a quarter turn about z. Measured within 0.3 degrees on an
// iPhone 15 Pro.
constexpr Quat kUprightCodeInCamera = {0, 0, 0.7071067811865476, 0.7071067811865476};

}  // namespace onlooker
