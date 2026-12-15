// Vectors and quaternions for the alignment maths.
//
// The core has one convention for everything, the phone's side and the
// headset's: right-handed, y up, metres, a camera looking along -z. That is
// OpenXR's and ARKit's. An engine with another convention (Unity and Unreal
// are left-handed) converts in its own wrapper, on the way in and on the way
// out.
//
// Quaternions are (x, y, z, w) and multiply the usual way: a * b applies b
// first. Where a formula has a cut-off, it is the one the recorded sessions
// were made with, so the replay agrees with their logs.
#pragma once

#include <algorithm>
#include <cmath>

namespace onlooker {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegrees = 180.0 / kPi;   // radians to degrees
constexpr double kRadians = kPi / 180.0;   // degrees to radians

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(double k, Vec3 a) { return {k * a.x, k * a.y, k * a.z}; }
inline Vec3 operator/(Vec3 a, double k) { return {a.x / k, a.y / k, a.z / k}; }
inline Vec3& operator+=(Vec3& a, Vec3 b) { a = a + b; return a; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double squared_length(Vec3 a) { return dot(a, a); }
inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 lerp(Vec3 a, Vec3 b, double f) { return a + f * (b - a); }

// The angle between two directions, in degrees.
inline double angle_between(Vec3 a, Vec3 b) {
    double d = std::sqrt(squared_length(a) * squared_length(b));
    if (d < 1e-15) return 0;
    return std::acos(std::clamp(dot(a, b) / d, -1.0, 1.0)) * kDegrees;
}

struct Quat {
    double x = 0, y = 0, z = 0, w = 1;
};

inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

// For a rotation (a unit quaternion) the inverse is the conjugate.
inline Quat inverse(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

// Rotates v by q.
inline Vec3 operator*(Quat q, Vec3 v) {
    double x2 = q.x * 2, y2 = q.y * 2, z2 = q.z * 2;
    double xx = q.x * x2, yy = q.y * y2, zz = q.z * z2;
    double xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
    double wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
    return {(1 - (yy + zz)) * v.x + (xy - wz) * v.y + (xz + wy) * v.z,
            (xy + wz) * v.x + (1 - (xx + zz)) * v.y + (yz - wx) * v.z,
            (xz - wy) * v.x + (yz + wx) * v.y + (1 - (xx + yy)) * v.z};
}

// A turn about the vertical by h radians, anticlockwise seen from above.
// Takes (x, y, z) to (x cos h + z sin h, y, -x sin h + z cos h).
inline Quat turn(double h) { return {0, std::sin(h / 2), 0, std::cos(h / 2)}; }

inline Quat normalised(Quat q) {
    double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / n, q.y / n, q.z / n, q.w / n};
}

inline Quat slerp(Quat a, Quat b, double f) {
    double d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) {
        b = {-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }
    if (d > 0.9995) {
        return normalised({a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f,
                           a.z + (b.z - a.z) * f, a.w + (b.w - a.w) * f});
    }
    double t = std::acos(d), s = std::sin(t);
    double ka = std::sin((1 - f) * t) / s, kb = std::sin(f * t) / s;
    return normalised({ka * a.x + kb * b.x, ka * a.y + kb * b.y,
                       ka * a.z + kb * b.z, ka * a.w + kb * b.w});
}

// The angle between two rotations, in degrees. Under about 0.16 degrees it
// gives 0, as the recorded sessions' did.
inline double angle_between(Quat a, Quat b) {
    double d = std::min(std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w), 1.0);
    return d > 0.999999 ? 0.0 : std::acos(d) * 2 * kDegrees;
}

// The signed difference target - current in degrees, wrapped to (-180, 180].
inline double delta_angle(double current, double target) {
    double t = target - current;
    double r = std::clamp(t - std::floor(t / 360.0) * 360.0, 0.0, 360.0);
    return r > 180 ? r - 360 : r;
}

}  // namespace onlooker
